#pragma once
#include "WeekPainter.hpp"
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QScreen>
#include <QToolTip>
#include <QWidget>
#include <windows.h>

namespace glass_widgets {
class WeekPanel final:public QWidget {
public:
    struct Hooks {
        std::function<bool(HWND)> place;
        std::function<bool(const Week&)> commit;
        std::function<void()> appearance,chooseCity,settings,quit,weatherChanged;
    };
    WeekPanel(Week initial,Hooks actions)
      :QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint),
       state_(std::move(initial)),hooks_(std::move(actions)){
        setObjectName("aeroWeekPanel");setWindowTitle(QStringLiteral("时钟与周历"));
        setAttribute(Qt::WA_ShowWithoutActivating);setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_QuitOnClose,false);setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);
        minute_.setSingleShot(true);minute_.setTimerType(Qt::PreciseTimer);
        connect(&minute_,&QTimer::timeout,this,[this]{tick();});
        weather_.onUpdate([this]{update();if(hooks_.weatherChanged)hooks_.weatherChanged();});
        auto track=[this](QScreen* screen){
            connect(screen,&QScreen::availableGeometryChanged,this,[this]{reflow();});
            connect(screen,&QScreen::geometryChanged,this,[this]{reflow();});
        };
        for(auto* screen:QGuiApplication::screens())track(screen);
        connect(qApp,&QGuiApplication::screenAdded,this,[this,track](QScreen* screen){track(screen);reflow();});
        connect(qApp,&QGuiApplication::screenRemoved,this,[this](QScreen*){reflow();});
        placeOnScreen();
    }
    HWND hwnd()const{return reinterpret_cast<HWND>(const_cast<WeekPanel*>(this)->winId());}
    bool present(){
        if(!state_.visible||!hooks_.place)return false;
        const auto h=hwnd();DWORD pid=0;
        if(!GetWindowThreadProcessId(h,&pid)||pid!=GetCurrentProcessId())return false;
        if(auto owner=GetWindow(h,GW_OWNER)){
            DWORD op=0;GetWindowThreadProcessId(owner,&op);if(op!=pid)return false;
            SetWindowLongPtrW(h,GWLP_HWNDPARENT,0);
        }
        if(GetParent(h)||GetWindow(h,GW_OWNER)||(GetWindowLongPtrW(h,GWL_STYLE)&WS_CHILD))return false;
        const auto ex=GetWindowLongPtrW(h,GWL_EXSTYLE);
        SetWindowLongPtrW(h,GWL_EXSTYLE,(ex|WS_EX_TOOLWINDOW)&~(WS_EX_APPWINDOW|WS_EX_NOACTIVATE));
        placeOnScreen();show();
        if(!hooks_.place(h)){hide();return false;}
        startUpdates();return true;
    }
    std::optional<Conditions> conditions()const{return weather_.conditions();}
    const Week& state()const{return state_;}
    bool setCollapsed(bool collapsed){
        if(pressed_)return false;
        if(state_.collapsed==collapsed)return true;
        auto next=state_;next.collapsed=collapsed;return commit(next);
    }
    void previewStyle(card_appearance::Settings value){preview_=value;update();}
    void finishPreview(){preview_.reset();update();}
    void restore(Week value){
        pressed_=false;state_=std::move(value);placeOnScreen();
        if(!state_.visible)hide();
        if(isVisible())startUpdates();
        else {minute_.stop();weather_.setCity({});}
        update();
    }
    static QPoint clamp(QPoint pos,QSize sz,QRect work){
        return {qBound(work.left(),pos.x(),qMax(work.left(),work.right()+1-sz.width())),
                qBound(work.top(),pos.y(),qMax(work.top(),work.bottom()+1-sz.height()))};
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);auto copy=state_;if(preview_)copy.style=*preview_;
        week_view::paint(p,copy,QDateTime::currentDateTime(),weather_.conditions(),hot_,cursor_);
    }
    void closeEvent(QCloseEvent* event)override{
        event->ignore();if(!pressed_)hidePanel();
    }
    void enterEvent(QEnterEvent* e)override{hot_=true;cursor_=e->position().toPoint();update();}
    void leaveEvent(QEvent*)override{hot_=false;cursor_={-1,-1};update();}
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()!=Qt::LeftButton||pressed_)return;
        pressed_=true;dragging_=false;
        origin_=frameGeometry().topLeft();press_=e->globalPosition().toPoint();button_=buttonAt(e->position().toPoint());
        e->accept();
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        const auto pos=e->position().toPoint();
        if(buttonAt(cursor_)!=buttonAt(pos))update();
        cursor_=pos;
        if(!pressed_)return;
        if(!(e->buttons()&Qt::LeftButton)){cancelDrag();return;}
        if(button_!=0||state_.pinned)return;
        const auto point=e->globalPosition().toPoint();const auto delta=point-press_;
        if(!dragging_&&delta.manhattanLength()<QApplication::startDragDistance())return;
        dragging_=true;
        auto* screen=QGuiApplication::screenAt(point);if(!screen)screen=targetScreen();
        if(screen)move(clamp(origin_+delta,size(),screen->availableGeometry()));
    }
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(!pressed_||e->button()!=Qt::LeftButton)return;
        pressed_=false;auto next=state_;
        if(dragging_){
            dragging_=false;auto* s=QGuiApplication::screenAt(frameGeometry().center());if(!s)s=targetScreen();
            if(!s){placeOnScreen();return;}
            next.anchor=clamp(frameGeometry().topLeft(),size(),s->availableGeometry())-s->availableGeometry().topLeft();
            next.screen=s->name();commit(next);
        }else if(button_&&buttonAt(e->position().toPoint())==button_){
            if(button_==1)next.pinned=!next.pinned;else next.collapsed=!next.collapsed;
            commit(next);
        }
    }
    void keyPressEvent(QKeyEvent* e)override{
        if(e->key()==Qt::Key_Escape&&pressed_){cancelDrag();e->accept();return;}
        QWidget::keyPressEvent(e);
    }
    bool event(QEvent* e)override{
        if((e->type()==QEvent::UngrabMouse||e->type()==QEvent::WindowDeactivate)&&pressed_)cancelDrag();
        if(e->type()==QEvent::ToolTip){
            const auto* t=static_cast<QHelpEvent*>(e);const int b=buttonAt(t->pos());
            QString hint;
            if(b==1)hint=state_.pinned?QStringLiteral("取消固定"):QStringLiteral("固定位置");
            else if(b==2)hint=state_.collapsed?QStringLiteral("展开"):QStringLiteral("收起");
            else if(!state_.collapsed&&week_view::weatherBox().contains(t->pos()))
                hint=state_.city.configured()?weather_.hint():QStringLiteral("右键选择城市以显示天气");
            if(!hint.isEmpty()){QToolTip::showText(t->globalPos(),hint,this);return true;}
        }
        return QWidget::event(e);
    }
    void contextMenuEvent(QContextMenuEvent* e)override{
        if(pressed_)return;
        auto* menu=new QMenu(this);menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction(state_.pinned?QStringLiteral("取消固定"):QStringLiteral("固定位置"),this,[this]{
            auto v=state_;v.pinned=!v.pinned;commit(v);
        });
        menu->addAction(state_.collapsed?QStringLiteral("展开"):QStringLiteral("收起"),this,[this]{setCollapsed(!state_.collapsed);});
        menu->addAction(QStringLiteral("卡片外观…"),this,[this]{if(hooks_.appearance)hooks_.appearance();});
        menu->addSeparator();
        menu->addAction(state_.city.configured()?QStringLiteral("更换天气城市…"):QStringLiteral("选择城市显示天气…"),this,
                        [this]{if(hooks_.chooseCity)hooks_.chooseCity();});
        if(state_.city.configured()){
            menu->addAction(QStringLiteral("关闭天气并清除城市"),this,[this]{auto v=state_;v.city={};commit(v);});
        }
        menu->addAction(QStringLiteral("隐藏时钟与周历"),this,[this]{hidePanel();});
        menu->addSeparator();
        menu->addAction(QStringLiteral("设置"),this,[this]{if(hooks_.settings)hooks_.settings();});
        menu->addAction(QStringLiteral("退出 AeroNest"),this,[this]{if(hooks_.quit)hooks_.quit();});
        menu->popup(e->globalPos());e->accept();
    }
