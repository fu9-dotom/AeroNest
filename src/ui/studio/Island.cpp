#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "Island.hpp"
#include "rail/Visibility.hpp"
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QTextDocument>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QWindow>
#include <QCursor>
#include <QToolTip>
#include <QScopedValueRollback>
#include <algorithm>
#include <array>
#include <cmath>

namespace studio {
namespace {
const QColor white("#f6faff");
bool animate(bool enabled){
    BOOL motion=TRUE;
    return enabled&&(!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0)||motion);
}
void line(QPainter& p,QPointF a,QPointF b,QColor color,qreal width=1.){
    p.setPen(QPen(color,width,Qt::SolidLine,Qt::RoundCap));p.drawLine(a,b);
}
void plate(QPainter& p,QRectF r,qreal radius,QColor fill){
    p.setPen(Qt::NoPen);p.setBrush(fill);p.drawRoundedRect(r,radius,radius);
}
void text(QPainter& p,QRectF r,QString s,int px,QColor color,
          QFont::Weight weight=QFont::Normal,int align=Qt::AlignLeft,Qt::TextElideMode elision=Qt::ElideRight){
    if(r.width()<1||r.height()<1)return;
    // Pick a face that covers the text directly. Resolving "Segoe UI Variable
    // Text" through the fallback chain on the first frame is very expensive.
    const bool localized=std::any_of(s.cbegin(),s.cend(),[](QChar c){return c.unicode()>=0x2e80;});
    QFont font(localized?QStringLiteral("Microsoft YaHei UI"):QStringLiteral("Segoe UI"));
    font.setPixelSize(px);font.setWeight(weight);
    p.setPen(color);p.setFont(font);
    s=p.fontMetrics().elidedText(s.simplified(),elision,qFloor(r.width()));
    p.drawText(r,Qt::AlignVCenter|Qt::TextSingleLine|align,s);
}
void chevron(QPainter& p,QPointF center,bool up,QColor color){
    const int v=up?1:-1;
    line(p,center+QPointF(-4.5,2*v),center+QPointF(0,-2*v),color,1.8);
    line(p,center+QPointF(0,-2*v),center+QPointF(4.5,2*v),color,1.8);
}
quint64 asTicks(FILETIME t){return (quint64(t.dwHighDateTime)<<32)|quint64(t.dwLowDateTime);}
} // namespace
#include "IslandFace.inc"

