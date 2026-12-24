#pragma once

#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <QElapsedTimer>
#include "DesktopBand.h"
#include "DragVisual.h"
#include "GlassPainter.h"
#include "DockPainter.h"
#include "FileListPainter.h"
#include "AsyncShellLauncher.h"
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <cstring>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QToolTip>
#include <QCursor>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

// Glass desktop widget. It is an unowned top-level app window, never a child or owner-linked window of Explorer.
// OLE is initialized on the owning GUI thread before construction.
class PositionProbeCard final {
public:
    using Accept = std::function<bool(const QString&)>;
    struct Options {
        QString title=QStringLiteral("图标去重预览");
        QString subtitle=QStringLiteral("拖至桌面空白处，或右键移出");
        QString emptyHint=QStringLiteral("将项目拖到卡片中");
        std::vector<RECT> excluded;
        bool grid=false;
        bool restoreStartup=false;
        bool deferShow=false;
        NativeDropTargetRegistration::Callback canAddBatch, addBatch;
    };
    struct PersistentState {
        QPointF anchorDip;
        QSizeF expandedSizeDip;
        bool collapsed=false;
        int scrollOffset=0;
    };

    PositionProbeCard(HWND desktopList, Accept canAdd, Accept add, Accept remove,
                      std::function<void()> onQuit)
        : PositionProbeCard(desktopList,std::move(canAdd),std::move(add),
                            std::move(remove),std::move(onQuit),Options{}) {}

