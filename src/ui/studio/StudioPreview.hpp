#pragma once
#include "StudioArt.hpp"
#include "Island.hpp"
#include <QAbstractButton>
#include <QDateTime>
#include <QMouseEvent>
#include <QPainterPath>
#include <QTimer>
#include <QScreen>
#include <QVariantAnimation>

namespace studio::ui {
// The previews contain examples, never the user's tasks or actual CPU readings.
class Preview final:public QAbstractButton {
    Art& art_;
    QString material_,order_=rail::Options::defaults();
    QString tint_=QStringLiteral("#101d33");
    int transparency_=32;
    int islandScale_=100;
    bool classic_=false;
    bool appearance_=false,meters_=false,motion_=true;
    int scale_=100,hot_=-1;
    qreal progress_=0;
    QVariantAnimation anim_;
    QImage softLandscape_;
    QSize landscapeSize_;

    const QImage& landscape(QRectF sky) {
        if (landscapeSize_!=size()) {
            landscapeSize_=size();
            QImage scene(qMax(1,width()/4),qMax(1,height()/4),QImage::Format_RGB32);
            scene.fill(QColor("#b6d7ed"));
            QPainter p(&scene);
            p.scale(qreal(scene.width())/qMax(1,width()),qreal(scene.height())/qMax(1,height()));
            art_.vista.render(&p,sky);
            p.end();
            softLandscape_=glass::softenArtwork(scene,4);
        }
        return softLandscape_;
    }


    void shadow(QPainter& p,QRectF r,int radius,int strength){
        for(int i=10;i>0;--i)
            box(p,r.translated(0,5).adjusted(-i,-i,i,i),radius+i,QColor(4,26,57,strength-i));
    }

    void card(QPainter& p){
        const QRectF pane((width()-268.)/2,(height()-132.)/2,268,132);
        shadow(p,pane,17,10);
        QLinearGradient glass(pane.topLeft(),pane.bottomRight());
        if(material_==u"mist"){
            glass.setColorAt(0,QColor(227,245,255,245));
            glass.setColorAt(1,QColor(201,233,252,222));
        }else if(material_==u"crystal"){
            glass.setColorAt(0,QColor(255,255,255,177));
            glass.setColorAt(.45,QColor(200,232,249,96));
            glass.setColorAt(1,QColor(181,224,252,109));
        }else{
            glass.setColorAt(0,QColor(207,237,255,203));
            glass.setColorAt(1,QColor(177,219,249,176));
        }
        const QColor ink("#152e43");
        box(p,pane,17,glass,QPen(QColor(255,255,255,189),1));
        p.save();
        p.translate(pane.topLeft());
        art_.icon(p,"layout",{17,14,15,15},ink);
        caption(p,{39,10,114,23},QStringLiteral("常用应用"),ink,13,QFont::Bold,Qt::AlignVCenter|Qt::AlignLeft);
        caption(p,{195,10,45,23},QStringLiteral("3 项"),QColor("#415b76"),12);
        art_.icon(p,"pin",{236,14,15,15},ink);
        const QString names[]={QStringLiteral("邮件"),QStringLiteral("笔记"),QStringLiteral("音乐")};
        for(int i=0;i<3;++i){
            const auto x=52.+82*i;
            const qreal s=34.*scale_/100.*(hot_==i&&motion_?1.065:1.);
            QLinearGradient tile(x-23,43,x+23,94);
            tile.setColorAt(0,QColor(255,255,255,100));
            tile.setColorAt(1,QColor(35,83,111,68));
            box(p,{x-25,45,50,50},13,tile);
            art_.icon(p,"app"+QString::number(i),{x-s/2,70-s/2,s,s});
            caption(p,{x-30,98,60,19},names[i],ink,12);
        }
        p.restore();
    }