static bool placeInBand(WId id,bool above){
    const auto window=reinterpret_cast<HWND>(id);
    DWORD pid=0;
    if(!window||GetWindowThreadProcessId(window,&pid)!=GetCurrentThreadId()||
       pid!=GetCurrentProcessId()||GetWindow(window,GW_OWNER)||
       (GetWindowLongPtrW(window,GWL_STYLE)&WS_CHILD))return false;
    // This is our unowned tool only. Never move a card, the desktop or a
    // foreground window. In particular, do not raise it on every recalc.
    const bool top=(GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
    if(IsIconic(window))ShowWindow(window,SW_SHOWNOACTIVATE);
    const bool hidden=!IsWindowVisible(window);
    if(top==above&&!hidden&&(!above||!rail::visibility::desktopOverPill(window)))return true;
    const UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER|
                     (hidden?SWP_SHOWWINDOW:0)|(top==above&&hidden?SWP_NOZORDER:0);
    return SetWindowPos(window,above?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,flags)!=FALSE;
}

bool Island::placeFloating(WId id){return placeInBand(id,true);}
bool Island::placeCurrent(WId id){
    if(!options_.alwaysOnTop&&QGuiApplication::platformName()==u"windows")
        return placeInBand(id,false);
    return hooks_.place&&hooks_.place(id);
}

Island::Island(Preferences prefs,IslandHooks hooks)
    :QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint),
     prefs_(std::move(prefs)),hooks_(std::move(hooks)){
    setObjectName("aeroIsland");setWindowTitle(QStringLiteral("AeroNest · Codex"));
    setAccessibleName(QStringLiteral("Codex 任务，方向键选择，回车切换摘要，Esc 收起"));
    setAttribute(Qt::WA_ShowWithoutActivating);setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_QuitOnClose,false);setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);
    if(hooks_.workspace){
        auto callbacks=std::move(*hooks_.workspace);
        callbacks.settings=hooks_.settings;callbacks.selected=hooks_.selected;
        callbacks.collapse=[this]{setExpanded(false);};
        callbacks.more=[this]{
            const auto scale=board::layout(size(),deck_->tileCount(),true,options_.scalePercent).scale;
            actions(mapToGlobal(QPoint(qMax(0,width()-qRound(84*scale)),height()-qRound(10*scale))));
        };
        deck_=std::make_unique<Dashboard>(this,std::move(callbacks));
    }
    clock_.start();input_.setHoverEnabled(prefs_.hover&&!workspace());animates_=animate(prefs_.motion);
    if(deck_)deck_->motion(animates_);
    morph_.setStartValue(0.);
    morph_.setEndValue(1.);
    connect(&morph_,&QVariantAnimation::valueChanged,this,[this](const QVariant& v){tick(v.toReal());});
    connect(&morph_,&QVariantAnimation::finished,this,[this]{finishMotion();});
    pulse_.setInterval(80);
    connect(&pulse_,&QTimer::timeout,this,[this]{update();});
    sample_.setInterval(2000);connect(&sample_,&QTimer::timeout,this,[this]{sample();});
    hover_.setSingleShot(true);hover_.setTimerType(Qt::PreciseTimer);
    connect(&hover_,&QTimer::timeout,this,[this]{
        if(!workspace()){settle();return;}
        if(!inside_||blockHover_||!prefs_.hover||open_||paused_||!isVisible()||
            down_.type!=Hit::None||deck_->editing()||QApplication::activePopupWidget()||
            QApplication::mouseButtons()!=Qt::NoButton)return;
        setExpanded(true);
        if(!transitioning_)updatePointer();
    });
    fold_.setSingleShot(true);fold_.setInterval(140);
    connect(&fold_,&QTimer::timeout,this,[this]{foldIfIdle();});
    notice_.setSingleShot(true);notice_.setInterval(2800);
    connect(&notice_,&QTimer::timeout,this,[this]{hint_.clear();update();});
    auto track=[this](QScreen* s){
        if(!s)return;
        connect(s,&QScreen::availableGeometryChanged,this,[this]{reflow();});
        connect(s,&QScreen::geometryChanged,this,[this]{reflow();});
        connect(s,&QScreen::logicalDotsPerInchChanged,this,[this]{reflow();});
    };
    for(auto* s:qApp->screens())track(s);
    connect(qApp,&QGuiApplication::screenAdded,this,[this,track](QScreen* s){track(s);reflow();});
    connect(qApp,&QGuiApplication::primaryScreenChanged,this,[this]{reflow();});
    connect(qApp,&QGuiApplication::screenRemoved,this,[this]{reflow();});
}
void Island::configure(Preferences prefs){
    prefs_=std::move(prefs);
    if(!prefs_.hover&&!open_)resetPill();
    input_.setHoverEnabled(prefs_.hover&&!workspace());animates_=animate(prefs_.motion);
    if(deck_)deck_->motion(animates_);
    if(!prefs_.island){dismiss();return;}
    settle();
}
void Island::setAppearance(const rail::Options& o){
    const bool changed=options_.tint!=o.tint||options_.transparency!=o.transparency;
    options_.tint=o.tint;options_.transparency=o.transparency;
    if(deck_)deck_->appearance(o);
    if(changed)frost_.refresh();
    update();
}
void Island::setDisplay(const rail::Options& o){
    if(!rail::Options::validScale(o.scalePercent))return;
    options_.alwaysOnTop=o.alwaysOnTop;
    options_.scalePercent=o.scalePercent;
    if(deck_)deck_->display(options_);
    reflow();
}
void Island::changeDisplay(const QString& key,QJsonValue value){
    if(!hooks_.display||paused_||!enabled())return;
    const auto request=options_.withDisplay(key,value);
    if(!request||request->json()==options_.json())return;
    const auto error=hooks_.display(key,value);
    if(!error.isEmpty()){
        QToolTip::showText(mapToGlobal(QPoint(width()/2,height())),error,this);
        return;
    }
    if(options_.scalePercent!=request->scalePercent||options_.alwaysOnTop!=request->alwaysOnTop)
        setDisplay(*request);
}
void Island::setOptions(rail::Options o){
    const bool changed=options_.classic!=o.classic;
    if(changed)clearPress();
    if(changed||options_.autoFocus!=o.autoFocus||options_.widgets!=o.widgets||
       options_.localProgress!=o.localProgress||options_.localClaude!=o.localClaude||
       options_.consent!=o.consent)resetPill();
    options_=o;
    input_.setHoverEnabled(prefs_.hover&&!workspace());
    if(deck_){
        deck_->apply(o);deck_->setView(view_);
        setWindowTitle(workspace()?QStringLiteral("AeroNest · 工作台"):QStringLiteral("AeroNest · Codex"));
        setAccessibleName(workspace()?QStringLiteral("工作台，左右键切换 Agent，回车展开，Esc 收起"):
                                     QStringLiteral("Codex 任务，方向键选择，回车切换摘要，Esc 收起"));
    }
    reflow();
    if(changed)frost_.refresh();
}
void Island::syncOrder(){
    QVector<rail::Key> keys;keys.reserve(view_.rows.size());
    for(const auto& row:std::as_const(view_.rows))keys.append(row.key);
    // With the pointer outside the window rows can reorder between a key
    // press and Return. Keep the selected conversation, never its old slot.
    std::optional<rail::Key> selected;
    if(focus_>=0&&focus_<order_.size())selected=order_.at(focus_);
    order_=input_.order(keys);
    first_=qBound(0,first_,qMax(0,int(order_.size())-5));
    focus_=selected&&view_.find(*selected)?int(order_.indexOf(*selected)):-1;
    if(focus_>=0)first_=qBound(qMax(0,focus_-4),first_,focus_);
}
void Island::setView(const rail::View& next){
    view_=next;
    if(deck_){deck_->setView(next);if(workspace())update();}
    if(down_.type!=Hit::None||(workspace()&&deck_->pressing())){update();return;}
    syncOrder();reflow();
}
void Island::setPaused(bool value){
    if(paused_==value)return;
    paused_=value;
    if(paused_)dismiss();else reflow();
}
void Island::dismiss(){
    morph_.stop();transitioning_=false;mix_=0.;zoomWheel_=0;
    inside_=blockHover_=false;resetPill();
    hover_.stop();notice_.stop();hint_.clear();clearPress();
    input_.dismiss();input_.hover(false,clock_.elapsed());
    open_=false;tray_=false;focus_=hot_=-1;first_=wheel_=0;hide();timers();
}
void Island::setExpanded(bool on){
    if(on&&!prefs_.island)return;
    if(workspace())blockHover_=!on&&inside_;
    resetPill();
    input_.dismiss();hover_.stop();tray_=false;first_=wheel_=0;hot_=focus_=-1;
    hint_.clear();notice_.stop();clearPress();
    if(on)input_.toggle();
    settle();
}
void Island::showFromTray(){
    if(!prefs_.island||paused_)return;
    hint_.clear();notice_.stop();
    resetPill();
    input_.dismiss();input_.toggle();tray_=true;clearPress();first_=0;focus_=hot_=-1;
    settle();
}
void Island::settle(){
    if(down_.type!=Hit::None||(workspace()&&deck_->pressing()))return;
    const bool next=input_.expanded(clock_.elapsed());
    QScopedValueRollback<bool> change(wantMotion_,next!=open_);
    open_=next;
    if(!open_){tray_=false;first_=wheel_=0;focus_=hot_=-1;}
    syncOrder();reflow();
}