    PositionProbeCard(HWND desktopList, Accept canAdd, Accept add, Accept remove,
                      std::function<void()> onQuit, Options options)
        : list_(desktopList),
          host_(desktopList?GetParent(desktopList):nullptr),
          options_(std::move(options)),
          canAdd_(canAdd), add_(add), remove_(std::move(remove)), quit_(std::move(onQuit)) {
        expandedSizeDip_=options_.grid?QSizeF(gridSide_,gridSide_):QSizeF(file_card::width,file_card::height);
        if (!list_ || !host_ || !canAdd || !add || !remove_ || !quit_)
            throw std::runtime_error("Missing native card prerequisites");
        try {
            BOOL animation=TRUE;
            if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0))
                animate_=animation!=FALSE;
            frames_.setTimerType(Qt::PreciseTimer);
            frames_.setInterval(15);
            QObject::connect(&frames_,&QTimer::timeout,[this]{
                try {
                    const qreal t=qBound<qreal>(0.0,motion_.elapsed()/180.0,1.0);
                    const qreal ease=1.0-(1.0-t)*(1.0-t)*(1.0-t);
                    phase_=fromPhase_+(targetPhase_-fromPhase_)*ease;
                    if(t>=1.0){phase_=targetPhase_;frames_.stop();}
                    render();
                } catch (...) { rememberFailure(); }
            });
            // These timers are dormant while idle. Hover never reuses the fold
            // timer, which would otherwise temporarily block native presses.
            hoverStep_.setSingleShot(true);
            QObject::connect(&hoverStep_,&QTimer::timeout,&sample_,[this]{
                // A short, finite fade shares the existing single-shot hover timer.
                if(pocketPinFade_>0.){
                    pocketPinFade_=qMax(0.,pocketPinFade_-.25);
                    if(pocketPinFade_>0.)hoverStep_.start(24);
                    queueHoverPaint();
                    return;
                }
                if(!window_||pressed_||inQuit_||!hover_||hotIndex_<0||!isExpanded())return;
                hotAmount_=hotAmount_<.7?.82:1.;
                if(hotAmount_<1.)hoverStep_.start(35);
                queueHoverPaint();
            });
            tipDelay_.setSingleShot(true);
            QObject::connect(&tipDelay_,&QTimer::timeout,&sample_,[this]{showLongName();});
            scrollEnd_.setSingleShot(true);
            QObject::connect(&scrollEnd_,&QTimer::timeout,&sample_,[this]{if(!hover_)queueHoverPaint();});
            open(std::move(canAdd),std::move(add));
            // sample_ is only a lifetime context for queued work. Pointer
            // gestures use logical WM_* messages and capture, never polling
            // a physical button or a possibly unrelated global cursor.
        } catch (...) {
            destroy();
            throw;
        }
    }

    PositionProbeCard(const PositionProbeCard&)=delete;
    PositionProbeCard& operator=(const PositionProbeCard&)=delete;
    ~PositionProbeCard() { destroy(); }

    HWND hwnd() const noexcept { return window_; }
    // Explorer's visible viewport need not have the extent or scale of Qt's
    // primary screen. Use the identical reference for seeding and rendering.
    static bool measureViewport(HWND list,RECT& work,qreal& scale) noexcept {
        if(!list)return false;
        const UINT dpi=GetDpiForWindow(list);
        scale=dpi?dpi/96.0:1.;
        MONITORINFO monitor{};monitor.cbSize=sizeof monitor;RECT view{};
        return GetMonitorInfoW(MonitorFromWindow(list,MONITOR_DEFAULTTONEAREST),&monitor)&&
               GetWindowRect(list,&view)&&IntersectRect(&work,&monitor.rcWork,&view)&&
               work.right>work.left&&work.bottom>work.top;
    }
    RECT workAreaScreen() const noexcept { return workArea_; }
    qreal pixelsPerDip() const noexcept { return ratio_; }
    PersistentState persistentState() const {
        // Preserve the raw expanded origin, not the clamped visible fold frame.
        return {QPointF((qreal(screenOrigin_.x())-workArea_.left)/ratio_,
                        (qreal(screenOrigin_.y())-workArea_.top)/ratio_),
                expandedSizeDip_,targetPhase_<.5,offset_};
    }
    // Released pointer geometry can still be queued before its first dirty notification.
    bool failedGestureGeometry() const noexcept {return geometryFrameFailed_;}
    bool hasReleasedGeometry() const noexcept { return !pressed_&&(movePending_||resizePending_); }
    bool settleReleasedGeometry(){
        if(!hasReleasedGeometry())return true;
        applyQueuedMove();applyQueuedResize();
        return !failure_;
    }
    // A rejected native frame is retryable. Do not turn storage, callback or
    // other application failures into successful geometry, or interrupt a drag.
    bool retryReleasedNativeFrame(){
        if(!retryableFrameFailure())return true;
        if(!window_||!desktopBandOwn(window_)||inQuit_||pressed_||movePending_||resizePending_||
           presentationDepth_||presentationDeferred_||appearancePreview_||frames_.isActive())return false;
        try{render();}catch(...){rememberFailure();}
        return !failure_;
    }
    bool readyToPersist() const noexcept {
        return window_&&IsWindow(window_)&&desktopBandOwn(window_)&&!inQuit_&&!failure_&&!presentationDeferred_&&!presentationDepth_&&
               !pressed_&&!pressedResize_&&!movePending_&&!resizePending_&&
               !frames_.isActive()&&phase_==targetPhase_&&!sample_.isActive()&&!ghostActive_&&!appearancePreview_&&pendingRemoval_.isEmpty();
    }
    bool restorePersistentState(const PersistentState& state) {
        // Rows are resolved before this call so the restored offset uses the
        // current expanded page, even when the saved target is collapsed.
        const auto size=state.expandedSizeDip;
        if(!window_||!IsWindow(window_)||!desktopBandOwn(window_)||inQuit_||failure_||
           pressed_||pressedResize_||movePending_||resizePending_||!pendingRemoval_.isEmpty()||
           !std::isfinite(ratio_)||ratio_<=0||
           !std::isfinite(state.anchorDip.x())||!std::isfinite(state.anchorDip.y())||
           !std::isfinite(size.width())||!std::isfinite(size.height())||
           size.width()<=0||size.height()<=0)return false;
        const auto most=maximumSizePixels();
        const auto least=minimumSizePixels();
        if(most.width()<=0||most.height()<=0)return false;
        const QSizeF nextSize(std::clamp(size.width(),qreal(std::min(least.width(),most.width()))/ratio_,
                                        qreal(most.width())/ratio_),
                              std::clamp(size.height(),qreal(std::min(least.height(),most.height()))/ratio_,
                                        qreal(most.height())/ratio_));
        const qreal x=workArea_.left+state.anchorDip.x()*ratio_;
        const qreal y=workArea_.top+state.anchorDip.y()*ratio_;
        // Leave room for the expanded-to-folded offset in QPoint arithmetic.
        if(!std::isfinite(x)||!std::isfinite(y)||
           x<qreal(std::numeric_limits<int>::min())+most.width()||
           x>qreal(std::numeric_limits<int>::max())-most.width()||
           y<qreal(std::numeric_limits<int>::min())+most.height()||
           y>qreal(std::numeric_limits<int>::max())-most.height())return false;
        RECT previousFrame{};
        if(!GetWindowRect(window_,&previousFrame))return false;
        const auto previousOrigin=screenOrigin_;
        const auto previousSize=expandedSizeDip_;
        const int previousWidth=width_,previousHeight=height_,previousOffset=offset_;
        const qreal previousPhase=phase_,previousFrom=fromPhase_,previousTarget=targetPhase_;
        const bool framesActive=frames_.isActive(),sampleActive=sample_.isActive();
        const auto previousDc=dc_;
        const auto previousDib=dib_;
        const auto previousBitmap=oldBitmap_;
        auto* const previousBits=bits_;
        const int previousBufferWidth=bufferWidth_,previousBufferHeight=bufferHeight_;
        const auto previousIcons=originalIcons_;
        frames_.stop();sample_.stop();
        // Paint into a fresh surface. A failed allocation/paint/update must not
        // discard the old compositing image or commit the new geometry.
        dc_=nullptr;dib_=nullptr;oldBitmap_=nullptr;bits_=nullptr;
        bufferWidth_=bufferHeight_=0;
        screenOrigin_=QPoint(qRound(x),qRound(y));
        expandedSizeDip_=nextSize;
        width_=qRound(nextSize.width()*ratio_);height_=qRound(nextSize.height()*ratio_);
        phase_=1.0;
        offset_=std::clamp(state.scrollOffset,0,maxOffset());
        phase_=fromPhase_=targetPhase_=state.collapsed?0.0:1.0;
        try {
            render();
        } catch (...) {
            if(dc_&&oldBitmap_&&oldBitmap_!=HGDI_ERROR)SelectObject(dc_,oldBitmap_);
            if(dib_)DeleteObject(dib_);
            if(dc_)DeleteDC(dc_);
            dc_=previousDc;dib_=previousDib;oldBitmap_=previousBitmap;bits_=previousBits;
            bufferWidth_=previousBufferWidth;bufferHeight_=previousBufferHeight;
            screenOrigin_=previousOrigin;expandedSizeDip_=previousSize;
            width_=previousWidth;height_=previousHeight;offset_=previousOffset;
            phase_=previousPhase;fromPhase_=previousFrom;targetPhase_=previousTarget;
            originalIcons_=previousIcons;
            SetWindowPos(window_,nullptr,previousFrame.left,previousFrame.top,
                         previousFrame.right-previousFrame.left,previousFrame.bottom-previousFrame.top,
                         SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSENDCHANGING);
            POINT source{};
            SIZE dimensions{previousFrame.right-previousFrame.left,previousFrame.bottom-previousFrame.top};
            BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            if(dc_)UpdateLayeredWindow(window_,nullptr,nullptr,&dimensions,dc_,&source,0,&blend,ULW_ALPHA);
            if(framesActive)frames_.start();
            if(sampleActive)sample_.start();
            return false;
        }
        if(previousDc&&previousBitmap&&previousBitmap!=HGDI_ERROR)SelectObject(previousDc,previousBitmap);
        if(previousDib)DeleteObject(previousDib);
        if(previousDc)DeleteDC(previousDc);
        ghost_.end();ghostActive_=false;
        return true;
    }
    // The same HWND, drop target, selection model and references are reused.
    // A view switch never moves shell items or replays the membership list.
    bool isDock() const noexcept { return dock_; }
    using TabRequest=std::function<void(card_tabs::Command,const QString&)>;
    void setTabHandlers(TabRequest request,std::function<card_tabs::Labels()> choices){
        tabRequest_=std::move(request);joinChoices_=std::move(choices);
    }
    void setTabStrip(card_tabs::Strip strip,bool repaint=false){
        resetItemHover();
        tabs_=std::move(strip);
        if(repaint)render();
    }
    bool tabHidden()const noexcept{return tabHidden_;}
    bool tabReady()const noexcept{return !pinPending_&&readyForDeletion();}
    // Inactive pages keep their row model and drop registration, never a
    // visible window, active gesture, background animation or large bitmap.
    bool parkTab(){
        if(!window_||!desktopBandOwn(window_)||pressed_||inQuit_)return false;
        if(IsWindowVisible(window_))ShowWindow(window_,SW_HIDE);
        if(IsWindowVisible(window_))return false;
        tabHidden_=true;presentationDeferred_=false;hover_=false;
        resetItemHover();clearSelection();scrollEnd_.stop();frames_.stop();
        highlight_.clear();++highlightToken_;dropHighlight_=false;
        releaseSurface();
        return true;
    }
    bool showTab(){
        if(!tabHidden_)return presentPrepared();
        if(!window_||!desktopBandOwn(window_)||failure_||inQuit_||presentationDepth_)return false;
        tabHidden_=false;
        try{
            render();ShowWindow(window_,SW_SHOWNOACTIVATE);
            if(IsWindowVisible(window_)&&desktopBandPlace(window_,host_))return true;
        }catch(...){}
        parkTab();return false;
    }
    void setDockRequestHandler(std::function<void(aero_dock::Placement)> f){dockRequest_=std::move(f);}
    bool restoreView(bool dock,PersistentState state) {
        if((dock&&tabs_.grouped())||pressed_||pinPending_||inMenu_||frames_.isActive()||movePending_||resizePending_)return false;
        const bool previous=dock_,oldLeft=railFromLeft_;
        dock_=dock;
        railFromLeft_=dock_&&aero_dock::edgeFor((workArea_.right-workArea_.left)/ratio_,state.anchorDip.x())<0;
        if(dock_)state.expandedSizeDip.setWidth(aero_dock::width);
        resetItemHover();
        if(restorePersistentState(state))return true;
        dock_=previous;railFromLeft_=oldLeft;return false;
    }
    RECT screenBounds() const noexcept {
        RECT area{};
        if(window_)GetWindowRect(window_,&area);
        return area;
    }
    QSize expandedSizeDip() const noexcept { return QSize(qRound(expandedSizeDip_.width()),qRound(expandedSizeDip_.height())); }
    QSize minimumSizePixels() const noexcept {
        return QSize(std::min(qRound((dock_?qreal(aero_dock::width):options_.grid&&!tabs_.grouped()?176.0:250.0)*ratio_),std::max(1,int(workArea_.right-workArea_.left))),
                     std::min(qRound((dock_?qreal(aero_dock::minimumHeight):options_.grid||tabs_.grouped()?160.0:120.0)*ratio_),std::max(1,int(workArea_.bottom-workArea_.top))));
    }
    QSize maximumSizePixels() const noexcept { return QSize(workArea_.right-workArea_.left,workArea_.bottom-workArea_.top); }
    int scrollOffset() const noexcept { return offset_; }
    int maxScrollOffset() const { return maxOffset(); }
    int pageCapacity() const { return pageSize(); }
    bool resizing() const noexcept { return pressedResize_!=0; }
    bool dragVisualActive() const noexcept { return ghostActive_; }
    bool isCollapsed() const noexcept { return phase_<=0.001; }
    bool isExpanded() const noexcept { return phase_>=0.999; }
    enum GeometryField : unsigned { Anchor=1, Size=2, Fold=4, Scroll=8 };
    void setGeometryChangeHandler(std::function<void(unsigned)> f){geometryChange_=std::move(f);}
    bool toggleCollapsed() {
        if(!window_||!IsWindow(window_)||inQuit_||pressed_)return false;
        resetItemHover();clearSelection();
        fromPhase_=phase_;
        targetPhase_=targetPhase_>.5?0.0:1.0;
        if(animate_){motion_.restart();frames_.start();}
        else {frames_.stop();phase_=targetPhase_;queueHoverPaint();}
        notifyGeometry(Fold);return true;
    }
    bool setCollapsed(bool collapsed) {
        if(!readyForDeletion())return false;
        return (targetPhase_<.5)==collapsed||toggleCollapsed();
    }
    bool locateReference(const QString& reference) {
        const auto row=rows_.indexOf(reference);
        if(row<0||!setCollapsed(false))return false;
        const int capacity=expandedPageSize();
        const int next=std::clamp(int(row)-capacity+1,0,maxOffset());
        if(row<offset_||row>=offset_+capacity){
            offset_=row<offset_?int(row):next;notifyGeometry(Scroll);
        }
        highlight_=reference;const auto token=++highlightToken_;queueHoverPaint();
        QTimer::singleShot(1600,&sample_,[this,token]{if(token==highlightToken_){highlight_.clear();queueHoverPaint();}});
        return true;
    }
    // Retain an explicit blank name. The compact view and tab strip alone
    // substitute a type label; that fallback is never written to storage.
    QString displayTitle() const { return options_.title; }
    void setTitle(QString title) {
        if(title==options_.title){
            if(titlePaintPending_)render();
            return;
        }
        if(window_){
            const auto caption=title.toStdWString();
            if(!SetWindowTextW(window_,caption.c_str()))
                throw std::runtime_error("Change native card window title");
        }
        options_.title=std::move(title);pocketWidth_=0.;
        titlePaintPending_=true;
        render();
    }
    QString displayLabel(const QString &key) const {
        const auto label=titleFor(key);
        return options_.grid?card_visual::shortcutLabel(key,label):label;
    }
    RECT titleBounds() const {
        if(tabs_.grouped())return screenRect(tabs_.layout(logicalRect()).box(tabs_.current));
        if(usesPocket()&&isCollapsed())return screenRect(card_tabs::pocketText(logicalRect()));
        if(dock_||(options_.grid&&!isExpanded()))return RECT{};
        return screenRect(options_.grid?glassHeaderTitleBox(logicalRect()):file_card::titleBox(logicalRect()));
    }
    RECT headerGlyphBounds() const {
        if(dock_||(options_.grid&&!isExpanded()))return RECT{};
        return screenRect(glassHeaderIconBox(logicalRect()));
    }
    RECT labelBounds(int index) const {
        const int at=index-offset_;
        if(!isExpanded()||at<0||at>=pageSize()||index>=rows_.size())return RECT{};
        return screenRect(dock_?aero_dock::label(logicalRect(),at):options_.grid?glassGridLabel(contentRect(),at):file_card::labelBox(contentRect(),at,appearance_));
    }
    RECT glyphBounds(int index) const {
        const int at=index-offset_;
        if(!isExpanded()||at<0||at>=pageSize()||index>=rows_.size())return RECT{};
        if(dock_)return screenRect(aero_dock::icon(logicalRect(),at));
        if(options_.grid)return screenRect(ac_glass_detail::centered(glassGridIconTile(contentRect(),at).center(),glassGridGlyphSize,glassGridGlyphSize));
        const auto row=file_card::row(contentRect(),at,appearance_);
        return screenRect(ac_glass_detail::centered(QPointF(row.left()+file_card::glyphCenterInset,row.center().y()),file_card::glyphSize,file_card::glyphSize));
    }

    // Internal reference transfers stay on this GUI thread and do not enter
    // a shell/OLE nested drag loop.
    bool canAcceptInternalDrop(const QString& path) {
        return window_&&desktopBandOwn(window_)&&!inQuit_&&pendingRemoval_.isEmpty()&&
               !path.isEmpty()&&canAdd_&&canAdd_(path);
    }
    bool acceptInternalDrop(const QString& path) {
        if(!canAcceptInternalDrop(path)||!add_)return false;
        const bool done=add_(path);
        std::puts(done?"INTERNAL_CARD_DROP=PASS":"INTERNAL_CARD_DROP=REJECTED");
        return done;
    }
    bool completeRowDrop(const QString& path) {
        return window_&&desktopBandOwn(window_)&&rows_.contains(path)&&remove_(path);
    }

    // Snapshot metadata is independent from the bounded filesystem icon cache:
    // a cache eviction must never discard a virtual Shell item's native glyph.
    void setItemDetails(const QString &key,const QString &title,const QImage &image) {
        if(key.isEmpty())return;
        auto &details=itemDetails_[key];
        const bool changed=details.title!=title||(!image.isNull()&&details.glyph.cacheKey()!=image.cacheKey());
        if(!changed)return;
        details.title=title;
        if(!image.isNull())details.glyph=image;
        // Updating thousands of off-screen icons must not scan the entire
        // list for every arrival. The next scroll/switch paints from details.
        if(tabHidden_||presentationDeferred_||(isCollapsed()&&!usesPocket()))return;
        const int sample=usesTiles()?std::max(4,pageSize()):pageSize();
        for(int i=offset_;i<rows_.size()&&i-offset_<sample;++i)
            if(rows_.at(i)==key){render();break;}
    }
    // Coalesce content and metadata updates into one layered presentation.
    // Startup keeps the HWND hidden until its saved geometry and rows are ready.
    void beginPresentationUpdate() noexcept {++presentationDepth_;}
    void endPresentationUpdate() {
        if(presentationDepth_<=0)return;
        if(--presentationDepth_==0&&presentationPending_){presentationPending_=false;render();}
    }
    QString presentationDiagnostic() const {
        const DWORD savedError=GetLastError();QString fail;
        if(failure_)try{std::rethrow_exception(failure_);}catch(const std::exception&e){fail=QString::fromUtf8(e.what());}catch(...){fail=QStringLiteral("unknown");}
        const auto s=framePixels();const auto p=frameOrigin();
        auto out=QString("hwnd=%1 own=%2 visible=%3 deferred=%4 depth=%5 fail=%6 size=%7x%8 buffer=%9x%10 origin=%11,%12 ratio=%13 phase=%14 target=%15 pressed=%16 frames=%17 menu=%18 queued=%19 fired=%20")
            .arg(quintptr(window_)).arg(window_&&desktopBandOwn(window_)).arg(window_&&IsWindowVisible(window_)).arg(presentationDeferred_).arg(presentationDepth_).arg(fail)
            .arg(s.width()).arg(s.height()).arg(bufferWidth_).arg(bufferHeight_).arg(p.x()).arg(p.y()).arg(ratio_).arg(phase_).arg(targetPhase_).arg(pressed_).arg(frames_.isActive()).arg(lastMenuSelection_).arg(menuQueued_).arg(menuFired_);
        SetLastError(savedError);return out;
    }
    bool presentPrepared(QString* diagnostic=nullptr) {
        if(!presentationDeferred_)return window_&&desktopBandOwn(window_)&&IsWindowVisible(window_);
        QString stage=QStringLiteral("precondition");std::wstring bandDetail;
        try {
            if(window_&&desktopBandOwn(window_)&&!failure_&&!presentationDepth_){
                presentationDeferred_=false;
                stage=QStringLiteral("render");
                render();
                stage=QStringLiteral("show");
                ShowWindow(window_,SW_SHOWNOACTIVATE);
                const bool visible=IsWindowVisible(window_)&&desktopBandOwn(window_);
                if(visible)stage=QStringLiteral("desktop-band");
                if(visible&&desktopBandPlace(window_,host_,diagnostic?&bandDetail:nullptr)){
                    ++presentations_;
                    if(diagnostic)*diagnostic=QStringLiteral("presented ")+presentationDiagnostic();
                    return true;
                }
            }
        }catch(...){
            const DWORD code=GetLastError();if(diagnostic)*diagnostic=QString("stage=%1 win32=%2 ").arg(stage).arg(code)+presentationDiagnostic();
            destroy();
            throw;
        }
        // A failed preparation is not a retryable partly-presented card.
        // The model can retain its record and construct another instance.
        const DWORD code=GetLastError();if(diagnostic)*diagnostic=QString("stage=%1 win32=%2 ").arg(stage).arg(code)+presentationDiagnostic()+QStringLiteral(" band=")+QString::fromStdWString(bandDetail);
        destroy();
        return false;
    }
    int initialPresentations() const noexcept {return presentations_;}
    QImage cachedGlyph(const QString& key) const {
        const auto it=itemDetails_.constFind(key);
        return it==itemDetails_.constEnd()?QImage{}:it->glyph;
    }
    using DropCommit=std::function<bool()>;
    using ReleaseResolver=std::function<DropCommit(const QString&,POINT,HWND,int)>;
    void setReleaseResolver(ReleaseResolver resolver){releaseResolver_=std::move(resolver);}
    using GroupReleaseResolver=std::function<DropCommit(const QStringList&,POINT,HWND)>;
    void setGroupReleaseResolver(GroupReleaseResolver f){groupReleaseResolver_=std::move(f);}
    void setPointerDropHandler(std::function<bool(const QString&,POINT)> handler) {
        pointerDrop_=std::move(handler);
    }
    void setReorderHandler(std::function<bool(const QString&,int)> handler) {
        reorder_=std::move(handler);
    }
    // Native backend shutdown is asynchronous. A pending/failed restore must
    // not destroy the only user-visible controls while Explorer still owns a lease.
    void setCloseRequestHandler(std::function<bool()> handler) { closeRequest_=std::move(handler); }
    void setAppearanceRequestHandler(std::function<void()> handler) { appearanceRequest_=std::move(handler); }
    void setCreateRequestHandler(std::function<void()> handler) { createRequest_=std::move(handler); }
    void setSortRequestHandler(std::function<void(bool)> f) {
        sortName_=[f]{f(false);};sortType_=[f]{f(true);};
    }
    void setSearchRequestHandler(std::function<void()> f){searchRequest_=std::move(f);}
    void setSettingsRequestHandler(std::function<void()> f){settingsRequest_=std::move(f);}
    void setPinRequestHandler(std::function<bool(bool)> f){pinRequest_=std::move(f);queueHoverPaint();}
    bool isPinned() const noexcept {return pinned_;}
    RECT pinBounds() const {return window_?screenRect(pinBox()):RECT{};}
    void setPinned(bool value){
        if(value==pinned_)return;
        if(value&&pressed_&&(pressMove_||pressedResize_)){
            const bool moving=pressMove_;const auto origin=pressOrigin_;
            finishPress(false,lastPointerScreen_);
            if(moving){queueMove(origin);applyQueuedMove();}else applyQueuedResize();
        }
        pinned_=value;++pinRevision_;queueHoverPaint();
    }
    bool readyForDeletion() const noexcept { return !inMenu_&&readyToPersist(); }
    void setDeleteRequestHandler(std::function<void()> handler) { deleteRequest_=std::move(handler); }
    void setRenameRequestHandler(std::function<void()> handler) { renameRequest_=std::move(handler); }
    const card_appearance::Settings& appearance() const noexcept { return appearance_; }
    void refreshFinish() { if(window_&&!failure_&&!inQuit_)queueHoverPaint(); }
    void beginAppearancePreview() {
        if(!options_.grid&&!appearancePreview_){appearancePreview_=true;appearanceScroll_=offset_;}
    }
    void commitAppearancePreview() { if(appearancePreview_)appearanceScroll_=offset_; }
    void endAppearancePreview() {
        if(!appearancePreview_)return;
        appearancePreview_=false;offset_=std::clamp(appearanceScroll_,0,maxOffset());queueHoverPaint();
    }
    bool setAppearance(const card_appearance::Settings& settings) {
        if(!card_appearance::valid(settings)||inQuit_||failure_)return false;
        if(appearance_==settings)return true;
        appearance_=settings;offset_=std::clamp(offset_,0,maxOffset());queueHoverPaint();return true;
    }

    void setRows(const QStringList& paths) {
        if(rows_==paths)return;
        if(marquee_)finishPress(false,lastPointerScreen_);
        resetItemHover();
        // App installs the next row metadata before publishing membership.
        // Do not retain removed paths (including their Shell images) indefinitely.
        const QSet<QString> live(paths.cbegin(),paths.cend());
        selectedKeys_.intersect(live);
        if(!live.contains(selectionAnchor_))selectionAnchor_.clear();
        itemDetails_.removeIf([&](QHash<QString,ItemDetails>::iterator it){return !live.contains(it.key());});
        originalIcons_.removeIf([&](QHash<QString,QImage>::iterator it){return !live.contains(it.key());});
        rows_=paths;
        // At the start of a page zero is always valid. Don't measure a
        // list viewport for hidden pages just to clamp zero back to zero.
        offset_=offset_>0?std::min(offset_,maxOffset()):0;
        render();
    }
    // Complete the same close path as the button or native window close. The
    // callback must return normally before the HWND is destroyed.
    void completeClose() {
        if (window_) SendMessageW(window_,WM_CLOSE,0,0);
        if (failure_) std::rethrow_exception(failure_);
        if (window_) throw std::runtime_error("Temporary card did not close");
    }