    void animatePreview(bool open){
        anim_.stop();
        const qreal to=open?1.:0.;
        setAccessibleName(open?QStringLiteral("收起预览"):QStringLiteral("展开预览"));
        if(!motion_||!isVisible()){progress_=to;update();return;}
        anim_.setDuration(motion::duration(to-progress_));
        QEasingCurve easing;
        easing.setCustomType(open?motion::unfold:motion::fold);
        anim_.setEasingCurve(easing);
        anim_.setStartValue(progress_);anim_.setEndValue(to);anim_.start();
    }
public:
    explicit Preview(Art& art):art_(art){
        setFixedHeight(210);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setObjectName("preview");setCheckable(true);setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QStringLiteral("展开预览"));setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        connect(&anim_,&QVariantAnimation::valueChanged,this,[this](QVariant v){progress_=v.toReal();update();});
        connect(this,&QAbstractButton::toggled,this,[this](bool open){animatePreview(open);});
    }
    void page(bool style){
        if(appearance_==style)return;
        appearance_=style;hot_=-1;settle();
        setCursor(style?Qt::ArrowCursor:Qt::PointingHandCursor);
        setFocusPolicy(style?Qt::NoFocus:Qt::StrongFocus);
        setAccessibleName(style?QStringLiteral("材质预览"):isChecked()?QStringLiteral("收起预览"):QStringLiteral("展开预览"));
        update();
    }
    void tint(const QString& colour,int level){
        if(colour==tint_&&level==transparency_)return;
        tint_=colour;transparency_=level;
        if(!appearance_)update();
    }
    void islandScale(int percent){
        if(islandScale_==percent)return;
        islandScale_=percent;
        if(!appearance_)update();
    }
    void sync(const QJsonObject& state){
        const auto style=state["islandGlass"].toObject();
        tint(style["tint"].toString("#101d33"),style["transparency"].toInt(32));
        const auto material=state["material"].toString();
        const int scale=state["iconScale"].toInt(100);
        const bool meters=state["showMeters"].toBool(),motion=state["motion"].toBool();
        // A status/count change is unrelated to this static sample. Don't
        // repaint the SVG, fonts and glass unless the visible sample changes.
        bool redraw=appearance_?(material!=material_||scale!=scale_||(hot_>=0&&motion!=motion_)):
                                (meters!=meters_&&progress_>0.);
        const auto order=state["widgets"].toString(rail::Options::defaults());
        const bool classic=state["classic"].toBool();
        redraw=redraw||(!appearance_&&(classic_!=classic||order_!=order));
        classic_=classic;order_=order;
        material_=material;scale_=scale;meters_=meters;motion_=motion;
        if(!motion_){
            const qreal target=isChecked()?1.:0.;
            redraw=redraw||progress_!=target;
            settle();
        }
        if(redraw)update();
    }
    void settle(){
        anim_.stop();progress_=isChecked()?1.:0.;
    }
    void hideEvent(QHideEvent* e) override{settle();QAbstractButton::hideEvent(e);}
    void nextCheckState() override{if(!appearance_)QAbstractButton::nextCheckState();}
    void mouseMoveEvent(QMouseEvent* e) override{
        if(appearance_){
            const auto pos=e->position()-QPointF((width()-268.)/2,(height()-132.)/2);
            int index=-1;
            for(int i=0;i<3;++i)if(QRectF(27.+i*82,45,50,50).contains(pos))index=i;
            if(hot_!=index){hot_=index;update();}
        }
        QAbstractButton::mouseMoveEvent(e);
    }
    void leaveEvent(QEvent* e) override{hot_=-1;update();QAbstractButton::leaveEvent(e);}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const QRectF area=rect();
        QPainterPath clip;clip.addRoundedRect(area,18,18);
        p.setClipPath(clip);
        const auto zoom=qMax(width()/800.,height()/240.);
        const QRectF sky((width()-800*zoom)/2.,(height()-240*zoom)/2.,800*zoom,240*zoom);
        art_.vista.render(&p,sky);
        if(appearance_)card(p);
        else if(!classic_){
            board::preview(p,area.adjusted(10,8,-10,-36),order_,progress_,landscape(sky),area,tint_,transparency_,
                           islandScale_,screen()?screen()->availableGeometry().size():QSize());
            caption(p,{17.,height()-36.,80,23},QStringLiteral("示例数据"),QColor("#eaf8ff"),11,QFont::DemiBold,Qt::AlignVCenter|Qt::AlignLeft);
        }
        else Island::paintExample(p,area.adjusted(15,8,-15,-37),QDateTime{},progress_,meters_,tint_,transparency_);
        const QRectF tag(width()-92.,height()-38.,78,27);
        box(p,tag,13.5,QColor(12,55,98,205),QPen(QColor(255,255,255,130),1));
        caption(p,tag,appearance_?QStringLiteral("材质预览"):isChecked()?QStringLiteral("收起预览"):QStringLiteral("展开预览"),
                Qt::white,12,QFont::Medium);
        if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange))box(p,area.adjusted(1.5,1.5,-1.5,-1.5),17,Qt::transparent,QPen(QColor("#0569c0"),1.7));
    }
};
} // namespace studio::ui