void Island::updatePointer(){
    // Resizing does not guarantee a mouse move when the pointer is still.
    QTimer::singleShot(0,this,[this]{
        if(!isVisible()||!open_||!inside_||!workspace()||transitioning_||deck_->pressing())return;
        const auto pt=mapFromGlobal(QCursor::pos());
        if(rect().contains(pt))deck_->move(pt);
    });
}
glass::Shape Island::surface()const{
    if(!workspace())return {};
    if(!transitioning_)return board::layout(size(),deck_->tileCount(),open_,options_.scalePercent).surface;
    const auto sheet=board::layout(sheetRect_.size(),deck_->tileCount(),true,options_.scalePercent);
    return board::outline(size(),pillRect_.size(),sheet,mix_);
}
void Island::layoutWindow(const QRect& target){
    const bool animateNow=workspace()&&animates_&&!immediate_&&isVisible()&&!isMinimized();
    // A progress sample or monitor tick for the same target must not restart
    // the animation, or briefly jump to its endpoint.
    if(animateNow&&transitioning_&&target==toRect_&&!wantMotion_)return;
    morph_.stop();
    transitioning_=false;
    if(animateNow&&wantMotion_&&geometry()!=target){
        fromRect_=geometry();toRect_=target;
        fromMix_=mix_;
        morph_.setDuration(motion::duration((open_?1.:0.)-mix_));
        transitioning_=true;
        morph_.start();
    }else{
        mix_=open_?1.:0.;
        if(geometry()!=target)setGeometry(target);
    }
}
void Island::tick(qreal progress){
    if(!transitioning_)return;
    const auto t=motion::spring(progress,open_);
    mix_=fromMix_+((open_?1.:0.)-fromMix_)*t;
    const auto box=motion::between(fromRect_,toRect_,t);
    if(geometry()!=box)setGeometry(box);
    update();
}
void Island::finishMotion(){
    if(!transitioning_)return;
    morph_.stop();
    transitioning_=false;
    mix_=open_?1.:0.;
    if(geometry()!=toRect_)setGeometry(toRect_);
    frost_.refresh();
    update();
    if(open_)updatePointer();
}