private:
    struct NativeFrameError : std::runtime_error { using std::runtime_error::runtime_error; };
    bool retryableFrameFailure() const noexcept {
        if(!failure_)return false;
        try{std::rethrow_exception(failure_);}catch(const NativeFrameError&){return true;}catch(...){return false;}
    }
    static constexpr int gridSide_=236;
    static constexpr int pocketSide_=56;
    HWND list_=nullptr, host_=nullptr, window_=nullptr;
    HDC dc_=nullptr;
    HBITMAP dib_=nullptr;
    HGDIOBJ oldBitmap_=nullptr;
    uchar* bits_=nullptr;
    int width_=0,height_=0,bufferWidth_=0,bufferHeight_=0;
    QSizeF expandedSizeDip_;
    RECT resizeStart_{},queuedResize_{};
    unsigned pressedResize_=0;
    bool resizePending_=false,ghostActive_=false,geometryFrameFailed_=false;
    DragVisual ghost_;
    qreal ratio_=1.0;
    QPoint screenOrigin_;
    QPoint pressOrigin_,queuedMove_;
    POINT pressScreen_{};
    qreal phase_=1.0,fromPhase_=1.0,targetPhase_=1.0;
    bool animate_=true,hover_=false;
    QTimer frames_;
    QTimer hoverStep_,tipDelay_,scrollEnd_;
    int hotIndex_=-1;
    qreal pocketPinFade_=0.;
    qreal hotAmount_=1.;
    QString shownTip_;
    bool trimQueued_=false;
    bool dropHighlight_=false,previewQueued_=false;
    int reorderPreview_=-1;
    QElapsedTimer motion_;
    NativeDropTargetRegistration drop_;
    Options options_;
    bool dock_=false,railFromLeft_=false,tabHidden_=false;
    card_tabs::Strip tabs_;
    TabRequest tabRequest_;
    std::function<card_tabs::Labels()> joinChoices_;
    mutable qreal pocketWidth_=0.;
    bool titleHover_=false;
    int pressPage_=0;
    std::function<void(aero_dock::Placement)> dockRequest_;
    int presentationDepth_=0,presentations_=0;
    bool presentationPending_=false,presentationDeferred_=false;
    bool titlePaintPending_=false;
    Accept canAdd_,add_,remove_;
    std::function<bool()> closeRequest_;
    std::function<void()> appearanceRequest_,createRequest_,renameRequest_,deleteRequest_;
    std::function<void()> sortName_,sortType_,searchRequest_,settingsRequest_;
    QString highlight_;quint64 highlightToken_=0;
    bool inMenu_=false;
    bool pinned_=false,pinPending_=false,pressPin_=false;
    quint64 pinRevision_=0,pinToken_=0;
    std::function<bool(bool)> pinRequest_;
    card_appearance::Settings appearance_;
    bool appearancePreview_=false;
    int appearanceScroll_=0;
    std::function<void()> quit_;
    QStringList rows_;
    QString pressedPath_;
    // Selection follows references, not viewport slots. The pending gesture
    // is separate so pressing a member does not collapse a multi-selection.
    QSet<QString> selectedKeys_;
    QString selectionAnchor_;
    QStringList pressGroup_;
    WPARAM selectionModifiers_=0;
    // A marquee owns only the pointer capture, not a desktop operation.
    // Its fixed snapshot makes shrinking a rectangle and cancelling reversible.
    struct Marquee {
        QPointF origin;
        QRectF clip,box;
        QSet<QString> before;
        QVector<QRectF> targets;
        int first=0;
    };
    std::optional<Marquee> marquee_;
    void beginMarquee(const QPointF& where){
        auto& m=marquee_.emplace();
        m.origin=where;
        m.clip=contentRect().adjusted(1,file_card::header,-1,-1);
        m.before=selectedKeys_;m.first=offset_;
        const int visible=std::min(pageSize(),int(rows_.size())-m.first);
        m.targets.reserve(visible);
        for(int i=0;i<visible;++i)m.targets.append(rowBox(i).adjusted(1,1,-1,-1));
    }
    void trackMarquee(POINT screen){
        if(!ScreenToClient(window_,&screen))return;
        auto& m=*marquee_;
        const QPointF tip(screen.x/ratio_,screen.y/ratio_);
        // The one-DIP cross-section also supports straight horizontal or
        // vertical sweeps. The rectangle cannot escape the content area.
        auto rect=QRectF(m.origin,tip).normalized();
        rect.setWidth(qMax(1.,rect.width()));rect.setHeight(qMax(1.,rect.height()));
        rect=rect.intersected(m.clip);
        if(m.box==rect)return;
        m.box=rect;
        const bool ctrl=selectionModifiers_&MK_CONTROL,shift=selectionModifiers_&MK_SHIFT;
        auto next=ctrl||shift?m.before:QSet<QString>{};
        for(int i=0;i<m.targets.size();++i){
            if(!rect.intersects(m.targets.at(i)))continue;
            const auto& ref=rows_.at(m.first+i);
            if(ctrl&&!shift&&m.before.contains(ref))next.remove(ref);
            else next.insert(ref);
        }
        selectedKeys_=std::move(next);
        queueDragPreview();
    }
    void finishMarquee(bool commit){
        if(!commit)selectedKeys_=marquee_->before;
        else if(!moved_&&!selectionModifiers_)clearSelection();
        if(commit&&(!selectionModifiers_||!selectedKeys_.contains(selectionAnchor_))){
            selectionAnchor_.clear();
            for(const auto& ref:rows_)if(selectedKeys_.contains(ref)){selectionAnchor_=ref;break;}
        }
        marquee_.reset();
        queueDragPreview();
    }
    void paintMarquee(QPainter& painter)const{
        if(!marquee_||marquee_->box.isEmpty())return;
        painter.save();
        painter.setClipRect(marquee_->clip,Qt::IntersectClip);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto rect=marquee_->box;
        const qreal radius=qMin(3.,qMin(rect.width(),rect.height())*.5);
        painter.setBrush(QColor(35,142,247,46));
        painter.setPen(QPen(QColor(238,250,255,212),2.5));
        painter.drawRoundedRect(rect,radius,radius);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0,105,203,240),1.15));
        painter.drawRoundedRect(rect,radius,radius);
        painter.restore();
    }
    void clearSelection(){selectedKeys_.clear();selectionAnchor_.clear();}
    void selectAllRows(){
        if(pressed_||inMenu_||inQuit_||tabHidden_||!pendingRemoval_.isEmpty()||
           !isExpanded()||rows_.isEmpty())return;
        selectedKeys_=QSet<QString>(rows_.cbegin(),rows_.cend());
        if(selectionAnchor_.isEmpty())selectionAnchor_=rows_.front();
        queueHoverPaint();
    }
    QSet<QString> selectionFor(const QString& path,bool drag)const{
        if(drag&&selectedKeys_.contains(path))return selectedKeys_;
        const bool ctrl=(selectionModifiers_&MK_CONTROL)!=0;
        const int anchor=selectionAnchor_.isEmpty()?-1:int(rows_.indexOf(selectionAnchor_));
        const int target=int(rows_.indexOf(path));
        if(target<0)return {};
        QSet<QString> next=ctrl?selectedKeys_:QSet<QString>{};
        if((selectionModifiers_&MK_SHIFT)&&anchor>=0){
            for(int i=std::min(anchor,target);i<=std::max(anchor,target);++i)next.insert(rows_.at(i));
        }else if(!drag&&ctrl&&next.contains(path))next.remove(path);
        else next.insert(path);
        return next;
    }
    void snapshotPress(WPARAM keys){
        selectionModifiers_=keys&(MK_SHIFT|MK_CONTROL);
        pressGroup_.clear();
        if(pressedPath_.isEmpty())return;
        const auto members=selectionFor(pressedPath_,true);
        if(members.size()<2)return;
        pressGroup_.reserve(members.size());pressGroup_.append(pressedPath_);
        for(const auto& path:rows_)if(path!=pressedPath_&&members.contains(path))pressGroup_.append(path);
    }
    void selectClick(const QString& path){
        selectedKeys_=selectionFor(path,false);
        if(selectedKeys_.isEmpty())selectionAnchor_.clear();
        else if(!(selectionModifiers_&MK_SHIFT)||selectionAnchor_.isEmpty())selectionAnchor_=path;
    }
    struct ItemDetails { QString title; QImage glyph; };
    QHash<QString,ItemDetails> itemDetails_;
    QHash<QString,QImage> originalIcons_;
    std::function<void(unsigned)> geometryChange_;
    void notifyGeometry(unsigned fields){if(geometryChange_&&fields&&!presentationDeferred_)geometryChange_(fields);}
    ReleaseResolver releaseResolver_;
    GroupReleaseResolver groupReleaseResolver_;
    std::function<bool(const QString&,POINT)> pointerDrop_;
    std::function<bool(const QString&,int)> reorder_;
    QTimer sample_;
    int offset_=0;
    RECT workArea_{};
    std::vector<RECT> protectedBounds_;
    bool pressed_=false,moved_=false,pressFold_=false,pressMove_=false,movePending_=false,inQuit_=false;
    POINT lastPointerScreen_{};
    bool hoverPaintPending_=false;
    QString pendingRemoval_;
    std::exception_ptr failure_;
    UINT lastMenuSelection_=0;unsigned menuQueued_=0,menuFired_=0;

    static LRESULT CALLBACK dispatch(HWND w,UINT msg,WPARAM wp,LPARAM lp) noexcept {
        auto* self=reinterpret_cast<PositionProbeCard*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            auto* cs=reinterpret_cast<const CREATESTRUCTW*>(lp);
            self=static_cast<PositionProbeCard*>(cs->lpCreateParams);
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(w,msg,wp,lp);
        try { return self->handle(w,msg,wp,lp); }
        catch (...) {
            self->rememberFailure();
            return 0;
        }
    }

    LRESULT handle(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        switch (msg) {
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            const auto frame=framePixels();
            if (ScreenToClient(w,&p)&&p.x>=0&&p.y>=0&&p.x<frame.width()&&p.y<frame.height())
                return HTCLIENT;
            return HTTRANSPARENT;
        }
        case WM_SETCURSOR: {
            POINT cursor{};
            if(GetCursorPos(&cursor)&&ScreenToClient(w,&cursor)){
                const auto edges=resizeEdges(QPointF(cursor.x/ratio_,cursor.y/ratio_));
                if(edges){
                    int shape=(edges&(Left|Right))&&(edges&(Top|Bottom))?
                        (((edges&Left)&&(edges&Top))||((edges&Right)&&(edges&Bottom))?32642:32643):
                        ((edges&(Left|Right))?32644:32645);
                    SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(shape)));
                    return TRUE;
                }
            }
            SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)));
            return TRUE;
        }
        // ShowWindow/desktop-band placement still do not activate on startup.
        // A real user click may activate so mouse capture works past our edge.
        case WM_MOUSEACTIVATE: return MA_ACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT p{};
            BeginPaint(w,&p);
            EndPaint(w,&p);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT cursor{};
            if(!messagePoint(w,lp,cursor)||pressed_||frames_.isActive()||inQuit_||
               !pendingRemoval_.isEmpty()||resizePending_)return 0;
            resetItemHover();
            const QPointF where(GET_X_LPARAM(lp)/ratio_,GET_Y_LPARAM(lp)/ratio_);
            // A hidden compact pin must not intercept an expand click or drag.
            if((!usesPocket()||!isCollapsed()||hover_||pinPending_)&&pinBox().contains(where)){
                if(pinPending_||!pinRequest_)return 0;
                pressed_=true;moved_=false;pressPin_=true;pressFold_=pressMove_=false;pressedResize_=0;
                pressedPath_.clear();pressScreen_=cursor;lastPointerScreen_=cursor;beginCapture(w);return 0;
            }
            pressPin_=false;
            const unsigned edges=resizeEdges(where);
            if(edges){
                pressed_=true;pressedResize_=edges;moved_=false;
                pressScreen_=cursor;pressedPath_.clear();
                pressFold_=pressMove_=false;
                resizeStart_=screenBounds();
                ghost_.end();ghostActive_=false;
                std::printf("CARD_RESIZE_BEGIN KIND=%s EDGES=%u RECT=%ld,%ld,%ld,%ld\n",
                            options_.grid?"GRID":"FILE",edges,resizeStart_.left,resizeStart_.top,
                            resizeStart_.right,resizeStart_.bottom);
                lastPointerScreen_=cursor;
                beginCapture(w);return 0;
            }
            const auto tabLayout=tabs_.layout(logicalRect());
            const int tabHit=tabLayout.hit(where);
            if(tabHit!=card_tabs::None){
                tabs_.pressed=tabHit;pressed_=true;moved_=false;pressFold_=false;pressedResize_=0;
                pressMove_=!pinned_&&!pinPending_;pressedPath_.clear();
                pressScreen_=lastPointerScreen_=cursor;pressOrigin_=dragAnchorOrigin();
                beginCapture(w);if(pressed_)render();return 0;
            }
            if(dock_&&isExpanded()&&maxOffset()>0){
                const int page=aero_dock::pageAt(logicalRect(),where);
                if(page){
                    if(nextPage(page)==offset_)return 0;
                    pressPage_=page;pressed_=true;moved_=false;
                    pressFold_=pressMove_=false;pressedResize_=0;pressedPath_.clear();
                    pressScreen_=cursor;lastPointerScreen_=cursor;
                    beginCapture(w);if(pressed_)render();return 0;
                }
            }
            const int at=atPosition(where);
            pressFold_=targetPhase_>.5&&foldBox().contains(where);
            const bool collapsed=targetPhase_<.5;
            // Resize, pin and fold win hit testing. On non-empty cards the
            // header moves the card; blank content selects even when pinned.
            const bool box=at<0&&!pressFold_&&isExpanded()&&!rows_.isEmpty()&&!tabLayout.overRail(where)&&
                           where.y()>=(dock_?qreal(aero_dock::header):file_card::header);
            pressMove_=at<0&&!pressFold_&&!box&&!pinned_&&!pinPending_;
            if(box)beginMarquee(where);
            else if(at<0&&!pressFold_&&!selectedKeys_.isEmpty()){
                clearSelection();render();
            }
            if(at<0&&!pressFold_&&!pressMove_&&!collapsed&&!box)return 0;
            pressedPath_=at>=0&&!pressFold_?rows_.at(at):QString{};
            snapshotPress(wp);
            pressed_=true;
            moved_=false;
            pressScreen_=cursor;
            pressOrigin_=dragAnchorOrigin();
            lastPointerScreen_=cursor;
            if(!pressedPath_.isEmpty())std::puts("ITEM_DRAG_PRESS=OBSERVED");
            else if(pressMove_)std::puts("CARD_MOVE_HANDLE=OBSERVED");
            beginCapture(w);
            // Paint once before returning, even if button-up is already queued.
            if(pressed_&&!pressedPath_.isEmpty())render();
            return 0;
        }
        case WM_MOUSEMOVE: {
            if(!hover_){
                hover_=true;
                if(pocketPinFade_>0.){pocketPinFade_=0.;hoverStep_.stop();}
                TRACKMOUSEEVENT leave{sizeof leave,TME_LEAVE,w,0};
                TrackMouseEvent(&leave);
                queueHoverPaint();
            }
            if(!pressed_&&!(wp&MK_LBUTTON))trackItemHover(QPointF(GET_X_LPARAM(lp)/ratio_,GET_Y_LPARAM(lp)/ratio_));
            if(pressed_){
                POINT point{};
                if(messagePoint(w,lp,point)){
                    lastPointerScreen_=point;
                    if(wp&MK_LBUTTON)trackPress(point);
                    else finishPress(false,point);
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            const bool fade=usesPocket()&&isCollapsed()&&hover_&&animate_&&!pressed_&&!inQuit_;
            hover_=false;resetItemHover();
            if(fade){pocketPinFade_=.75;hoverStep_.start(24);}
            queueHoverPaint();
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT point{};
            if(messagePoint(w,lp,point))finishPress(true,point);
            else finishPress(false,lastPointerScreen_);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if(wp&(MK_CONTROL|MK_SHIFT))return handle(w,WM_LBUTTONDOWN,wp,lp);
            const int at=atPosition(QPointF(GET_X_LPARAM(lp)/ratio_,GET_Y_LPARAM(lp)/ratio_));
            // A fast re-press on the last Ctrl-clicked member starts a group
            // drag, not a double-click launch of one program.
            if(at>=0&&selectedKeys_.size()>1&&selectedKeys_.contains(rows_.at(at)))
                return handle(w,WM_LBUTTONDOWN,wp,lp);
            if(at>=0)openItem(rows_.at(at));
            else if(isExpanded())return handle(w,WM_LBUTTONDOWN,wp,lp);
            return 0;
        }
        case WM_CANCELMODE:
            finishPress(false,lastPointerScreen_);
            return 0;
        case WM_CAPTURECHANGED:
            if(pressed_&&reinterpret_cast<HWND>(lp)!=w)finishPress(false,lastPointerScreen_);
            return 0;
        case WM_KILLFOCUS:
            // SetFocus during first activation can target this very same HWND.
            // Do not cancel its first click or release its capture in that case.
            if(!inMenu_&&reinterpret_cast<HWND>(wp)!=w){
                if(marquee_||pressPage_||tabs_.pressed!=card_tabs::None)finishPress(false,lastPointerScreen_);
                clearSelection();
                resetItemHover();
                // A release after switching windows must not reselect the item.
                // A real drag still owns its cross-window drop transaction.
                if(pressed_&&!moved_&&!pressedPath_.isEmpty())finishPress(false,lastPointerScreen_);
                queueHoverPaint();
            }
            return DefWindowProcW(w,msg,wp,lp);
        case WM_KEYDOWN:
            if(wp==VK_TAB&&(GetKeyState(VK_CONTROL)&0x8000)&&canTurnTab()){
                turnTab((GetKeyState(VK_SHIFT)&0x8000)?-1:1);return 0;
            }
            if(wp==VK_ESCAPE&&pressed_){finishPress(false,lastPointerScreen_);return 0;}
            if(wp==VK_ESCAPE&&!selectedKeys_.isEmpty()){
                clearSelection();queueHoverPaint();return 0;
            }
            if(!pressed_&&!inMenu_&&!inQuit_&&!tabHidden_&&isExpanded()&&!frames_.isActive()&&
               (wp==VK_NEXT||wp==VK_PRIOR||wp==VK_HOME||wp==VK_END)){
                scrollToOffset(wp==VK_HOME?0:wp==VK_END?maxOffset():nextPage(wp==VK_NEXT?1:-1));
                return 0;
            }
            if(wp=='A'&&(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000)){
                selectAllRows();return 0;
            }
            return DefWindowProcW(w,msg,wp,lp);
        case WM_MOUSEWHEEL: {
            if(canTurnTab()){
                POINT cursor{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                if(ScreenToClient(w,&cursor)){
                    const QPointF pt(cursor.x/ratio_,cursor.y/ratio_);
                    if((pt.y()>=0.&&pt.y()<file_card::header)||tabs_.layout(logicalRect()).overRail(pt)){
                        turnTab(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1);return 0;
                    }
                }
            }
            const int next=std::clamp(offset_+(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1),0,maxOffset());
            if(!pressed_&&isExpanded()&&offset_!=next){
                resetItemHover();offset_=next;
                if(!usesTiles())scrollEnd_.start(750);
                if(hover_){POINT cursor{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                    if(ScreenToClient(w,&cursor))trackItemHover(QPointF(cursor.x/ratio_,cursor.y/ratio_));}
                if(!appearancePreview_)notifyGeometry(Scroll);queueHoverPaint();
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            if(pressed_||inQuit_)return 0;
            resetItemHover();
            const QPointF p(GET_X_LPARAM(lp)/ratio_,GET_Y_LPARAM(lp)/ratio_);
            const int at=atPosition(p);
            const QString path=at>=0?rows_.at(at):QString{};
            POINT location{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(!ClientToScreen(w,&location))return 0;
            const HMENU menu=CreatePopupMenu();
            if(!menu)return 0;
            if(!path.isEmpty()){
                AppendMenuW(menu,MF_STRING,1,L"打开");
                AppendMenuW(menu,MF_STRING,2,L"移出卡片");
                AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            }
            if(isExpanded()&&!rows_.isEmpty())AppendMenuW(menu,MF_STRING,SelectAllId,L"全选\tCtrl+A");
            AppendMenuW(menu,MF_STRING,3,targetPhase_>.5?L"收起":L"展开");
            if(pinRequest_)AppendMenuW(menu,MF_STRING|(pinned_?MF_CHECKED:0)|(pinPending_?MF_GRAYED:0),13,pinned_?L"取消固定":L"固定位置和大小");
            appendDockMenu(menu);
            if(appearanceRequest_)AppendMenuW(menu,MF_STRING,5,L"外观设置…");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            if(createRequest_)AppendMenuW(menu,MF_STRING,6,L"新建卡片…");
            // Attach first so DestroyMenu(root) owns each child. In low-resource
            // situations append in place instead of losing a command.
            auto submenu=[menu](const wchar_t* title){
                const HMENU child=CreatePopupMenu();
                if(child&&AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(child),title))return child;
                if(child)DestroyMenu(child);
                return menu;
            };
            const auto choices=tabRequest_&&joinChoices_?joinChoices_():card_tabs::Labels{};
            HMENU pageMenu=menu;
            if(tabRequest_){
                pageMenu=submenu(L"标签页");
                AppendMenuW(pageMenu,MF_STRING,15,L"新建标签页…");
                if(!choices.isEmpty())appendPages(pageMenu,L"合并为标签页",choices,JoinStart,-1);
                if(tabs_.grouped()){
                    appendPages(pageMenu,L"切换标签页",tabs_.labels,PageStart,tabs_.current);
                    appendTabPosition(pageMenu);
                    AppendMenuW(pageMenu,MF_SEPARATOR,0,nullptr);
                    AppendMenuW(pageMenu,MF_STRING,16,L"拆出当前页");
                    if(tabs_.labels.size()>2)AppendMenuW(pageMenu,MF_STRING,17,L"全部拆分");
                }
            }
            const auto editMenu=tabs_.grouped()?pageMenu:menu;
            if(editMenu!=menu&&(renameRequest_||deleteRequest_))AppendMenuW(editMenu,MF_SEPARATOR,0,nullptr);
            if(renameRequest_)AppendMenuW(editMenu,MF_STRING,7,tabs_.grouped()?L"重命名当前页…":L"重命名…");
            if(deleteRequest_)AppendMenuW(editMenu,MF_STRING,8,tabs_.grouped()?L"删除当前页…":L"删除卡片…");
            const auto sortMenu=sortName_&&sortType_?submenu(L"排序方式"):menu;
            if(sortName_)AppendMenuW(sortMenu,MF_STRING,9,L"按名称排序");
            if(sortType_)AppendMenuW(sortMenu,MF_STRING,10,L"按类型排序");
            if(searchRequest_)AppendMenuW(menu,MF_STRING,11,L"搜索…");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            if(settingsRequest_)AppendMenuW(menu,MF_STRING,12,L"设置中心…");
            AppendMenuW(menu,MF_STRING,4,L"退出 AeroNest");
            inMenu_=true;
            const UINT selected=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                                                location.x,location.y,w,nullptr);
            lastMenuSelection_=selected;
            inMenu_=false;
            DestroyMenu(menu);
            if(selected==SelectAllId){SetFocus(w);selectAllRows();}
            else if(selected==1)openItem(path);
            else if(selected==2&&!path.isEmpty())queueRowDrop(path,false,{});
            else if(selected==3)toggleCollapsed();
            else if(selected==4)closeFromMessage();
            else if(selected==5)queueMenuRequest(&PositionProbeCard::appearanceRequest_);
            else if(selected==6)queueMenuRequest(&PositionProbeCard::createRequest_);
            else if(selected==7)queueMenuRequest(&PositionProbeCard::renameRequest_);
            else if(selected==8)queueMenuRequest(&PositionProbeCard::deleteRequest_);
            else if(selected==9)queueMenuRequest(&PositionProbeCard::sortName_);
            else if(selected==10)queueMenuRequest(&PositionProbeCard::sortType_);
            else if(selected==11)queueMenuRequest(&PositionProbeCard::searchRequest_);
            else if(selected==12)queueMenuRequest(&PositionProbeCard::settingsRequest_);
            else if(selected==13)queuePinRequest();
            else if(selected==DockToggleId||selected==DockLeftId||selected==DockRightId)requestDock(selected);
            else if(selected==15)queueTabRequest(card_tabs::Command::Create);
            else if(selected==16)queueTabRequest(card_tabs::Command::Detach);
            else if(selected==17)queueTabRequest(card_tabs::Command::Dissolve);
            else if(selected>=TabsTopId&&selected<=TabsRightId)requestTabPosition(selected);
            else if(selected>=JoinStart&&selected-JoinStart<UINT(choices.size()))
                queueTabRequest(card_tabs::Command::Merge,choices.at(selected-JoinStart).id);
            else if(selected>=PageStart&&selected-PageStart<UINT(tabs_.labels.size()))
                chooseTab(int(selected-PageStart));
            return 0;
        }
        case WM_CLOSE:
            closeFromMessage();
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(w,GWLP_USERDATA,0);
            if(window_==w){
                // Also balance a registration if Windows destroys the HWND
                // without going through our WM_CLOSE/destructor path.
                drop_.detach();
                window_=nullptr;
            }
            return DefWindowProcW(w,msg,wp,lp);
        default:
            return DefWindowProcW(w,msg,wp,lp);
        }
    }

    static constexpr UINT SelectAllId=23,JoinStart=100,PageStart=200;
    enum : UINT { TabsTopId=18, TabsLeftId, TabsRightId };
    enum : UINT { DockToggleId=14, DockLeftId=21, DockRightId=22 };
    void appendDockMenu(HMENU root)const{
        if(tabs_.grouped()||!dockRequest_)return;
        if(dock_)
            AppendMenuW(root,MF_STRING,DockToggleId,options_.grid?L"切换为快捷方式网格":L"切换为文件列表");
        // Keep the one-click grid shortcut. A file list can pick an edge
        // directly, without opening a rail over the other side first.
        if(!dock_&&options_.grid){
            AppendMenuW(root,MF_STRING,DockToggleId,L"切换为侧边栏");
            return;
        }
        const auto menu=CreatePopupMenu();if(!menu)return;
        AppendMenuW(menu,MF_STRING,DockLeftId,L"左侧停靠");
        AppendMenuW(menu,MF_STRING,DockRightId,L"右侧停靠");
        if(dock_){
            const auto edge=aero_dock::edgeFor((workArea_.right-workArea_.left)/ratio_,persistentState().anchorDip.x());
            if(edge)CheckMenuRadioItem(menu,DockLeftId,DockRightId,edge<0?DockLeftId:DockRightId,MF_BYCOMMAND);
        }else{
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,DockToggleId,L"上次位置或自动放置");
        }
        if(!AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(menu),dock_?L"侧边栏位置":L"切换为侧边栏"))
            DestroyMenu(menu);
    }
    void requestDock(UINT id){
        using Placement=aero_dock::Placement;
        if(tabs_.grouped()||!dockRequest_)return;
        if(id!=DockToggleId&&id!=DockLeftId&&id!=DockRightId)return;
        queueMenuRequest(&PositionProbeCard::dockRequest_,id==DockLeftId?Placement::Left:
                         id==DockRightId?Placement::Right:Placement::Toggle);
    }
    void appendTabPosition(HMENU root)const{
        if(!tabs_.grouped())return;
        const auto menu=CreatePopupMenu();if(!menu)return;
        AppendMenuW(menu,MF_STRING,TabsTopId,L"顶部（横向）");
        AppendMenuW(menu,MF_STRING,TabsLeftId,L"左侧（竖向）");
        AppendMenuW(menu,MF_STRING,TabsRightId,L"右侧（竖向）");
        const UINT current=tabs_.position==card_tabs::Position::Left?TabsLeftId:
            tabs_.position==card_tabs::Position::Right?TabsRightId:TabsTopId;
        CheckMenuRadioItem(menu,TabsTopId,TabsRightId,current,MF_BYCOMMAND);
        if(!AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(menu),L"标签位置"))DestroyMenu(menu);
    }
    void requestTabPosition(UINT id){
        using Command=card_tabs::Command;
        switch(id){
        case TabsTopId:   queueTabRequest(Command::TabsTop);break;
        case TabsLeftId:  queueTabRequest(Command::TabsLeft);break;
        case TabsRightId: queueTabRequest(Command::TabsRight);break;
        }
    }
    static void fillPages(HMENU menu,const card_tabs::Labels& labels,UINT first,int checked){
        for(int i=0;i<labels.size();++i){
            // Suppress menu mnemonics in names supplied by the user.
            const auto text=QString(labels[i].text).replace(u'&',QStringLiteral("&&")).toStdWString();
            AppendMenuW(menu,MF_STRING|(i==checked?MF_CHECKED:0),first+i,text.c_str());
        }
    }
    static void appendPages(HMENU root,const wchar_t* name,const card_tabs::Labels& labels,UINT first,int checked){
        const auto sub=CreatePopupMenu();if(!sub)return;
        fillPages(sub,labels,first,checked);
        if(!AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),name))DestroyMenu(sub);
    }
    void queueTabRequest(card_tabs::Command action,QString id={}){
        if(!tabRequest_||!window_||inQuit_||tabHidden_)return;
        QTimer::singleShot(0,&sample_,[this,action,id=std::move(id)]{
            if(!window_||inQuit_||tabHidden_)return;
            try{if(auto callback=tabRequest_)callback(action,id);}
            catch(...){rememberFailure();}
        });
    }
    bool canTurnTab()const{
        return tabs_.grouped()&&!tabHidden_&&!inMenu_&&!pressed_&&!inQuit_&&!frames_.isActive();
    }
    void turnTab(int delta){
        const int n=int(tabs_.labels.size());
        if(n>1)chooseTab((tabs_.current+n+delta)%n);
    }
    void chooseTab(int i){
        if(!canTurnTab())return;
        if(i==card_tabs::More){
            const auto more=screenRect(tabs_.layout(logicalRect()).more);
            const auto menu=CreatePopupMenu();if(!menu)return;
            fillPages(menu,tabs_.labels,PageStart,tabs_.current);
            inMenu_=true;
            const auto selected=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                                                 more.left,more.bottom,window_,nullptr);
            inMenu_=false;DestroyMenu(menu);
            if(selected<int(PageStart))return;
            i=int(selected)-int(PageStart);
        }
        if(i<0||i>=tabs_.labels.size())return;
        if(i==tabs_.current){if(isCollapsed())toggleCollapsed();return;}
        queueTabRequest(card_tabs::Command::Select,tabs_.labels.at(i).id);
    }

    template<class... Args>
    void queueMenuRequest(std::function<void(Args...)> PositionProbeCard::*request,Args... args) {
        ++menuQueued_;
        QTimer::singleShot(0,&sample_,[this,request,args...]{
            if(!window_||inQuit_||tabHidden_)return;
            ++menuFired_;
            try {
                if(const auto callback=this->*request)callback(args...);
            }catch(...){rememberFailure();}
        });
    }

    void rememberFailure() noexcept {
        reorderPreview_=-1;dropHighlight_=false;
        if (!failure_||retryableFrameFailure()) failure_=std::current_exception();
        pressed_=false;pressedResize_=0;pressGroup_.clear();marquee_.reset();
        releaseOwnCapture();
        sample_.stop();
        frames_.stop();
        movePending_=false;resizePending_=false;
        ghost_.end();ghostActive_=false;
    }

    qreal expandedWidthDip() const { return expandedSizeDip_.width(); }
    qreal expandedHeightDip() const { return expandedSizeDip_.height(); }
    // options_.grid is the content type, not the presentation. A docked
    // file keeps its filename and drop rules but draws the rail's cells.
    bool usesTiles() const noexcept {return options_.grid||dock_;}
    bool usesPocket() const noexcept {return usesTiles()&&!tabs_.grouped();}
    QSize framePixels() const {
        const bool pocket=usesPocket();
        // A fully open window has no pocket contribution. During deferred
        // startup it may even become a grouped tab before the first paint.
        if(pocket&&phase_!=1.0&&pocketWidth_<=0.)
            pocketWidth_=card_tabs::pocketWidth(options_.title.isEmpty()?card_tabs::fallback(options_.grid):options_.title);
        const qreal mini=std::min(pocketWidth_,qreal(workArea_.right-workArea_.left)/ratio_);
        const int w=pocket?qRound((phase_==1.0?expandedWidthDip():mini+(expandedWidthDip()-mini)*phase_)*ratio_):width_;
        const int h=pocket?qRound((pocketSide_+(expandedHeightDip()-pocketSide_)*phase_)*ratio_):
            qRound((file_card::foldedHeight+(expandedHeightDip()-file_card::foldedHeight)*phase_)*ratio_);
        return QSize(qMax(1,w),qMax(1,h));
    }
    QRectF logicalRect() const {
        const auto shape=framePixels();
        return QRectF(0,0,shape.width()/ratio_,shape.height()/ratio_);
    }
    QRectF contentRect() const {return tabs_.layout(logicalRect()).body;}
    QPoint foldShift(int visibleWidth) const {
        return QPoint(dock_&&railFromLeft_?0:width_-visibleWidth,0);
    }
    QPoint frameOriginAt(QPoint origin) const {
        const auto size=framePixels();
        const auto visible=origin+foldShift(size.width());
        return QPoint(std::clamp(visible.x(),int(workArea_.left),
                                 std::max(int(workArea_.left),int(workArea_.right)-size.width())),
                      std::clamp(visible.y(),int(workArea_.top),
                                 std::max(int(workArea_.top),int(workArea_.bottom)-size.height())));
    }
    QPoint frameOrigin() const { return frameOriginAt(screenOrigin_); }
    QPoint boundedMoveOrigin(QPoint origin) const {
        return frameOriginAt(origin)-foldShift(framePixels().width());
    }
    QPoint dragAnchorOrigin() const {
        // Rebase each gesture on the displayed frame, not its possibly offscreen
        // right-anchored expanded origin. Keep the raw pin through fold animation.
        return frameOrigin()-foldShift(framePixels().width());
    }
    int capacityIn(const QRectF& body) const {
        if(dock_)return aero_dock::capacity(body);
        return options_.grid?glassGridCapacity(body):file_card::rowsVisible(body,appearance_);
    }
    int pageSize() const { return capacityIn(contentRect()); }
    int expandedPageSize() const {
        // Use the same pixel-rounded DIP width as painting at fractional DPI.
        const QRectF expanded(0,0,width_/ratio_,height_/ratio_);
        return capacityIn(tabs_.layout(expanded).body);
    }
    int maxOffset() const {
        // A folded bar has no list viewport. Keep its scroll range based on
        // the expanded card so changing font size while folded cannot leave
        // an invalid last page when it opens again.
        return std::max(0,int(rows_.size())-expandedPageSize());
    }
    int nextPage(int step) const {
        return aero_dock::adjacentPage(offset_,int(rows_.size()),expandedPageSize(),step);
    }
    void scrollToOffset(int next){
        next=std::clamp(next,0,maxOffset());
        if(offset_==next)return;
        resetItemHover();offset_=next;
        if(!usesTiles())scrollEnd_.start(750);
        notifyGeometry(Scroll);queueHoverPaint();
    }
    QRectF rowBox(int index) const {return rowBox(index,contentRect());}
    QRectF rowBox(int index,const QRectF& bounds) const {
        if(dock_)return aero_dock::cell(bounds,index);
        return options_.grid?glassGridTile(bounds,index):file_card::row(bounds,index,appearance_);
    }
    enum Edge : unsigned { Left=1,Right=2,Top=4,Bottom=8 };
    unsigned resizeEdges(QPointF point) const {
        if(!isExpanded()||frames_.isActive()||inQuit_||pinned_||pinPending_)return 0;
        const auto b=logicalRect();
        if(!b.contains(point))return 0;
        constexpr qreal grip=6.0,corner=18.0;
        if(dock_)return point.y()<=5.?Top:point.y()>=b.height()-5.?Bottom:0u;
        const bool left=point.x()<=corner,right=point.x()>=b.width()-corner;
        const bool top=point.y()<=corner,bottom=point.y()>=b.height()-corner;
        // The last rail button can meet the diagonal resize zone on a short
        // card. Its painted pixels stay clickable; the outer grip stays free.
        if(bottom&&(left||right)&&tabs_.position!=card_tabs::Position::Top&&
           tabs_.layout(b).hit(point)!=card_tabs::None)return 0;
        // The physical 2px corner is transparent on rounded glass. A visible
        // diagonal grab at 14 DIP still belongs to the corner resize target.
        if((left||right)&&(top||bottom))
            return (left?Left:Right)|(top?Top:Bottom);
        unsigned mask=0;
        if(point.x()<=grip)mask|=Left;
        else if(point.x()>=b.width()-grip)mask|=Right;
        if(point.y()<=grip)mask|=Top;
        else if(point.y()>=b.height()-grip)mask|=Bottom;
        return mask;
    }
    QRectF foldBox() const { return dock_&&isExpanded()?aero_dock::fold(logicalRect()):glassFoldButton(logicalRect()); }
    QRectF pinBox() const {return dock_&&isExpanded()?aero_dock::pin(logicalRect()):glassPinButton(logicalRect(),usesPocket()&&isCollapsed());}
    void queuePinRequest(){
        if(pinPending_||!pinRequest_||!window_||inQuit_)return;
        pinPending_=true;const bool value=!pinned_;const auto revision=pinRevision_,token=++pinToken_;
        queueHoverPaint();QPointer<QObject> life(&sample_);
        QTimer::singleShot(0,&sample_,[this,life,value,revision,token]{
            if(!life||!window_||inQuit_||token!=pinToken_)return;
            if(revision!=pinRevision_){pinPending_=false;queueHoverPaint();return;}
            const auto callback=pinRequest_;
            try{
                const bool applied=callback&&callback(value);
                if(!life)return;
                if(token!=pinToken_)return;
                pinPending_=false;
                if(applied&&(revision==pinRevision_||pinned_==value))setPinned(value);
                queueHoverPaint();
            }catch(...){if(life){pinPending_=false;rememberFailure();}}
        });
    }
    QRectF moveHandle() const {
        const auto bounds=logicalRect();
        if(targetPhase_<.5)return bounds;
        if(dock_)return aero_dock::handle(bounds);
        const qreal rightReserve=targetPhase_>.5?44.0:9.0;
        return QRectF(7.0,5.0,qMax<qreal>(0.0,bounds.width()-rightReserve-7.0),
                      qMin<qreal>(25.0,bounds.height()*.44));
    }
    int atPosition(QPointF p) const {
        if(!isExpanded())return -1;
        const auto body=contentRect();
        if(!body.contains(p))return -1;
        const int capacity=capacityIn(body);
        for(int i=0;i<capacity&&offset_+i<rows_.size();++i){
            auto box=rowBox(i,body);
            if(!usesTiles())box.adjust(0,1,0,-1);
            if(box.contains(p))return offset_+i;
        }
        return -1;
    }
    void resetItemHover() {
        hotIndex_=-1;hotAmount_=1.;tabs_.hot=card_tabs::None;titleHover_=false;hoverStep_.stop();tipDelay_.stop();
        pocketPinFade_=0.;
        if(!shownTip_.isEmpty()){
            if(QToolTip::isVisible()&&QToolTip::text()==shownTip_)QToolTip::hideText();
            shownTip_.clear();
        }
    }
    void trackItemHover(QPointF pt) {
        if(pressed_||inQuit_||frames_.isActive()||!window_||tabHidden_)return;
        const int tab=tabs_.layout(logicalRect()).hit(pt);
        const bool title=!tabs_.grouped()&&isCollapsed()&&!pinBox().contains(pt);
        if(tab!=tabs_.hot||title!=titleHover_){
            resetItemHover();tabs_.hot=tab;titleHover_=title;
            if(title||tab!=card_tabs::None)tipDelay_.start(460);
            queueHoverPaint();
        }
        if(!isExpanded()||tab!=card_tabs::None||title)return;
        // Most native mouse messages stay inside the same item. No relayout,
        // icon loading, or full surface refresh for that case.
        if(hotIndex_>=offset_&&hotIndex_<rows_.size()&&rowBox(hotIndex_-offset_).contains(pt))return;
        const int index=atPosition(pt);
        if(index==hotIndex_)return;
        resetItemHover();hotIndex_=index;
        if(index>=0){
            if(usesTiles()&&animate_&&qint64(width_)*height_<=1600000){
                hotAmount_=.36;hoverStep_.start(35);
            }
            tipDelay_.start(520);
        }
        queueHoverPaint();
    }
    void showLongName() {
        if(!window_||!hover_||pressed_||inMenu_||inQuit_||tabHidden_)return;
        if(titleHover_||tabs_.hot!=card_tabs::None){
            QString label;
            if(titleHover_)label=displayTitle().isEmpty()?card_tabs::fallback(options_.grid):displayTitle();
            else if(tabs_.hot==card_tabs::More)label=QStringLiteral("全部标签页");
            else if(tabs_.hot>=0&&tabs_.hot<tabs_.labels.size())label=tabs_.labels.at(tabs_.hot).text;
            if(label.isEmpty())return;
            shownTip_=QStringLiteral("<qt>")+label.toHtmlEscaped()+QStringLiteral("</qt>");
            QToolTip::showText(QCursor::pos(),shownTip_,nullptr,QRect(),4000);return;
        }
        if(!isExpanded()||
           hotIndex_<offset_||hotIndex_>=rows_.size())return;
        POINT pt{};
        if(!GetCursorPos(&pt)||WindowFromPoint(pt)!=window_||!ScreenToClient(window_,&pt)||
           atPosition(QPointF(pt.x/ratio_,pt.y/ratio_))!=hotIndex_)return;
        const auto text=titleFor(rows_.at(hotIndex_));
        if(text.isEmpty())return;
        const auto b=contentRect();const auto item=hotIndex_-offset_;
        if(usesTiles()) {
            const auto font=dock_?aero_dock::railFont(options_.grid?0:appearance_.fileFontSize):card_visual::labelFont();
            const auto width=(dock_?aero_dock::label(b,item):glassGridLabel(b,item)).width()-2;
            const bool fits=dock_?card_text::advance(text,font)<=width:
                                  card_visual::twoLines(text,font,width).size()<2;
            if(fits&&text==displayLabel(rows_.at(hotIndex_)))return;
        } else if(card_text::advance(text,file_card::bodyFont(appearance_))
                  <=file_card::labelBox(b,item,appearance_).width())return;
        // A user-defined Shell label is plain text, never rich-text markup.
        shownTip_=QStringLiteral("<qt>")+text.toHtmlEscaped()+QStringLiteral("</qt>");
        QToolTip::showText(QCursor::pos(),shownTip_,nullptr,QRect(),4000);
    }
    QString titleFor(const QString &key) const {
        if(const auto i=itemDetails_.constFind(key);i!=itemDetails_.constEnd()&&!i->title.isEmpty())
            return i->title;
        const QString filename=QFileInfo(key).fileName();
        return filename.isEmpty()?key:filename;
    }
    RECT screenRect(const QRectF &box) const {
        const auto start=screenPoint(box.topLeft()),end=screenPoint(box.bottomRight());
        return RECT{start.x,start.y,end.x,end.y};
    }
    void openItem(const QString &path) {
        if(path.isEmpty())return;
        (void)async_shell::request(QDir::toNativeSeparators(path).toStdWString());
    }
    QImage imageFor(const QString &path) {
        if(const auto i=itemDetails_.constFind(path);i!=itemDetails_.constEnd()&&!i->glyph.isNull())
            return i->glyph;
        if(const auto i=originalIcons_.constFind(path);i!=originalIcons_.constEnd())return i.value();
        const auto wide=QDir::toNativeSeparators(path).toStdWString();
        SHFILEINFOW result{};
        QImage image;
        if(SHGetFileInfoW(wide.c_str(),0,&result,sizeof result,
                          SHGFI_ICON|(usesTiles()?SHGFI_LARGEICON:SHGFI_SMALLICON))&&result.hIcon){
            image=QImage::fromHICON(result.hIcon);
            DestroyIcon(result.hIcon);
        }
        if(originalIcons_.size()>256)originalIcons_.clear();
        originalIcons_.insert(path,image);
        return image;
    }

    POINT screenPoint(QPointF p) const {
        POINT out{qRound(p.x()*ratio_),qRound(p.y()*ratio_)};
        if (!window_ || !ClientToScreen(window_,&out)) return {-1,-1};
        return out;
    }

    bool nativeBlank(POINT p) const {
        // Only an Explorer wallpaper/host hit while our overlay owns the
        // desktop can accept a release. If Explorer has restored the list,
        // leave the item untouched: never enter cross-thread UIA here.
        if(!list_||!host_||!PtInRect(&workArea_,p)||IsWindowVisible(list_)||
           !IsWindowVisible(host_))return false;
        const HWND hit=WindowFromPoint(p);
        if(!hit)return false;
        if(hit==host_)return true;
        const HWND root=GetAncestor(host_,GA_ROOT);
        if(!root||hit!=root)return false;
        wchar_t kind[32]{};
        return GetClassNameW(root,kind,int(sizeof kind/sizeof *kind))>0&&
               (wcscmp(kind,L"Progman")==0||wcscmp(kind,L"WorkerW")==0);
    }

    void queueDragPreview() {
        if(previewQueued_||inQuit_)return;
        previewQueued_=true;
        // Keep painting outside the Explorer OLE callback and coalesce mouse moves.
        QTimer::singleShot(0,&sample_,[this]{
            previewQueued_=false;
            if(!window_||inQuit_||frames_.isActive())return;
            try{render();}catch(...){rememberFailure();}
        });
    }
    void queueHoverPaint() {
        if(hoverPaintPending_||pressed_||frames_.isActive()||inQuit_)return;
        hoverPaintPending_=true;
        QTimer::singleShot(0,&sample_,[this] {
            hoverPaintPending_=false;
            if(!window_||pressed_||frames_.isActive()||inQuit_)return;
            try{render();}catch(...){rememberFailure();}
        });
    }

    int reorderIndexAt(POINT release) const {
        if(!isExpanded()||!ScreenToClient(window_,&release))return -1;
        const int hit=atPosition(QPointF(release.x/ratio_,release.y/ratio_));
        return hit>=0?hit:int(rows_.size())-1;
    }
    bool reorderRow(const QString& path,int target){
        const int from=rows_.indexOf(path);
        if(from<0||target<0||target>=rows_.size())return false;
        if(from==target)return true;
        if(reorder_)return reorder_(path,target);
        rows_.move(from,target);
        render();
        return true;
    }

    struct ReleasedHit { bool self=false; int row=-1; bool routed=false; DropCommit commit; };
    ReleasedHit bindReleasedHit(const QString& path,POINT release){
        ReleasedHit result;
        if(pressGroup_.size()>1){
            // A rejected group must never fall through to a one-item drop.
            result.routed=true;
            if(groupReleaseResolver_){
                const QSet<QString> current(rows_.cbegin(),rows_.cend());
                for(const auto& item:pressGroup_)if(!current.contains(item))return result;
                result.commit=groupReleaseResolver_(pressGroup_,release,WindowFromPoint(release));
            }
            return result;
        }
        if(!releaseResolver_){
            result.self=over(release,window_);
            if(result.self)result.row=reorderIndexAt(release);
            return result;
        }
        const auto hit=WindowFromPoint(release);
        result.self=hit==window_||(hit&&IsChild(window_,hit));
        if(result.self)result.row=reorderIndexAt(release);
        result.routed=true;result.commit=releaseResolver_(path,release,hit,result.row);
        return result;
    }
    void queueRowDrop(const QString& path,bool pointer,POINT release){
        queueBoundRowDrop(path,pointer,release,ReleasedHit{});
    }
    void queueBoundRowDrop(const QString &path,bool pointer,POINT release,ReleasedHit released) {
        if(path.isEmpty()||!pendingRemoval_.isEmpty()||inQuit_)return;
        pendingRemoval_=path;
        // Never mutate the desktop mirror while inside a native input handler
        // (or its capture/cancel dispatch). Context object cancels on teardown.
        QTimer::singleShot(0,&sample_,[this,path,pointer,release,released=std::move(released)] {
            struct ClearPending { QString &key; ~ClearPending(){key.clear();} } clear{pendingRemoval_};
            if(!window_||inQuit_)return;
            try{
                if(pointer&&released.routed){
                    const bool accepted=released.commit&&released.commit();
                    std::puts(accepted?"ITEM_BOUND_DROP=ACCEPTED":"ITEM_BOUND_DROP=REJECTED");return;
                }
                if(pointer&&released.self){
                    std::puts(reorderRow(path,released.row)?"ITEM_REORDER=PASS":"ITEM_REORDER=REJECTED");
                    return;
                }
                if(pointer&&pointerDrop_){
                    // The router owns both transfer and desktop placement.
                    // A rejected transaction must retain the source row, not
                    // fall through to the legacy remove-at-native-position path.
                    const bool accepted=pointerDrop_(path,release);
                    std::puts(accepted?"ITEM_CARD_TRANSFER=PASS":"ITEM_POINTER_DROP=REJECTED");
                    return;
                }
                if(pointer&&!nativeBlank(release)){
                    std::puts("ITEM_DRAG_DROP_REJECTED=NOT_BLANK_DESKTOP");
                    return;
                }
                std::puts(pointer?"ITEM_DRAG_DISPATCH=BEGIN":"ITEM_MENU_REMOVE_DISPATCH=BEGIN");
                const bool moved=completeRowDrop(path);
                if(pointer)std::puts(moved?"ITEM_DRAG_COMMIT=PASS":"ITEM_DRAG_COMMIT=REJECTED");
                else std::puts(moved?"ITEM_MENU_REMOVE_COMMIT=PASS":"ITEM_MENU_REMOVE_COMMIT=REJECTED");
            } catch(const std::exception &e){
                std::fprintf(stderr,"ITEM_TRANSFER_ERROR=%s\n",e.what());
                rememberFailure();
            } catch(...){
                std::puts("ITEM_TRANSFER_ERROR=UNKNOWN");
                rememberFailure();
            }
        });
    }

    bool placementAllowed(QPoint topLeft) const {
        const auto size=framePixels();
        const auto visible=topLeft+foldShift(size.width());
        const RECT proposed{visible.x(),visible.y(),visible.x()+size.width(),visible.y()+size.height()};
        if(proposed.left<workArea_.left||proposed.top<workArea_.top||
           proposed.right>workArea_.right||proposed.bottom>workArea_.bottom)return false;
        // Manual movement behaves like a normal desktop window. Initial card
        // creation still chooses a clear area; dragging may cross other items.
        return true;
    }
    // Snap only at release. An item drag, resize or a marquee never moves the
    // card. A collapsed rail changes its fold anchor at the left edge so that
    // it opens inward without a horizontal jump.
    void snapRailMove(){
        const auto pos=frameOriginAt(queuedMove_);
        const int left=pos.x()-int(workArea_.left);
        const int right=int(workArea_.right)-pos.x()-framePixels().width();
        if(qMin(left,right)>qRound(aero_dock::snapDistance*ratio_)){
            if(railFromLeft_){
                railFromLeft_=false;
                queueMove(pos-foldShift(framePixels().width()));
            }
            return;
        }
        const bool toLeft=left<right;
        railFromLeft_=toLeft;
        const double w=(workArea_.right-workArea_.left)/ratio_;
        const auto x=qRound(aero_dock::edgeX(w,toLeft?-1:1,0.)*ratio_);
        queueMove({int(workArea_.left)+x,pos.y()});
    }
    void queueMove(QPoint p) {
        queuedMove_=boundedMoveOrigin(p);
        if(movePending_)return;
        movePending_=true;
        QTimer::singleShot(0,&sample_,[this]{applyQueuedMove();});
    }
    void applyQueuedMove(){
        if(!movePending_)return;
        movePending_=false;
        const QPoint next=queuedMove_;
        if(!window_||inQuit_||frames_.isActive()||next==screenOrigin_||!placementAllowed(next))return;
        const QPoint previous=screenOrigin_;
        try{
            screenOrigin_=next;
            render();notifyGeometry(Anchor);
        }catch(...){
            screenOrigin_=previous;
            geometryFrameFailed_=true;rememberFailure();
        }
    }

    // Reserve a full frame while animating, but only a small surface is
    // needed once a card has settled into its pocket or folded header.
    QSize surfaceTarget() const {
        if(phase_==0 && targetPhase_==0 && !frames_.isActive())return framePixels();
        return QSize(width_,height_).expandedTo(framePixels());
    }
    bool excessSurface(const QSize &need) const {
        const qint64 live=qint64(need.width())*need.height();
        const qint64 extra=qint64(bufferWidth_)*bufferHeight_-live;
        return bits_ && live>0 && need.width()<=bufferWidth_ && need.height()<=bufferHeight_
            && extra>=65536 && extra>=live/2; // save >=256 KiB and >=1/3 of capacity
    }
    void queueSurfaceTrim() {
        if(trimQueued_ || !excessSurface(surfaceTarget()))return;
        trimQueued_=true;
        QTimer::singleShot(1400,&sample_,[this]{
            trimQueued_=false;
            const auto need=surfaceTarget();
            if(!excessSurface(need)||failure_)return;
            if(pressed_||resizePending_||movePending_||frames_.isActive()||presentationDepth_||
               presentationDeferred_||appearancePreview_||ghostActive_){
                queueSurfaceTrim();return;
            }
            // Optional reclamation is transactional. A failed allocation keeps
            // the previous DC and all pixels; no desktop repaint is necessary.
            replaceSurface(need.width(),need.height(),true);
        });
    }
    void ensureSurface() {
        const auto need=surfaceTarget();
        if(bits_&&need.width()<=bufferWidth_&&need.height()<=bufferHeight_)return;
        if(!dc_)dc_=CreateCompatibleDC(nullptr);
        const int capWidth=std::max(need.width(),bufferWidth_);
        const int capHeight=std::max(need.height(),bufferHeight_);
        if(!replaceSurface(capWidth,capHeight,false))
            throw std::runtime_error("Allocate or select resized card compositing image");
    }
    bool replaceSurface(int capWidth,int capHeight,bool preserve) noexcept {
        if(capWidth<=0||capHeight<=0||capWidth>workArea_.right-workArea_.left||
           capHeight>workArea_.bottom-workArea_.top)return false;
        BITMAPINFO storage{};
        storage.bmiHeader.biSize=sizeof storage.bmiHeader;
        storage.bmiHeader.biWidth=capWidth;
        storage.bmiHeader.biHeight=-capHeight;
        storage.bmiHeader.biPlanes=1;storage.bmiHeader.biBitCount=32;
        storage.bmiHeader.biCompression=BI_RGB;
        void *data=nullptr;
        HBITMAP fresh=dc_?CreateDIBSection(dc_,&storage,DIB_RGB_COLORS,&data,nullptr,0):nullptr;
        if(!fresh||!data){if(fresh)DeleteObject(fresh);return false;}
        if(preserve){
            const size_t stride=size_t(capWidth)*4;
            for(int y=0;y<capHeight;++y)
                std::memcpy(static_cast<uchar*>(data)+size_t(y)*stride,
                            bits_+size_t(y)*bufferWidth_*4,stride);
        }
        const auto previous=SelectObject(dc_,fresh);
        if(!previous||previous==HGDI_ERROR){DeleteObject(fresh);return false;}
        if(!oldBitmap_)oldBitmap_=previous;
        if(dib_)DeleteObject(dib_);
        dib_=fresh;bits_=static_cast<uchar*>(data);
        bufferWidth_=capWidth;bufferHeight_=capHeight;
        return true;
    }
    RECT resizedBounds(POINT cursor) const {
        RECT r=resizeStart_;
        const int dx=cursor.x-pressScreen_.x,dy=cursor.y-pressScreen_.y;
        const auto least=minimumSizePixels();
        if(pressedResize_&Left)r.left=std::clamp<LONG>(r.left+dx,workArea_.left,r.right-least.width());
        if(pressedResize_&Right)r.right=std::clamp<LONG>(r.right+dx,r.left+least.width(),workArea_.right);
        if(pressedResize_&Top)r.top=std::clamp<LONG>(r.top+dy,workArea_.top,r.bottom-least.height());
        if(pressedResize_&Bottom)r.bottom=std::clamp<LONG>(r.bottom+dy,r.top+least.height(),workArea_.bottom);
        return r;
    }
    void queueResize(RECT rectangle) {
        queuedResize_=rectangle;
        if(resizePending_)return;
        resizePending_=true;
        QTimer::singleShot(0,&sample_,[this]{applyQueuedResize();});
    }
    void applyQueuedResize(){
        if(!resizePending_)return;
        resizePending_=false;
        if(!window_||inQuit_||frames_.isActive())return;
        const auto r=queuedResize_;
        const int w=r.right-r.left,h=r.bottom-r.top;
        if(w<=0||h<=0)return;
        const auto before=persistentState();const auto previousOrigin=screenOrigin_;
        const auto previousWidth=width_,previousHeight=height_,previousOffset=offset_;
        try{
            screenOrigin_=QPoint(r.left,r.top);
            width_=w;height_=h;
            expandedSizeDip_=QSizeF(w/ratio_,h/ratio_);
            offset_=std::clamp(offset_,0,maxOffset());
            render();const auto after=persistentState();
            notifyGeometry((before.anchorDip!=after.anchorDip?Anchor:0u)|(before.expandedSizeDip!=after.expandedSizeDip?Size:0u)|(!appearancePreview_&&before.scrollOffset!=after.scrollOffset?Scroll:0u));
        }catch(...){
            screenOrigin_=previousOrigin;expandedSizeDip_=before.expandedSizeDip;
            width_=previousWidth;height_=previousHeight;offset_=previousOffset;
            geometryFrameFailed_=true;rememberFailure();
        }
    }

    static bool messagePoint(HWND w,LPARAM lp,POINT& point) noexcept {
        point={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        return ClientToScreen(w,&point)!=FALSE;
    }
    void beginCapture(HWND w) {
        SetCapture(w);
        if(GetCapture()!=w){finishPress(false,lastPointerScreen_);return;}
        SetFocus(w);
    }
    void releaseOwnCapture() noexcept {
        if(window_&&GetCapture()==window_)ReleaseCapture();
    }
    void trackPress(POINT p) {
        if (!pressed_) return;
        const long dx=p.x-pressScreen_.x;
        const long dy=p.y-pressScreen_.y;
        if(pressedResize_){
            if(dx||dy)moved_=true;
            queueResize(resizedBounds(p));
            return;
        }
        const long threshold=qRound(6*ratio_);
        const bool wasMoved=moved_;
        if (dx>threshold||dx<-threshold||dy>threshold||dy<-threshold) moved_=true;
        if(pressPage_)return;
        if(marquee_){if(moved_)trackMarquee(p);return;}
        if(moved_&&pressMove_){
            if(!wasMoved&&!desktopBandPlace(window_,host_))
                throw std::runtime_error("Raise moved card within the desktop band");
            queueMove(pressOrigin_+QPoint(dx,dy));
        }
        if(moved_&&!pressedPath_.isEmpty()){
            if(!wasMoved){
                if(pressGroup_.size()>1)selectedKeys_=QSet<QString>(pressGroup_.cbegin(),pressGroup_.cend());
                else clearSelection();
                queueDragPreview();
            }
            if(!ghostActive_){
                const int side=qRound((dock_?aero_dock::side:options_.grid?glassGridGlyphSize:file_card::glyphSize)*ratio_);
                const QImage image=imageFor(pressedPath_).scaled(side,side,Qt::KeepAspectRatio,Qt::SmoothTransformation);
                ghostActive_=ghost_.begin(image,QPoint(image.width()/2,image.height()/2),p,int(pressGroup_.size()),ratio_);
            }
            ghost_.move(p);
            const int next=pressGroup_.isEmpty()&&over(p,window_)?reorderIndexAt(p):-1;
            if(reorderPreview_!=next){
                reorderPreview_=next;
                queueDragPreview();
            }
        }
    }

    void finishPress(bool commit,POINT p) {
        if (!pressed_) return;
        if(commit)trackPress(p);
        if(pressPage_){
            const int direction=pressPage_;
            const auto box=screenRect(aero_dock::pageButton(logicalRect(),direction));
            const bool turn=commit&&!moved_&&dock_&&isExpanded()&&PtInRect(&box,p);
            pressPage_=0;pressed_=moved_=false;sample_.stop();releaseOwnCapture();
            if(turn)scrollToOffset(nextPage(direction));
            queueHoverPaint();
            return;
        }
        if(tabs_.pressed!=card_tabs::None){
            const int index=tabs_.pressed;
            const auto box=screenRect(tabs_.layout(logicalRect()).box(index));
            const bool clicked=commit&&!moved_&&PtInRect(&box,p);
            tabs_.pressed=card_tabs::None;pressed_=moved_=pressMove_=false;
            if(!commit)movePending_=false;
            sample_.stop();releaseOwnCapture();queueHoverPaint();
            if(clicked)chooseTab(index);
            return;
        }
        const bool railMove=dock_&&moved_&&pressMove_;
        if(railMove&&commit)snapRailMove();
        const unsigned resizing=pressedResize_;
        if(reorderPreview_!=-1){
            reorderPreview_=-1;
            queueDragPreview();
        }
        // End before hit testing so the preview never becomes a drop target.
        ghost_.end();ghostActive_=false;
        const bool box=marquee_.has_value();
        if(box)finishMarquee(commit);
        const bool dragged=moved_;
        const bool pin=pressPin_;
        const bool fold=pressFold_||targetPhase_<.5;
        const QString path=pressedPath_;
        // Snapshot hit identity and self-row while the released visual is gone,
        // before releasing capture can trigger a nested window/z-order change.
        ReleasedHit released;if(commit&&dragged&&!path.isEmpty())released=bindReleasedHit(path,p);
        if(commit&&!dragged&&!path.isEmpty()){
            POINT client=p;
            const int hit=ScreenToClient(window_,&client)
                ?atPosition(QPointF(client.x/ratio_,client.y/ratio_)):-1;
            if(hit>=0&&rows_.at(hit)==path)selectClick(path);else clearSelection();
        }
        pressed_=false;
        moved_=false;
        pressFold_=false;
        pressPin_=false;
        pressMove_=false;pressedResize_=0;
        pressedPath_.clear();pressGroup_.clear();selectionModifiers_=0;
        sample_.stop();
        releaseOwnCapture();
        if(box)return;
        if(resizing){
            if(!commit)queueResize(resizeStart_);
            const auto wanted=commit?queuedResize_:resizeStart_;
            std::printf("CARD_RESIZE_%s KIND=%s EDGES=%u RECT=%ld,%ld,%ld,%ld\n",
                        commit?"COMMIT":"CANCEL",options_.grid?"GRID":"FILE",resizing,
                        wanted.left,wanted.top,wanted.right,wanted.bottom);
            return;
        }
        if(!commit){
            movePending_=false;
            if(railMove)queueMove(pressOrigin_);
            if(!path.isEmpty())queueHoverPaint();
            return;
        }
        if(pin){const auto button=pinBounds();if(!dragged&&PtInRect(&button,p))queuePinRequest();queueHoverPaint();return;}
        if (dragged&&!path.isEmpty()) {
            std::puts("ITEM_DRAG_RELEASE=OBSERVED");
            queueBoundRowDrop(path,true,p,std::move(released));
        } else if (!dragged&&fold&&window_&&over(p,window_)) {
            toggleCollapsed();
        }
        queueHoverPaint();
    }

    void open(Accept canAdd,Accept add) {
        presentationDeferred_=options_.deferShow;
        RECT work{};
        if(!measureViewport(list_,work,ratio_))throw std::runtime_error("No desktop work area");
        width_=qRound(expandedWidthDip()*ratio_);
        height_=qRound(expandedHeightDip()*ratio_);
        if(!options_.restoreStartup&&(work.right-work.left<width_+24||work.bottom-work.top<height_+24))
            throw std::runtime_error("Native desktop has no room for a temporary card");
        workArea_=work;
        if(options_.restoreStartup){
            // A validated saved layout is applied after rows are resolved.
            // Its temporary startup frame must not require default-size room
            // or an icon-free candidate before the saved geometry can load.
            width_=std::clamp(width_,1,int(work.right-work.left));
            height_=std::clamp(height_,1,int(work.bottom-work.top));
            expandedSizeDip_=QSizeF(width_/ratio_,height_/ratio_);
            screenOrigin_=QPoint(work.left,work.top);
        }else{
        const int guard=qRound(18*ratio_);
        const int left=work.left+(work.right-work.left)/2-width_/2;
        const int top=work.top+std::min(qRound(110*ratio_),std::max(guard,(int(work.bottom-work.top)-height_)/5));
        const int right=work.right-width_-guard;
        const int bottom=work.bottom-height_-guard;
        const std::array<QPoint,11> choices{{
            {left,top},{left+width_+guard,top},{left-width_-guard,top},
            {right,top},{right-width_-guard,top},
            {left,top+height_+guard},{left+width_+guard,top+height_+guard},
            {right,top+height_+guard},{right,bottom},{left,bottom},
            {work.left+guard+width_/2,bottom}
        }};
        // Read the native view directly for layout; a foreground window
        // is neither an icon nor grounds to synthesize input through it.
        CComPtr<IUIAutomation> automation;
        CComPtr<IUIAutomationElement> root;
        CComPtr<IUIAutomationCondition> condition;
        CComPtr<IUIAutomationElementArray> items;
        CComVariant listItem(static_cast<long>(UIA_ListItemControlTypeId));
        int count=0;
        if(FAILED(automation.CoCreateInstance(CLSID_CUIAutomation))||!automation||
           FAILED(automation->ElementFromHandle(list_,&root))||!root||
           FAILED(automation->CreatePropertyCondition(UIA_ControlTypePropertyId,listItem,&condition))||!condition||
           FAILED(root->FindAll(TreeScope_Children,condition,&items))||!items||
           FAILED(items->get_Length(&count))||count<0||count>20000)
            throw std::runtime_error("Cannot verify native icon bounds for temporary card");
        std::vector<RECT> bounds=options_.excluded;
        for(auto &r:bounds)InflateRect(&r,guard/2,guard/2);
        for(int i=0;i<count;++i){
            CComPtr<IUIAutomationElement> item;
            RECT rect{};
            if(FAILED(items->GetElement(i,&item))||!item||FAILED(item->get_CurrentBoundingRectangle(&rect)))
                throw std::runtime_error("Native icon bounds changed during layout");
            if(rect.right>rect.left&&rect.bottom>rect.top){bounds.push_back(rect);protectedBounds_.push_back(rect);}
        }
        bool chosen=false;
        for (const auto& candidate:choices) {
            if(candidate.x()<work.left||candidate.y()<work.top||
               candidate.x()+width_>work.right||candidate.y()+height_>work.bottom)continue;
            const RECT area{candidate.x(),candidate.y(),candidate.x()+width_,candidate.y()+height_};
            const bool openArea=std::none_of(bounds.begin(),bounds.end(),[&](RECT icon) {
                RECT clipped{};
                return IntersectRect(&clipped,&area,&icon)!=FALSE;
            });
            if(openArea) {screenOrigin_=candidate;chosen=true;break;}
        }
        if(!chosen) throw std::runtime_error("No unoccupied right/center desktop area for the card");
        }

        const HINSTANCE instance=GetModuleHandleW(nullptr);
        const wchar_t* name=L"CourseDesktopIconLayerInteractivePreviewCard";
        WNDCLASSEXW wc{};
        wc.cbSize=sizeof wc;
        wc.style=CS_DBLCLKS;
        wc.lpfnWndProc=&dispatch;
        wc.hInstance=instance;
        wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        wc.lpszClassName=name;
        if (!RegisterClassExW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
            throw std::runtime_error("Register temporary native card window class");
        const POINT screen{screenOrigin_.x(),screenOrigin_.y()};
        const auto caption=options_.title.toStdWString();
        window_=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW,name,caption.c_str(),
            WS_POPUP,screen.x,screen.y,width_,height_,nullptr,nullptr,instance,this);
        if(!window_||!desktopBandOwn(window_))
            throw std::runtime_error("Create unowned top-level glass card");
        if(!SetWindowPos(window_,nullptr,screen.x,screen.y,width_,height_,
                         SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSENDCHANGING))
            throw std::runtime_error("Position top-level desktop card");
        // All external selections, including a newly created single item,
        // share the refresh/commit path. Internal drags still have their
        // own release resolver. Keep compatibility with single-only hosts.
        auto route=[](Accept one, NativeDropTargetRegistration::Callback many){
            return [one=std::move(one),many=std::move(many)](const QStringList& paths){
                if(many&&!paths.isEmpty())return many(paths);
                return paths.size()==1 && one && one(paths.front());
            };
        };
        if(!drop_.attach(window_,route(std::move(canAdd),options_.canAddBatch),
                         route(std::move(add),options_.addBatch),true,[this](bool accepted){
            dropHighlight_=accepted;
            queueDragPreview();
        }))
            throw std::runtime_error("Register the temporary card native OLE drop target");

        ensureSurface();
        render();
        if(!presentationDeferred_){
            ShowWindow(window_,SW_SHOWNOACTIVATE);
            if(!IsWindowVisible(window_)||!desktopBandOwn(window_)||!desktopBandPlace(window_,host_))
                throw std::runtime_error("Top-level card could not enter the desktop band");
            ++presentations_;
        }
    }

    void render() {
        if(!window_) return;
        if(presentationDepth_||presentationDeferred_||tabHidden_){presentationPending_=true;return;}
        presentationPending_=false;
        if(!frames_.isActive()&&phase_!=targetPhase_&&retryableFrameFailure()){
            // A rejected animation frame stopped the timer between endpoints.
            // Retry the final shape. A rejected retry must not advance phase.
            const qreal previous=phase_;phase_=targetPhase_;
            try{renderNativeFrame();}catch(...){phase_=previous;throw;}
        }else renderNativeFrame();
    }
    void renderNativeFrame() {
        ensureSurface();
        queueSurfaceTrim();
        const auto size=framePixels();
        QImage frame(bits_,size.width(),size.height(),bufferWidth_*4,QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        {
            QPainter painter(&frame);
            painter.scale(ratio_,ratio_);
            QVector<QImage> icons;
            const bool pressing=pressed_&&!moved_&&!pressedPath_.isEmpty();
            QSet<int> selection;
            int pressedIndex=-1;
            const int capacity=pageSize();
            for(int i=0;i<capacity&&offset_+i<rows_.size();++i){
                const auto& key=rows_.at(offset_+i);
                const int index=usesTiles()?i:offset_+i;
                if(selectedKeys_.contains(key))selection.insert(index);
                if(pressing&&key==pressedPath_)pressedIndex=index;
            }
            if (usesTiles()){
                QStringList labels;
                const int iconSampleCount=std::max(4,capacity);
                for(int i=0;i<iconSampleCount&&offset_+i<rows_.size();++i){
                    icons.push_back(imageFor(rows_.at(offset_+i)));
                    if(phase_>.30)labels.push_back(displayLabel(rows_.at(offset_+i)));
                }
                const int hot=pressed_||hotIndex_<offset_?-1:hotIndex_-offset_;
                if(dock_)aero_dock::paint(painter,logicalRect(),phase_,hover_,icons,labels,appearance_,
                                  pinned_,pinPending_,hot,int(rows_.size()),hotAmount_,pressedIndex,
                                  pocketPinFade_,selection,int(selectedKeys_.size()),offset_,pressPage_,!options_.grid,displayTitle());
                else drawGlassCard(painter,logicalRect(),phase_,hover_,icons,labels,displayTitle(),appearance_,
                              pinned_,pinPending_,hot,int(rows_.size()),hotAmount_,pressedIndex,pressing,pocketPinFade_,
                              selection,int(selectedKeys_.size()),&tabs_);
            } else {
                file_card::drawRows(painter,logicalRect(),phase_,hover_||scrollEnd_.isActive(),displayTitle(),int(rows_.size()),
                                    [this](int i){return displayLabel(rows_.at(i));},
                                    [this](int i){return imageFor(rows_.at(i));},
                                    offset_,-1,appearance_,pinned_,pinPending_,pressed_?-1:hotIndex_,
                                    selection,pressedIndex,int(selectedKeys_.size()),&tabs_);
            }
            if(dropHighlight_ || (isExpanded() && reorderPreview_>=offset_ &&
               reorderPreview_<offset_+pageSize() && reorderPreview_<rows_.size())){
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing);
                const QRectF box=dropHighlight_ ? logicalRect().adjusted(4,4,-4,-4)
                                                : rowBox(reorderPreview_-offset_).adjusted(2,2,-2,-2);
                const qreal r=dropHighlight_?14.0:7.0;
                painter.setPen(QPen(QColor(239,252,255,204),3.0));
                painter.setBrush(QColor(76,172,246,38));
                painter.drawRoundedRect(box,r,r);
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(QColor(0,100,190,235),1.4));
                painter.drawRoundedRect(box,r,r);
                painter.restore();
            }
            if(isExpanded()&&!highlight_.isEmpty()){
                const auto index=rows_.indexOf(highlight_);
                if(index>=offset_&&index<offset_+pageSize()){
                    painter.save();painter.setPen(QPen(QColor(197,238,255,240),2));
                    painter.setBrush(QColor(110,204,255,46));
                    painter.drawRoundedRect(rowBox(int(index)-offset_).adjusted(1,1,-1,-1),6,6);painter.restore();
                }
            }
            paintMarquee(painter);
            if(!dock_&&isExpanded()&&hover_&&!pinned_&&!pinPending_){
                const auto b=logicalRect();
                painter.setPen(QPen(QColor(224,250,255,100),1.0,Qt::SolidLine,Qt::RoundCap));
                painter.drawLine(QPointF(b.right()-13,b.bottom()-6),QPointF(b.right()-6,b.bottom()-13));
                painter.drawLine(QPointF(b.right()-9,b.bottom()-5),QPointF(b.right()-5,b.bottom()-9));
            }
        }
        const auto origin=frameOrigin();
        const RECT desired{origin.x(),origin.y(),origin.x()+size.width(),origin.y()+size.height()};
        if(!desktopBandOwn(window_))throw std::runtime_error("Lost own top-level glass desktop card");
        // Publish position, dimensions and pixels in the same native call; a
        // rejected paint must not leave the HWND at the uncommitted size.
        POINT destination{origin.x(),origin.y()};
        POINT source{};
        SIZE dimensions{size.width(),size.height()};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if(!UpdateLayeredWindow(window_,nullptr,&destination,&dimensions,dc_,&source,0,&blend,ULW_ALPHA))
            throw NativeFrameError("Render native glass desktop card");
        if(phase_==targetPhase_&&retryableFrameFailure()){
            RECT actual{};
            if(!GetWindowRect(window_,&actual)||!EqualRect(&desired,&actual))
                throw NativeFrameError("Recovered frame geometry does not match");
            failure_=nullptr;geometryFrameFailed_=false;
        }
        // Only a successful native submission settles the title, including
        // when a deferred or unrelated repaint publishes the latest name.
        titlePaintPending_=false;
    }

    void closeFromMessage() {
        if(inQuit_||!window_)return;
        if(closeRequest_&&!closeRequest_())return;
        inQuit_=true;
        try {
            quit_();
            destroy();
        } catch (...) {
            inQuit_=false;
            throw;
        }
    }

    void destroy() noexcept {
        resetItemHover();scrollEnd_.stop();
        frames_.stop();
        sample_.stop();
        pressed_=false;marquee_.reset();
        releaseOwnCapture();
        movePending_=false;resizePending_=false;pressedResize_=0;
        ghost_.end();ghostActive_=false;
        drop_.detach(); canAdd_=nullptr; add_=nullptr;
        releaseResolver_=nullptr;groupReleaseResolver_=nullptr;pointerDrop_=nullptr;reorder_=nullptr;
        if(window_){
            const auto w=window_;
            if(IsWindow(w))DestroyWindow(w);
            window_=nullptr;
        }
        releaseSurface();
    }
    void releaseSurface() noexcept {
        if(dc_&&oldBitmap_&&oldBitmap_!=HGDI_ERROR)SelectObject(dc_,oldBitmap_);
        if(dib_)DeleteObject(dib_);
        if(dc_)DeleteDC(dc_);
        oldBitmap_=nullptr;
        dib_=nullptr;
        dc_=nullptr;
        bits_=nullptr;bufferWidth_=bufferHeight_=0;
    }
};
