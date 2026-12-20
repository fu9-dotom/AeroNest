#include "MemoCardWindow.hpp"
#include "MemoGeometry.hpp"
#include "CardVisualStyle.h"
#include "MemoControls.hpp"
#include <QEnterEvent>
#include <QHelpEvent>
#include <QToolTip>
#include <limits>
#include <QApplication>
#include <QCheckBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QPointer>
#include <QContextMenuEvent>
#include <QCloseEvent>
#include <QSignalBlocker>
#include <QTextLayout>
#include <QTextOption>
#include <QtMath>
#include <algorithm>
namespace memo {
using namespace controls;
namespace {
constexpr int headerGap=8;
constexpr int headerRight=14;
constexpr int windowRight=4;
QScreen* nearestScreen(QPoint point) {
 if(auto s=QGuiApplication::screenAt(point))return s;
 QScreen* nearest=QGuiApplication::primaryScreen();qint64 best=std::numeric_limits<qint64>::max();
 for(auto s:QGuiApplication::screens()){const auto a=s->availableGeometry();const qint64 dx=point.x()-std::clamp(point.x(),a.left(),a.right());const qint64 dy=point.y()-std::clamp(point.y(),a.top(),a.bottom());const auto distance=dx*dx+dy*dy;if(distance<best){best=distance;nearest=s;}}
 return nearest;
}
class HeaderTitle final:public QLabel {
public:
 explicit HeaderTitle(QString text,QWidget*parent):QLabel(text,parent){
     setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);setMinimumWidth(0);
 }
protected:
 void paintEvent(QPaintEvent*)override{
     if(text().isEmpty()||width()<4)return;
     QPainter p(this);p.setFont(font());
     p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
     const QFontMetricsF metrics(font());
     const auto caption=metrics.elidedText(text(),Qt::ElideRight,width()-3);
     const qreal span=qMin(width()-2.,metrics.horizontalAdvance(caption)+2.);
     const qreal y=height()*.5;
     // Bound the tilt of long custom names to keep both ends on the sheet.
     p.translate(span/2,y);p.rotate(-qMin(2.6,185./qMax(1.,span)));p.translate(-span/2,-y);
     const auto fg=palette().color(QPalette::WindowText);
     p.setPen(fg);
     p.drawText(QRectF(1,0,width()-2,height()),Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,caption);
     paper::stroke(p,1,y+font().pixelSize()*.51,span,
                   fg.lightness()<128?QColor("#CF8B24"):QColor("#FFDC83"));
 }
};
} // namespace