void Island::reflow(){
    if(layoutBusy_||down_.type!=Hit::None||(workspace()&&deck_->pressing()))return;
    QScopedValueRollback<bool> guard(layoutBusy_,true);
    if(!enabled()||paused_||(!workspace()&&!view_.primary&&(!open_||!input_.manual()))){dismiss();return;}
    auto* screen=this->screen();
    if(!screen||!QGuiApplication::screens().contains(screen))screen=QGuiApplication::primaryScreen();
    if(!screen){hide();return;}
    const auto origin=screen->geometry().topLeft();
    const auto work=screen->availableGeometry();
    const qreal ratio=screen->devicePixelRatio();
    const auto wp=QRect(origin+(work.topLeft()-origin)*ratio,work.size()*ratio);
    const int n=qBound(1,int(order_.size()),5);
    const int heightDip=workspace()?board::height:40+n*38+36+(options_.showMeters?28:0);
    const int idealWidth=workspace()?deck_->width():440;
    const int minWidth=workspace()?252:288;
    rail::Placement pos;
    QRect target;
    if(workspace()){
        // Desktop cards should never push the pill or the sheet towards the other edge.
        const auto frame=[&](bool expanded){
            return board::centered(screen->geometry(),work,deck_->tileCount(),expanded,
                                   options_.avoidFps,options_.scalePercent);
        };
        pillRect_=frame(false);sheetRect_=frame(true);
        target=open_?sheetRect_:pillRect_;
    }else{
        const auto cards=hooks_.occupied?hooks_.occupied():std::vector<QRect>{};
        pos=rail::place(wp,cards,ratio,options_.avoidFps,heightDip,idealWidth,minWidth);
        target=rail::logical(open_?pos.panelPx:pos.pillPx,origin,ratio);
    }
    if(target.isEmpty()&&open_){
        if(tray_&&input_.manual()&&work.width()>=minWidth&&work.height()>=heightDip){
            const auto width=qMin(idealWidth,work.width());
            target=QRect(work.x()+(work.width()-width)/2,work.y()+(work.height()-heightDip)/2,width,heightDip);
        }else{
            if(input_.manual())notify(QStringLiteral("请从托盘查看任务"));
            input_.dismiss();open_=false;tray_=false;
            target=rail::logical(pos.pillPx,origin,ratio);
        }
    }
    if(target.isEmpty()){hide();timers();return;}
    // Only extend within a reserved, collision-free panel. Age comes from
    // the event, not paint time: repeated snapshots cannot renew a peek.
    if(!workspace()&&!open_&&!pos.panelPx.isEmpty()&&view_.primary){
        const auto* row=view_.find(*view_.primary);
        if(row){
            const auto s=row->state;
            const bool justStarted=s==rail::State::Running&&row->since&&
                view_.nowMs>=*row->since&&view_.nowMs-*row->since<4000;
            const bool freshResult=rail::terminal(s)&&(row->key.source!=rail::Source::Local||view_.nowMs-row->lastActivity<5000);
            if(rail::waiting(s)||s==rail::State::Hint||freshResult||justStarted)
                target.setHeight(60);
        }
    }
    const bool repaint=geometry()!=target||!isVisible();
    layoutWindow(target);
    if(!isVisible()||isMinimized()){
        // Only set Qt's creation hint on a hidden tool; toggling QWidget
        // flags while visible would hide and recreate the frosted pair.
        if(deck_&&!isVisible())setWindowFlag(Qt::WindowStaysOnTopHint,options_.alwaysOnTop);
        coveringShell_={};triedShellRepair_=false;
        if(!hooks_.place)return;
        if(isMinimized())showNormal();else show();
        if(!placeCurrent(winId())){hide();return;}
    }else if(deck_&&hooks_.place&&QGuiApplication::platformName()==u"windows"){
        // Show Desktop and shell rebuilds may change the HWND without a
        // matching Qt hide event. Do not raise a healthy island on a timer.
        const auto id=effectiveWinId();
        const auto hwnd=reinterpret_cast<HWND>(id);
        if(hwnd&&(!IsWindowVisible(hwnd)||IsIconic(hwnd)||
                  bool(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)!=options_.alwaysOnTop)){
            coveringShell_={};triedShellRepair_=false;
            if(placeCurrent(id)){frost_.refresh();update();}
        }else{
            // Let one normal frame settle. Retry once only for the same
            // shell cover; don't contend with other floating applications.
            const auto shell=options_.alwaysOnTop&&hwnd&&!open_&&!repaint
                ?reinterpret_cast<WId>(rail::visibility::desktopOverPill(hwnd)):WId{};
            if(!shell||shell!=coveringShell_){
                coveringShell_=shell;triedShellRepair_=false;
            }else if(!triedShellRepair_){
                triedShellRepair_=true;
                if(placeCurrent(id)){frost_.refresh();update();}
            }
        }
    }
    if(repaint)frost_.refresh();
    timers();if(repaint||!workspace())update();
}
void Island::sample(){
    FILETIME idle{},kernel{},user{};
    cpu_=-1;
    if(GetSystemTimes(&idle,&kernel,&user)){
        const quint64 total=asTicks(kernel)+asTicks(user),rest=asTicks(idle);
        if(total_&&total>total_&&rest>=idle_&&rest-idle_<=total-total_)
            cpu_=qBound(0,qRound(100.*(1.-double(rest-idle_)/double(total-total_))),100);
        total_=total;idle_=rest;
    }
    MEMORYSTATUSEX status{};status.dwLength=sizeof(status);
    ram_=GlobalMemoryStatusEx(&status)?int(status.dwMemoryLoad):-1;
    update();
}
void Island::timers(){
    if(deck_)deck_->visibility(isVisible(),open_,paused_);
    if(!workspace()&&isVisible()&&open_&&options_.showMeters&&!paused_){
        if(!sample_.isActive()){total_=idle_=0;sample();sample_.start();}
    }else{sample_.stop();total_=idle_=0;cpu_=ram_=-1;}
    const auto* primary=view_.primary?view_.find(*view_.primary):nullptr;
    const bool moving=workspace()?deck_->animationNeeded():
                 open_?view_.running>0:(primary&&primary->state==rail::State::Running);
    if(isVisible()&&animates_&&moving&&!paused_){if(!pulse_.isActive())pulse_.start();}
    else pulse_.stop();
}
void Island::paintEvent(QPaintEvent*){
    QPainter p(this);
    const qreal phase=pulse_.isActive()?(.5-.5*std::cos((clock_.elapsed()%2000)*.00314159265359)):0.;
    if(workspace()){
        if(transitioning_){
            deck_->paintTransition(p,size(),pillRect_.size(),sheetRect_.size(),mix_,phase,frost_.solid());
            return;
        }
        deck_->paint(p,size(),phase,frost_.solid());
        if(!hint_.isEmpty()&&!open_){
            plate(p,QRectF(rect()).adjusted(2,2,-2,-2),17,QColor("#132441"));
            text(p,QRectF(rect()).adjusted(14,0,-14,0),hint_,12,white,QFont::Medium,Qt::AlignHCenter);
        }
        return;
    }
    const int highlight=focus_>=0?focus_-first_:hot_;
    Face::draw(p,size(),view_,order_,open_,options_.showMeters,first_,highlight,phase,cpu_,ram_,hint_,options_.tint,options_.transparency);
}