private:
    Week state_;Hooks hooks_;std::optional<card_appearance::Settings> preview_;
    Weather weather_;QTimer minute_;
    bool hot_=false,pressed_=false,dragging_=false;
    int button_=0;QPoint origin_,press_,cursor_{-1,-1};
    int buttonAt(QPoint pt)const{
        return week_view::pin(state_.collapsed).contains(pt)?1:week_view::fold(state_.collapsed).contains(pt)?2:0;
    }
    void tick(){
        if(!isVisible())return;
        update();const auto t=QTime::currentTime();
        minute_.start(60050-t.second()*1000-t.msec());
    }
    void startUpdates(){
        tick();weather_.setCity(state_.collapsed?City{}:state_.city);
    }
    void hidePanel(){auto v=state_;v.visible=false;commit(v);}
    void cancelDrag(){pressed_=dragging_=false;placeOnScreen();}
    bool commit(const Week& next){
        if(!hooks_.commit||!hooks_.commit(next)){placeOnScreen();return false;}
        restore(next);return true;
    }
    QScreen* targetScreen()const{
        if(!state_.screen.isEmpty())for(auto* s:QGuiApplication::screens())if(s->name()==state_.screen)return s;
        return QGuiApplication::primaryScreen();
    }
    void reflow(){
        QTimer::singleShot(0,this,[this]{if(!pressed_)placeOnScreen();});
    }
    void placeOnScreen(){
        auto* s=targetScreen();if(!s)return;
        const auto work=s->availableGeometry();
        const auto sz=week_view::size(state_.collapsed);
        setGeometry(QRect(clamp(work.topLeft()+state_.anchor,sz,work),sz));
    }
};
} // namespace glass_widgets