MemoCardWindow::MemoCardWindow(Card c,DesktopHooks hooks,QWidget* parent):QWidget(nullptr,Qt::Window|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint),card_(std::move(c)),hooks_(std::move(hooks)),pose_(card_.pose),confirmed_(pose_),invalidParent_(parent!=nullptr){
 setObjectName("memoCard");setProperty("memoId",card_.id);setWindowTitle(card_.name);setAttribute(Qt::WA_TranslucentBackground);setMouseTracking(true);setMinimumSize(200,48);
 auto layout=new QVBoxLayout(this);
 layout->setSpacing(0);
 auto header=new QHBoxLayout;
 header->setContentsMargins(paper::textStart-18,0,headerRight,0);header->setSpacing(headerGap);
 title_=new HeaderTitle(card_.name,this);title_->setObjectName("memoHeaderTitle");
 title_->setFixedHeight(paper::header);title_->setTextFormat(Qt::PlainText);
 title_->setAttribute(Qt::WA_TransparentForMouseEvents);header->addWidget(title_,1);
 badge_=new Badge(this);header->addWidget(badge_);
 pin_=new HeaderButton(Glyph::Pin,this);pin_->setObjectName("memoPin");
 pin_->setCheckable(true);header->addWidget(pin_);
 fold_=new HeaderButton(Glyph::Up,this);fold_->setObjectName("memoFold");header->addWidget(fold_);
 layout->addLayout(header);
 body_=new QWidget(this);
 auto b=new QVBoxLayout(body_);b->setContentsMargins(0,10,0,0);b->setSpacing(8);
 scroll_=new QScrollArea(body_);scroll_->setObjectName("memoTasks");
 scroll_->setWidgetResizable(true);scroll_->setFrameShape(QFrame::NoFrame);
 scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
 scroll_->setVerticalScrollBar(new QuietBar(scroll_));
 scroll_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
 b->addWidget(scroll_,1);
 footer_=new QWidget(body_);
 auto actions=new QHBoxLayout(footer_);actions->setContentsMargins(0,0,16,0);actions->setSpacing(8);
 auto add=new FootAction(true,footer_);completed_=new FootAction(false,footer_);
 actions->addWidget(add);actions->addStretch();actions->addWidget(completed_);
 b->addWidget(footer_);layout->addWidget(body_,1);
 connect(completed_,&QPushButton::clicked,this,[this](bool expanded){
     completedChoice_=true;completedExpanded_=expanded;
     setRows(rowData_);
     if(expanded)QTimer::singleShot(0,this,[this]{
         if(!completedExpanded_||!pendingLocate_.isEmpty())return;
         for(const auto& row:rowData_)if(row.done&&rows_.contains(row.id)){
             scroll_->ensureWidgetVisible(rows_.value(row.id),0,5);break;
         }
     });
 });
 connect(add,&QPushButton::clicked,this,[this]{if(newTask_)newTask_();});connect(fold_,&QPushButton::clicked,this,[this]{setCollapsed(!pose_.collapsed);});connect(pin_,&QPushButton::toggled,this,[this](bool value){requestPinned(value);});syncHeader();

 scrollCommit_.setSingleShot(true);scrollCommit_.setInterval(250);connect(&scrollCommit_,&QTimer::timeout,this,[this]{if(!guard_&&!animating_&&!pressed_){confirmed_=pose_;confirmedRect_=geometry();if(geometry_)geometry_(pose_);}});
 connect(scroll_->verticalScrollBar(),&QScrollBar::valueChanged,this,[this](int n){if(!guard_&&!animating_&&!pose_.collapsed){pose_.scroll=n;scrollCommit_.start();}});
 animation_.setDuration(170);animation_.setEasingCurve(QEasingCurve::OutCubic);
 connect(&animation_,&QVariantAnimation::valueChanged,this,[this](QVariant v){setGeometry(geometry::constrain(v.toRect(),animationWork_,{1,1}));});
 connect(&animation_,&QVariantAnimation::finished,this,[this]{
  pose_.collapsed=targetCollapsed_;
  syncHeader();
  // OutCubic can round to the final QRect before finished(). In that case
  // there is no last resize to invalidate the tape, page edges and margins.
  update();
  QTimer::singleShot(0,this,[this]{guard_=true;scroll_->verticalScrollBar()->setValue(pose_.scroll);guard_=false;animating_=false;commitGeometry(GeometryChange::Fold);if(!pendingLocate_.isEmpty())performLocate();});});
 setRows({});updatePalette();
}
HWND MemoCardWindow::hwnd()const{return reinterpret_cast<HWND>(const_cast<MemoCardWindow*>(this)->winId());}
bool MemoCardWindow::prepare(QString* error){if(invalidParent_){if(error)*error=QStringLiteral("备忘录需要独立的桌面窗口。");return false;}auto h=hwnd();DWORD pid=0;GetWindowThreadProcessId(h,&pid);if(pid!=GetCurrentProcessId())return false;
 auto owner=GetWindow(h,GW_OWNER);if(owner){DWORD op=0;GetWindowThreadProcessId(owner,&op);if(op!=pid)return false;SetWindowLongPtrW(h,GWLP_HWNDPARENT,0);}
 auto ex=GetWindowLongPtrW(h,GWL_EXSTYLE);SetWindowLongPtrW(h,GWL_EXSTYLE,(ex|WS_EX_TOOLWINDOW)&~(WS_EX_APPWINDOW|WS_EX_NOACTIVATE));
 if(GetParent(h)||GetWindow(h,GW_OWNER)||(GetWindowLongPtrW(h,GWL_STYLE)&WS_CHILD)){if(error)*error=QStringLiteral("备忘录窗口归属验证失败。");return false;}
 prepared_=restorePose(pose_);return prepared_;
}
bool MemoCardWindow::present(QString* error){if(!prepared_&&!prepare(error))return false;show();auto h=hwnd();if(!hooks_.place||!hooks_.place(h)){hide();if(error)*error=QStringLiteral("备忘录窗口放置失败。");return false;}confirmed_=pose_;confirmedRect_=geometry();return true;}
bool MemoCardWindow::readyForGeometry()const{return prepared_&&!pressed_&&!animating_&&pendingLocate_.isEmpty()&&!scrollCommit_.isActive();}
bool MemoCardWindow::restorePose(Pose p){if(pressed_||animating_)return false;QScreen* screen=nullptr;for(auto s:QGuiApplication::screens())if(s->name()==p.screenName){screen=s;break;}if(!screen)screen=QGuiApplication::primaryScreen();if(!screen)return false;
 const QRect work=screen->availableGeometry();p.expandedSizeDip={std::clamp(p.expandedSizeDip.width(),double(std::min(260,work.width())),double(work.width())),std::clamp(p.expandedSizeDip.height(),double(std::min(160,work.height())),double(work.height()))};
 const auto frames=geometry::foldFrames(work.topLeft()+p.anchorDip.toPoint(),p.expandedSizeDip.toSize(),work);
 guard_=true;scrollCommit_.stop();pose_=p;pose_.screenName=screen->name();
 pose_.anchorDip=frames.strip.topLeft()-work.topLeft();
 targetCollapsed_=p.collapsed;syncHeader();
 setGeometry(p.collapsed?frames.strip:frames.panel);update();
 scroll_->verticalScrollBar()->setValue(p.scroll);guard_=false;
 confirmed_=pose_;confirmedRect_=geometry();return true;
}
bool MemoCardWindow::setCollapsed(bool value){
 if(!prepared_||pressed_||animating_)return false;
 if(value==pose_.collapsed)return true;
 auto screen=nearestScreen(frameGeometry().center());if(!screen)return false;
 scrollCommit_.stop();targetCollapsed_=value;animating_=true;
 animationWork_=screen->availableGeometry();
 const QPoint anchor=screen->name()==pose_.screenName
     ?animationWork_.topLeft()+pose_.anchorDip.toPoint():pos();
 const auto frames=geometry::foldFrames(anchor,pose_.expandedSizeDip.toSize(),animationWork_);
 {
  // Reusing a completed QVariantAnimation can emit its previous endpoint
  // as we replace the values. Do not show or commit that intermediate frame.
  const QSignalBlocker block(animation_);
  animation_.setStartValue(geometry());
  animation_.setEndValue(value?frames.strip:frames.panel);
 }
 animation_.start();return true;
}
// Never squeeze the paper ornament and footer into the 48-DIP strip.
// Painting and child geometry switch together, without saving an intermediate pose.
bool MemoCardWindow::compactView() const {
 if(!animating_)return pose_.collapsed;
 const int fullHeader=paper::top+10+paper::header+14;
 return height()<fullHeader+body_->minimumSizeHint().height();
}
void MemoCardWindow::syncHeader(){
 if(!pin_||!fold_)return;const QSignalBlocker guard(pin_);pin_->setChecked(card_.pinned);pin_->setEnabled(bool(pinHandler_)&&!pinPending_);
 const bool compact=compactView();
 body_->setVisible(!compact);
 if(layout())layout()->setContentsMargins(18,compact?8:paper::top+10,windowRight,compact?8:14);
 title_->setFixedHeight(compact?32:paper::header);
 title_->setFont(paper::writing(compact?20:22,true));
 badge_->setVisible(compact);
 syncSummary();
 const auto hint=card_.pinned?QStringLiteral("取消固定"):QStringLiteral("固定位置和大小");pin_->setAccessibleName(hint);pin_->setToolTip(hint);
 auto fold=static_cast<HeaderButton*>(fold_);fold->setGlyph(compact?Glyph::Down:Glyph::Up);fold_->setAccessibleName(compact?QStringLiteral("展开备忘录"):QStringLiteral("折叠备忘录"));fold_->setToolTip(fold_->accessibleName());pin_->update();
}
void MemoCardWindow::setPinned(bool value){
 if(value&&pressed_)cancelGesture();if(value!=card_.pinned)++pinStateRevision_;card_.pinned=value;if(value)setCursor(Qt::ArrowCursor);syncHeader();
}
void MemoCardWindow::requestPinned(bool value){
 syncHeader();if(pinPending_||!pinHandler_)return;if(pressed_)cancelGesture();pinPending_=true;const auto token=++pinRequest_;const auto revision=pinStateRevision_;syncHeader();QPointer<MemoCardWindow> self(this);
 pinHandler_(value,[self,token,revision,value](Outcome result){if(!self||!self->pinPending_||token!=self->pinRequest_)return;self->pinPending_=false;if(result.ok()&&(self->pinStateRevision_==revision||self->card_.pinned==value))self->setPinned(value);else self->syncHeader();});
}
void MemoCardWindow::resizeEvent(QResizeEvent* ev){
 QWidget::resizeEvent(ev);
 if(!badge_)return;
 const bool showingSummary=!badge_->isHidden();
 if(animating_&&compactView()!=showingSummary)syncHeader();
 else syncSummary();
}
void MemoCardWindow::syncSummary(){
 const auto ink=paper::ink(card_.style);
 const bool compact=compactView();
 const auto text=compact?summary_.collapsed():
      QStringLiteral("%1 / %2").arg(summary_.done).arg(summary_.open+summary_.done);
 const bool clock=compact&&!summary_.next.isEmpty();
 const auto fg=compact&&summary_.lateOnly()?paper::alert(ink):paper::quiet(ink);
 // Keep the three-character default title intact even in the 260-DIP strip.
 const int titleReserve=qMin(title_->fontMetrics().horizontalAdvance(card_.name)+4,64);
 const int fixed=paper::textStart+headerRight+windowRight+3*headerGap+pin_->width()+fold_->width();
 const int budget=std::max(0,width()-fixed-titleReserve);
 static_cast<Badge*>(badge_)->setCaption(text,clock,budget,fg);
 auto full=QStringLiteral("已完成 %1，共 %2 项；已逾期 %3，未读提醒 %4")
     .arg(summary_.done).arg(summary_.open+summary_.done).arg(summary_.overdue).arg(summary_.unread);
 if(!summary_.next.isEmpty())full+=QStringLiteral("，下一项截止 ")+summary_.next;
 badge_->setToolTip(full);badge_->setAccessibleName(full);
 setAccessibleDescription(full);
 title_->setAccessibleDescription(full);
 title_->setToolTip(plainTip(card_.name.isEmpty()?full:card_.name+QStringLiteral(" · ")+full));
}
void MemoCardWindow::setTitle(QString s){
 if(card_.name==s)return;
 card_.name=std::move(s);title_->setText(card_.name);setWindowTitle(card_.name);syncSummary();
}
void MemoCardWindow::setStyle(Style s){
 if(s.transparency==card_.style.transparency&&s.color==card_.style.color&&s.fontSize==card_.style.fontSize)return;
 card_.style=std::move(s);updatePalette();update();
}
void MemoCardWindow::updatePalette(){
 const auto& s=card_.style;
 const auto fg=paper::ink(s);
 setFont(taskFont(s));
 textColor(this,fg);
 if(styleSheet().isEmpty()){
     setStyleSheet(QStringLiteral(
         "QLabel,QCheckBox,QPushButton,QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;border:0;}"
         "QFrame#memoRow{border:0;background:transparent;border-radius:8px;}"
         "QFrame#memoRow:hover{background:rgba(112,125,151,23);}"));
 }
 title_->setFont(paper::writing(compactView()?20:22,true));textColor(title_,fg);
 badge_->setFont(paper::ui(13));syncSummary();
 textColor(fold_,paper::quiet(fg));textColor(pin_,paper::quiet(fg));
 // QSS-styled child buttons do not inherit all palette changes on Windows.
 textColor(footer_,fg);
 for(auto* action:footer_->findChildren<QPushButton*>())textColor(action,fg);
 textColor(scroll_->verticalScrollBar(),fg);
 updateRowAppearance();
 scroll_->viewport()->setAutoFillBackground(false);
}
void MemoCardWindow::updateRowAppearance(){
 const auto fg=paper::ink(card_.style);
 const auto secondary=paper::quiet(fg);
 for(const auto& r:rowData_){
     auto* row=rows_.value(r.id);if(!row)continue;
     textColor(row,fg);
     auto* title=row->findChild<QLabel*>(QStringLiteral("memoTaskTitle"));
     auto* detail=row->findChild<QLabel*>(QStringLiteral("memoTaskDetail"));
     if(title){
         const bool latin=std::all_of(r.title.cbegin(),r.title.cend(),[](QChar ch){return ch.unicode()<128;});
         const auto f=taskFont(card_.style,false,latin);
         static_cast<TaskTextLabel*>(title)->setDone(r.done);
         title->setFont(f);textColor(title,r.done?secondary:fg);
         title->updateGeometry();title->update();
     }
     if(detail){
         const bool urgent=!r.done&&(r.today||r.unread);
         const auto label=r.done?secondary:r.overdue?paper::alert(fg):
             urgent?(fg.lightness()<128?QColor("#8E4D16"):QColor("#FFE2AD")):secondary;
         detail->setFont(taskFont(card_.style,true));textColor(detail,label);
         detail->updateGeometry();detail->update();
     }
     if(title){
         auto* pair=static_cast<TaskPair*>(title->parentWidget());
         pair->updateGeometry();pair->refresh();
         if(row->layout())row->layout()->invalidate();
     }
     const int line=title?static_cast<TaskTextLabel*>(title)->lineHeight():24;
     if(auto* check=row->findChild<QCheckBox*>(QStringLiteral("memoDone"))){
         check->setFixedHeight(line);textColor(check,fg);
     }
     if(auto* edit=row->findChild<QPushButton*>(QStringLiteral("memoEditTask"))){
         edit->setFixedSize(20,line);textColor(edit,fg);
     }
 }
 if(auto* tail=scroll_->findChild<QWidget*>(QStringLiteral("memoRuleTail"))){
     tail->setFont(taskFont(card_.style));textColor(tail,fg);tail->update();
 }
 for(auto* empty:scroll_->findChildren<QLabel*>(QStringLiteral("memoEmptyTasks"))){
     empty->setFont(taskFont(card_.style));textColor(empty,secondary);
 }
}
void MemoCardWindow::setRows(QVector<RowView> rows){
 const auto same=[](const RowView& a,const RowView& b){
     return a.id==b.id&&a.title==b.title&&a.detail==b.detail&&a.done==b.done&&
            a.overdue==b.overdue&&a.unread==b.unread&&a.whenUtc==b.whenUtc&&
            a.today==b.today&&a.deadline==b.deadline;
 };
 bool enabled=true;
 for(auto* w:rows_){
     if(auto* check=w->findChild<QCheckBox*>("memoDone");check&&!check->isEnabled()){enabled=false;break;}
 }
 if(rowsBuilt_&&enabled&&drawnCompleted_==completedExpanded_&&rows.size()==rowData_.size()&&
    std::equal(rows.begin(),rows.end(),rowData_.begin(),same))return;
 const auto before=summary_;
 rowsBuilt_=true;rowData_=std::move(rows);summary_=summarize(rowData_);
 if(!completedChoice_)completedExpanded_=summary_.open&&summary_.done&&rowData_.size()<=4;
 if(!summary_.done)completedExpanded_=false;
 update();
 drawnCompleted_=completedExpanded_;
 syncSummary();
 completed_->setVisible(summary_.done!=0);
 completed_->setText(QStringLiteral("已完成 %1").arg(summary_.done));
 completed_->setChecked(completedExpanded_);
 completed_->setAccessibleName((completedExpanded_?QStringLiteral("隐藏"):QStringLiteral("显示"))+completed_->text()+QStringLiteral(" 项"));
 completed_->setToolTip(completed_->accessibleName());
 if(summary_.done>before.done&&summary_.open<before.open){
     BOOL animate=TRUE;
     if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0)&&animate)
         static_cast<FootAction*>(completed_)->acknowledge();
 }
 const int offset=pose_.scroll;
 guard_=true;
 rows_.clear();
 if(auto* old=scroll_->takeWidget())old->deleteLater();
 auto* container=new QWidget;
 auto* list=new QVBoxLayout(container);
 list->setContentsMargins(0,0,0,0);list->setSpacing(0);
 for(const auto& r:rowData_){
     if(r.done&&!completedExpanded_)continue;
     auto* row=new PaperRow(container);
     row->setObjectName("memoRow");row->setProperty("taskId",r.id);
     row->setAttribute(Qt::WA_Hover);
     if(r.id==highlightId_)row->setStyleSheet("QFrame#memoRow{border:2px solid #548DC4;border-radius:8px;background:rgba(120,180,235,55);}");
     auto* line=new QHBoxLayout(row);line->setContentsMargins(0,paper::rowPad,0,paper::rowPad);line->setSpacing(6);
     auto* check=new TaskCheck(row);check->setObjectName("memoDone");
     check->setAccessibleName((r.done?QStringLiteral("恢复："):QStringLiteral("完成："))+r.title);
     check->setProperty("taskId",r.id);check->setChecked(r.done);
     line->addWidget(check,0,Qt::AlignTop);
     auto* name=new TaskTextLabel(r.title,false,row);name->setObjectName("memoTaskTitle");
     name->setProperty("taskId",r.id);
     TaskTextLabel* detail=nullptr;
     if(!r.detail.isEmpty()){
         detail=new TaskTextLabel(r.detail,true,row);
         detail->setObjectName("memoTaskDetail");
     }
     line->addWidget(new TaskPair(name,detail,row),1,Qt::AlignTop);
     auto* edit=new Pencil(row);edit->setAccessibleName(QStringLiteral("编辑任务：")+r.title);
     edit->setProperty("taskId",r.id);line->addWidget(edit,0,Qt::AlignTop);
     connect(edit,&QPushButton::clicked,this,[this,id=r.id]{if(task_)task_(id);});
     connect(check,&QCheckBox::toggled,this,[this,id=r.id,old=r.done,check](bool v){
         const QSignalBlocker guard(check);check->setChecked(old);
         if(done_){check->setEnabled(false);done_(id,v);}
     });
     list->addWidget(row);rows_.insert(r.id,row);
 }
 if(rows_.isEmpty()){
     auto* empty=new QLabel(summary_.done?QStringLiteral("全部完成"):QStringLiteral("暂无任务"),container);
     empty->setObjectName("memoEmptyTasks");empty->setAlignment(Qt::AlignCenter);
     list->addWidget(empty,1);
 }else list->addWidget(new RuleTail(container),1);
 scroll_->setWidget(container);container->setAutoFillBackground(false);
 updateRowAppearance();scroll_->verticalScrollBar()->setValue(offset);guard_=false;
 // Ignore a queued scroll restore if another row set superseded this one.
 QTimer::singleShot(0,this,[this,held=QPointer<QWidget>(container),offset]{
     if(!held||scroll_->widget()!=held.data()||pressed_||animating_||!pendingLocate_.isEmpty())return;
     guard_=true;scroll_->verticalScrollBar()->setValue(offset);guard_=false;
 });
}
bool MemoCardWindow::locate(Id id){if(pressed_||animating_)return false;if(!rows_.contains(id)){auto it=std::find_if(rowData_.begin(),rowData_.end(),[&](const RowView&r){return r.id==id;});if(it==rowData_.end())return false;completedChoice_=true;completedExpanded_=true;setRows(rowData_);}pendingLocate_=std::move(id);if(pose_.collapsed){if(!setCollapsed(false)){pendingLocate_.clear();return false;}}else QTimer::singleShot(0,this,[this]{performLocate();});return true;}
void MemoCardWindow::performLocate(){auto id=pendingLocate_;pendingLocate_.clear();auto row=rows_.value(id);if(!row)return;if(rows_.contains(highlightId_))rows_[highlightId_]->setStyleSheet({});highlightId_=id;scroll_->ensureWidgetVisible(row,0,6);pose_.scroll=scroll_->verticalScrollBar()->value();row->setStyleSheet("QFrame#memoRow{border:2px solid #548DC4;border-radius:6px;background:rgba(120,180,235,55);}");auto token=++highlightToken_;QTimer::singleShot(1600,this,[this,id,token]{if(token==highlightToken_){highlightId_.clear();if(rows_.contains(id))rows_[id]->setStyleSheet({});}});scrollCommit_.start();}
Qt::Edges MemoCardWindow::edgeAt(QPoint p)const{
 if(pose_.collapsed||card_.pinned||pinPending_)return {};
 Qt::Edges e;
 if(p.x()<8)e|=Qt::LeftEdge;
 if(p.x()>=width()-8)e|=Qt::RightEdge;
 // On a layered window the exposed tape is a natural drag handle.
 if(p.y()<paper::top+7&&qAbs(p.x()-width()/2)>42)e|=Qt::TopEdge;
 if(p.y()>=height()-8)e|=Qt::BottomEdge;
 return e;
}
void MemoCardWindow::mousePressEvent(QMouseEvent* e){
 if(e->button()!=Qt::LeftButton||animating_)return;
 if(card_.pinned||pinPending_){QWidget::mousePressEvent(e);return;}
 edges_=edgeAt(e->position().toPoint());
 if(!edges_&&!pose_.collapsed&&e->position().y()>title_->geometry().bottom()+1){
     QWidget::mousePressEvent(e);return;
 }
 scrollCommit_.stop();pressed_=true;pressRect_=geometry();
 pressGlobal_=e->globalPosition().toPoint();grabMouse();e->accept();
}
void MemoCardWindow::mouseMoveEvent(QMouseEvent*e){
 if(!pressed_){auto edges=edgeAt(e->position().toPoint());setCursor((!edges)?Qt::ArrowCursor:(edges.testFlag(Qt::LeftEdge)||edges.testFlag(Qt::RightEdge))?Qt::SizeHorCursor:Qt::SizeVerCursor);return;}
 if(!(e->buttons()&Qt::LeftButton)){cancelGesture();return;}
 const auto point=e->globalPosition().toPoint();auto screen=nearestScreen(edges_?pressRect_.center():point);if(!screen)return;const auto work=screen->availableGeometry();const auto delta=point-pressGlobal_;
 const auto r=edges_?geometry::resize(pressRect_,edges_,delta,work):geometry::constrain(pressRect_.translated(delta),work,pose_.collapsed?QSize(200,48):QSize(260,160));
 setGeometry(r);e->accept();
}
void MemoCardWindow::mouseReleaseEvent(QMouseEvent*e){if(e->button()==Qt::LeftButton&&pressed_){pressed_=false;releaseMouse();commitGeometry(GeometryChange::Gesture);e->accept();}}
void MemoCardWindow::cancelGesture(){if(!pressed_)return;pressed_=false;releaseMouse();restorePose(confirmed_);}
void MemoCardWindow::commitGeometry(GeometryChange change){
 if(guard_||pressed_||animating_)return;
 auto screen=nearestScreen(frameGeometry().center());if(!screen)return;
 const auto work=screen->availableGeometry();
 setGeometry(geometry::constrain(geometry(),work,pose_.collapsed?QSize(200,48):QSize(260,160)));
 if(hooks_.place&&!hooks_.place(hwnd())){restorePose(confirmed_);return;}
 const bool changedScreen=screen->name()!=pose_.screenName;
 const QPoint local=pos()-work.topLeft();
 // Only an explicit move/resize establishes a new anchor. A click without
 // movement or a horizontal drag must not erase the saved bottom position.
 if(changedScreen||pose_.collapsed){
  pose_.anchorDip=local;
 }else if(change==GeometryChange::Gesture){
  if(x()!=pressRect_.x()||width()!=pressRect_.width())pose_.anchorDip.setX(local.x());
  if(y()!=pressRect_.y()||height()!=pressRect_.height())pose_.anchorDip.setY(local.y());
 }
 pose_.screenName=screen->name();
 if(!pose_.collapsed){
  pose_.expandedSizeDip=size();pose_.scroll=scroll_->verticalScrollBar()->value();
 }
 confirmed_=pose_;confirmedRect_=geometry();if(geometry_)geometry_(pose_);
}
bool MemoCardWindow::event(QEvent* e){
 if(e->type()==QEvent::UngrabMouse||e->type()==QEvent::WindowDeactivate)cancelGesture();
 if(e->type()==QEvent::ToolTip&&title_&&!pressed_&&!animating_){
     auto* help=static_cast<QHelpEvent*>(e);
     if(title_->geometry().contains(help->pos())){
         QToolTip::showText(help->globalPos(),title_->toolTip(),this,title_->geometry());
         return true;
     }
 }
 const bool handled=QWidget::event(e);
 if(e->type()==QEvent::DevicePixelRatioChange&&footer_)updatePalette();
 return handled;
}
void MemoCardWindow::contextMenuEvent(QContextMenuEvent*e){if(menu_){menu_(e->globalPos());e->accept();}}
void MemoCardWindow::closeEvent(QCloseEvent*e){if(close_){e->ignore();close_();}else QWidget::closeEvent(e);}
bool MemoCardWindow::nativeEvent(const QByteArray&type,void*message,qintptr*result){auto m=static_cast<MSG*>(message);if(m->message==WM_MOUSEACTIVATE){*result=MA_ACTIVATE;return true;}return QWidget::nativeEvent(type,message,result);}
void MemoCardWindow::paintEvent(QPaintEvent*){
 QPainter p(this);
 // Replace, rather than blend over, the previous frame's translucent pixels.
 // The paint system clips this clear to the invalidated region.
 p.setCompositionMode(QPainter::CompositionMode_Source);
 p.fillRect(rect(),Qt::transparent);
 p.setCompositionMode(QPainter::CompositionMode_SourceOver);
 paper::sheet(p,rect(),card_.style,compactView());
}
}