Island::Target Island::hitAt(QPointF where) const{
    if(!rect().contains(where.toPoint()))return {};
    if(workspace())return {Hit::Toggle,-1,{}};
    if(!open_){
        if(!hint_.isEmpty()||where.x()>=width()-34)return {Hit::Toggle,-1,{}};
        if(view_.primary)return {Hit::Row,0,view_.primary};
        return {};
    }
    if(where.y()<40){
        if(where.x()>=width()-83)return {Hit::Toggle,-1,{}};
        if(where.x()<96)return {Hit::Settings,-1,{}};
        return {};
    }
    int index=int((where.y()-40)/38);
    if(index>=5||index+first_>=order_.size())return {};
    const auto& key=order_[first_+index];
    if(!view_.find(key))return {};
    return {Hit::Row,index,key};
}
void Island::notify(QString message){
    hint_=std::move(message);notice_.start();update();
}
void Island::clearPress(){down_={};input_.cancel();if(deck_)deck_->cancel();}
void Island::engage(const Target& t){
    down_=t;
    if(t.key)input_.press(*t.key);
}
void Island::execute(const Target& current){
    const auto old=down_;down_={};
    if(old.type!=current.type||old.key!=current.key||old.slot!=current.slot){input_.cancel();settle();return;}
    if(old.type==Hit::Toggle){setExpanded(!open_);return;}
    if(old.type==Hit::Settings){if(hooks_.settings)hooks_.settings();return;}
    if(old.type==Hit::Row&&old.key){
        const auto key=*old.key;
        if(!input_.release(key)||!view_.find(key)){settle();return;}
        if(!open_){setExpanded(true);return;}
        // Focus within the island only. Do not launch or activate another application.
        if(hooks_.selected)hooks_.selected(key);
        focus_=int(order_.indexOf(key));
        update();return;
    }
    settle();
}
void Island::resetPill(){
    fold_.stop();hover_.stop();
}
void Island::requestFold(){
    if(workspace()&&open_&&!inside_&&!paused_&&isVisible()&&
       options_.autoFocus&&!deck_->locked())fold_.start();
}
void Island::foldIfIdle(){
    if(!workspace()||!options_.autoFocus||!open_||inside_||paused_||!isVisible()||
       deck_->locked()||deck_->pressing()||down_.type!=Hit::None||QApplication::activePopupWidget())return;
    if(deck_->editing()){
        // No polling while a user is typing. Re-check once the child closes.
        for(auto* d:findChildren<QDialog*>())if(d->isVisible()){
            connect(d,&QDialog::finished,this,[this]{requestFold();},Qt::SingleShotConnection);
            break;
        }
        return;
    }
    setExpanded(false);
}
void Island::hoverChanged(bool inside){
    inside_=inside;
    if(workspace()){
        hover_.stop();
        if(inside){
            fold_.stop();
            // A short dwell filters incidental passes and leaves normal clicks intact.
            if(prefs_.hover&&!open_&&!blockHover_&&down_.type==Hit::None)hover_.start(65);
        }else{
            blockHover_=false;deck_->leave();requestFold();
        }
        return;
    }
    input_.hover(inside,clock_.elapsed());
    if(!inside){hot_=focus_=-1;if(down_.type==Hit::None)syncOrder();}
    else if(open_)syncOrder();
    hover_.stop();
    if(prefs_.hover&&!input_.manual()&&inside!=open_)hover_.start(inside?380:580);
    update();
}
void Island::enterEvent(QEnterEvent* e){QWidget::enterEvent(e);hoverChanged(true);}
void Island::leaveEvent(QEvent* e){QWidget::leaveEvent(e);hoverChanged(false);}
void Island::mouseMoveEvent(QMouseEvent* e){
    if(workspace()&&open_){
        const auto over=rect().contains(e->position().toPoint());
        if(over!=inside_)hoverChanged(over);
        if(!transitioning_)deck_->move(e->position());
        return;
    }
    const auto current=hitAt(e->position());
    hot_=current.slot;focus_=-1;
    QString tip;
    if(current.type==Hit::Settings)tip=QStringLiteral("打开设置");
    else if(current.key){
        if(const auto* row=view_.find(*current.key))
            tip=Qt::convertFromPlainText(Face::description(*row,view_.nowMs));
    }
    setToolTip(tip);
    setCursor(current.type!=Hit::None?Qt::PointingHandCursor:Qt::ArrowCursor);
    update();
}
void Island::mousePressEvent(QMouseEvent* e){
    if(workspace())hover_.stop();
    if(e->button()!=Qt::LeftButton){clearPress();return;}
    if(transitioning_){
        // Don't click through a moving tile. A click on the shrinking pill
        // means open again, from its current size.
        if(!open_)setExpanded(true);
        e->accept();return;
    }
    if(workspace()&&open_){
        inside_=true;fold_.stop();hover_.stop();deck_->press(e->position());e->accept();return;
    }
    engage(hitAt(e->position()));e->accept();
}
void Island::mouseReleaseEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton){clearPress();return;}
    if(workspace()&&open_){
        inside_=rect().contains(e->position().toPoint());
        deck_->release(e->position());
        if(open_&&deck_->locked()&&!input_.manual())setExpanded(true);
        else settle();
        if(open_&&!inside_)requestFold();
        e->accept();return;
    }
    execute(hitAt(e->position()));e->accept();
}
void Island::scrollBy(int amount){
    if(!open_||down_.type!=Hit::None)return;
    first_=qBound(0,first_+amount,qMax(0,int(order_.size())-5));focus_=hot_=-1;update();
}
void Island::wheelEvent(QWheelEvent* e){
    if(workspace()&&hooks_.display&&(e->modifiers()&Qt::ControlModifier)){
        if(!deck_->pressing()&&down_.type==Hit::None){
            const auto delta=e->pixelDelta().isNull()?e->angleDelta():3*e->pixelDelta();
            zoomWheel_+=delta.y();
            if(qAbs(zoomWheel_)>=120){
                const int next=qBound(rail::Options::minScale,options_.scalePercent+5*(zoomWheel_/120),rail::Options::maxScale);
                zoomWheel_%=120;
                changeDisplay("islandScale",next);
            }
        }
        e->accept();return;
    }
    zoomWheel_=0;
    if(transitioning_){e->accept();return;}
    if(!open_||down_.type!=Hit::None||(workspace()&&deck_->pressing())){e->ignore();return;}
    const QPoint delta=e->pixelDelta().isNull()?e->angleDelta():3*e->pixelDelta();
    const bool sideways=workspace()&&qAbs(delta.x())>qAbs(delta.y());
    wheel_+=sideways?delta.x():delta.y();
    if(qAbs(wheel_)>=120){
        if(workspace())deck_->scroll(e->position(),wheel_>0?-1:1);
        else scrollBy(-wheel_/120);
        wheel_%=120;
    }
    e->accept();
}
void Island::keyPressEvent(QKeyEvent* e){
    QScopedValueRollback<bool> direct(immediate_,true);
    if(workspace()&&hooks_.display&&e->key()==Qt::Key_0&&(e->modifiers()&Qt::ControlModifier)){
        changeDisplay("islandScale",100);return;
    }
    if(e->key()==Qt::Key_Escape){setExpanded(false);return;}
    if(e->key()==Qt::Key_Space){setExpanded(!open_);return;}
    if(workspace()){
        if(e->key()==Qt::Key_Left||e->key()==Qt::Key_Right){
            if(!open_)setExpanded(true);
            if(open_)deck_->cycleAgent(e->key()==Qt::Key_Left?-1:1);
            return;
        }
        if(e->key()==Qt::Key_Enter||e->key()==Qt::Key_Return){if(!e->isAutoRepeat())setExpanded(!open_);return;}
        if(e->key()==Qt::Key_Plus&&open_){deck_->edit();return;}
        QWidget::keyPressEvent(e);return;
    }
    if(e->key()==Qt::Key_Down||e->key()==Qt::Key_Up){
        if(!open_)setExpanded(true);
        if(!open_||order_.isEmpty())return;
        focus_=qBound(0,focus_+(e->key()==Qt::Key_Up?-1:1),int(order_.size())-1);
        first_=qBound(qMax(0,focus_-4),first_,focus_);update();return;
    }
    if(e->key()==Qt::Key_Enter||e->key()==Qt::Key_Return){
        if(e->isAutoRepeat())return;
        if(open_&&focus_<0){setExpanded(false);return;}
        const auto t=hitAt({60.,open_?59.+38*(focus_-first_):18.});
        if(t.type!=Hit::None){engage(t);execute(t);}return;
    }
    QWidget::keyPressEvent(e);
}
void Island::contextMenuEvent(QContextMenuEvent* e){
    actions(e->globalPos());e->accept();
}
void Island::actions(QPoint where){
    clearPress();hover_.stop();fold_.stop();
    auto* menu=new QMenu(this);menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName("islandMenu");
    if(workspace()){
        menu->setStyleSheet("QMenu{background:#142035;color:#eff5ff;border:1px solid #30425b;padding:6px;font:13px 'Microsoft YaHei UI';}"
            "QMenu::item{padding:8px 30px 8px 18px;border-radius:6px;}QMenu::item:selected{background:#2a4561;color:#93e6e1;}"
            "QMenu::separator{height:1px;background:#283950;margin:5px 9px;}");
        auto command=[this,menu](QString name,QString action){
            menu->addAction(name,this,[this,action]{
                if(!workspace()||!enabled()||paused_)return;
                if(!open_)setExpanded(true);
                if(open_)deck_->command(action);
            });
        };
        command(QStringLiteral("会话"),"sessions");
        command(QStringLiteral("配额与费用"),"costs");
        if(options_.widgets.contains('t'))command(QStringLiteral("翻译"),"translate");
        menu->addSeparator();
        menu->addAction(QStringLiteral("管理组件…"),this,[this]{deck_->edit();});
    }
    menu->addAction(QStringLiteral("设置中心…"),this,[this]{if(hooks_.settings)hooks_.settings();});
    if(workspace()){
        menu->addSeparator();
        if(hooks_.display){
            auto* top=menu->addAction(QStringLiteral("始终置顶"));
            top->setCheckable(true);top->setChecked(options_.alwaysOnTop);
            connect(top,&QAction::triggered,this,[this](bool checked){changeDisplay("alwaysOnTop",checked);});
            auto* zoom=menu->addMenu(QStringLiteral("大小 · %1%").arg(options_.scalePercent));
            zoom->setObjectName("islandScaleMenu");
            for(int value:{75,90,100,110,125,150}){
                auto* action=zoom->addAction(QString::number(value)+'%',this,[this,value]{changeDisplay("islandScale",value);});
                action->setCheckable(true);action->setChecked(value==options_.scalePercent);
            }
            zoom->addSeparator();
            zoom->addAction(QStringLiteral("恢复默认大小\tCtrl+0"),this,[this]{changeDisplay("islandScale",100);});
        }
        auto* pin=menu->addAction(QStringLiteral("固定展开"),this,[this]{
            if(!open_)setExpanded(true);
            if(open_&&workspace()){deck_->command("lock");requestFold();}
        });
        pin->setCheckable(true);pin->setChecked(deck_->locked());
        connect(menu,&QMenu::aboutToHide,this,[this]{
            QTimer::singleShot(0,this,[this]{
                if(!workspace()||paused_)return;
                if(!rect().contains(mapFromGlobal(QCursor::pos())))inside_=blockHover_=false;
                requestFold();
            });
        });
    }
    menu->addAction(open_?QStringLiteral("收起"):workspace()?QStringLiteral("展开工作台"):QStringLiteral("查看 Codex 任务"),this,[this]{
        setExpanded(!open_);
    });
    menu->popup(where);
}
bool Island::nativeEvent(const QByteArray& type,void* message,qintptr* result){
    const auto* event=static_cast<const MSG*>(message);
    if(event&&event->message==WM_SETTINGCHANGE){
        animates_=animate(prefs_.motion);
        if(deck_)deck_->motion(animates_);
        if(!animates_)finishMotion();
    }
    frost_.nativeMessage(message);
    return QWidget::nativeEvent(type,message,result);
}
bool Island::event(QEvent* e){
    if(e->type()==QEvent::WindowDeactivate&&isVisible()&&open_&&!QApplication::activePopupWidget()&&
       !(workspace()&&(deck_->locked()||deck_->editing()||deck_->pressing())))
        setExpanded(false);
    if(e->type()==QEvent::UngrabMouse&&(down_.type!=Hit::None||(workspace()&&deck_->pressing()))){
        clearPress();settle();if(workspace())requestFold();
    }
    return QWidget::event(e);
}
void Island::closeEvent(QCloseEvent* e){e->ignore();setExpanded(false);}
void Island::hideEvent(QHideEvent* e){
    morph_.stop();transitioning_=false;zoomWheel_=0;
    inside_=blockHover_=false;resetPill();
    pulse_.stop();sample_.stop();hover_.stop();clearPress();
    if(deck_)deck_->visibility(false,false,paused_);
    input_.hover(false,clock_.elapsed());QWidget::hideEvent(e);
}
} // namespace studio
