#pragma once
#include "MemoPaper.hpp"
#include "CardVisualStyle.h"
#include <QCheckBox>
#include <QEnterEvent>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOptionSlider>
#include <QStyle>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <QtMath>
#include <algorithm>

namespace memo::controls {
using Glyph=card_visual::Symbol;
inline QString plainTip(const QString& s) {
    return QStringLiteral("<qt>")+s.toHtmlEscaped()+QStringLiteral("</qt>");
}
inline QFont taskFont(const Style& style,bool secondary=false,bool latin=false) {
    if(secondary)return paper::ui(qBound(12,style.fontSize-6,16));
    if(latin)return paper::ui(std::max(12,style.fontSize-2),QFont::Medium);
    return paper::writing(style.fontSize);
}
inline void textColor(QWidget* w,const QColor& c) {
    auto pal=w->palette();
    if(pal.color(QPalette::WindowText)==c&&pal.color(QPalette::ButtonText)==c)return;
    pal.setColor(QPalette::WindowText,c);pal.setColor(QPalette::ButtonText,c);w->setPalette(pal);
}
class Badge final:public QLabel {
    bool clock_=false;
public:
    explicit Badge(QWidget* parent):QLabel(parent){
        setObjectName("memoCount");setTextFormat(Qt::PlainText);setFixedHeight(28);
    }
    void setCaption(QString caption,bool clock,int maxWidth,QColor fg){
        const QFontMetrics fm(font());
        const int textWidth=fm.horizontalAdvance(caption)+3;
        clock=clock&&textWidth+20<=maxWidth;
        const int w=qBound(0,textWidth+(clock?20:0),maxWidth);
        if(width()!=w)setFixedWidth(w);
        if(clock_!=clock){clock_=clock;update();}
        if(text()!=caption)setText(caption);
        textColor(this,fg);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setFont(font());const QColor fg=palette().color(QPalette::WindowText);
        const int pad=clock_?20:0;
        if(clock_)card_visual::symbol(p,Glyph::Clock,QRectF(0,(height()-15)*.5,15,15),fg);
        card_visual::ink(p,rect().adjusted(pad,0,0,0),Qt::AlignRight|Qt::AlignVCenter|Qt::TextSingleLine,
            fontMetrics().elidedText(text(),Qt::ElideMiddle,qMax(0,width()-pad)),fg,card_text::Style::Original);
    }
};

inline int writingLine(const QFont& font) {
    // Match QWidget's integral line metrics at fractional display scales.
    const int h=QFontMetrics(font).height();
    return qMax(22,h+qBound(2,26-h,4));
}
// A manually enlarged note keeps its exact bounds; extend only complete
// rules in the unused part of the sheet, without allocating dummy rows.
class RuleTail final:public QWidget {
public:
    explicit RuleTail(QWidget* parent):QWidget(parent) {
        setObjectName("memoRuleTail");
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
protected:
    void paintEvent(QPaintEvent*)override{
        const int pitch=writingLine(font())+2*paper::rowPad;
        if(height()<pitch)return;
        QPainter p(this);
        p.setPen(QPen(paper::faint(palette().color(QPalette::WindowText),24),.9));
        for(int y=pitch;y<=height();y+=pitch)
            p.drawLine(QPointF(4,y-.5),QPointF(width()-17,y-.5));
    }
};
class PaperRow final:public QFrame {
public:
    explicit PaperRow(QWidget* parent):QFrame(parent){}
protected:
    void paintEvent(QPaintEvent* e)override{
        QFrame::paintEvent(e);
        QPainter p(this);
        p.setPen(QPen(paper::faint(palette().color(QPalette::WindowText),40),.9));
        p.drawLine(QPointF(4,height()-.5),QPointF(width()-17,height()-.5));
    }
};
// The full accessible string remains in QLabel. The layout and the painter
// ask the same two-line breaker, including unspaced Latin and CJK titles.
class TaskTextLabel final:public QLabel {
    bool secondary_,done_=false;
    QString shown_;
    QStringList lines(int width)const{
        return card_visual::twoLines(shown_,font(),qMax(1,width-2),card_text::Style::Original);
    }
public:
    TaskTextLabel(const QString& s,bool secondary,QWidget* parent)
        :QLabel(parent),secondary_(secondary),shown_(s) {
        if(secondary_){
            // Only format our generated deadline: never touch the task, note
            // or stored UTC timestamp. Keep the unread indicator and year.
            shown_.replace(QStringLiteral("已逾期 · "),QStringLiteral("逾期  "));
            shown_.replace(u'-',u'/');
        }
        setTextFormat(Qt::PlainText);setText(s);setWordWrap(true);
        setMinimumWidth(0);setToolTip(plainTip(s));setAccessibleName(s);
        QSizePolicy policy(QSizePolicy::Expanding,QSizePolicy::Preferred);
        policy.setHeightForWidth(true);setSizePolicy(policy);
    }
    void setDone(bool value){done_=value;update();}
    int naturalWidth()const{return qCeil(QFontMetricsF(font()).horizontalAdvance(shown_))+3;}
    int lineHeight()const{
        return secondary_?qMax(19,qCeil(QFontMetricsF(font()).height())+2):writingLine(font());
    }
    int heightForWidth(int w)const override{return lineHeight()*qMax(1,int(lines(w).size()));}
    QSize minimumSizeHint()const override{return {0,lineHeight()};}
    QSize sizeHint()const override{
        const int w=qBound(80,naturalWidth(),280);
        return {w,heightForWidth(w)};
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setFont(font());p.setRenderHint(QPainter::TextAntialiasing);
        p.setClipRect(rect());
        const auto fg=palette().color(QPalette::WindowText);
        const int pitch=lineHeight();
        const auto display=lines(width());
        for(int i=0;i<display.size();++i){
            const auto& part=display.at(i);
            const QRectF line(0,i*pitch,width(),pitch);
            p.setPen(fg);
            p.drawText(line,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,part);
            if(done_&&!secondary_){
                const qreal span=qMin(qreal(width()-1),QFontMetricsF(font()).horizontalAdvance(part));
                paper::stroke(p,0,line.center().y()+1.,span,
                              fg.lightness()<128?QColor("#425F83"):QColor("#B4D8FF"));
            }
        }
    }
};
// Text and the deadline share one line only when BOTH strings fit.
// Never shrink a long task to make room for a date; stack it below instead.
class TaskPair final:public QWidget {
    TaskTextLabel* name_;
    TaskTextLabel* due_;
    bool inlineAt(int width)const{
        return due_&&name_->naturalWidth()+8+due_->naturalWidth()<=width;
    }
public:
    TaskPair(TaskTextLabel* name,TaskTextLabel* due,QWidget* parent)
        :QWidget(parent),name_(name),due_(due){
        name_->setParent(this);if(due_)due_->setParent(this);
        auto policy=QSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
        policy.setHeightForWidth(true);setSizePolicy(policy);
    }
    int heightForWidth(int w)const override{
        if(inlineAt(w))return qMax(name_->lineHeight(),due_->lineHeight());
        return name_->heightForWidth(w)+(due_?4+due_->heightForWidth(w):0);
    }
    QSize sizeHint()const override{return {200,heightForWidth(qMax(1,width()))};}
    QSize minimumSizeHint()const override{return {0,name_->lineHeight()};}
    void refresh(){
        const int w=width();if(w<=0)return;
        if(inlineAt(w)){
            const int dh=due_->lineHeight(),dw=due_->naturalWidth(),h=heightForWidth(w);
            name_->setGeometry(0,(h-name_->lineHeight())/2,w-dw-8,name_->lineHeight());
            due_->setGeometry(w-dw,(h-dh)/2,dw,dh);
        }else{
            const int h=name_->heightForWidth(w);
            name_->setGeometry(0,0,w,h);
            if(due_)due_->setGeometry(0,h+4,qMin(w,due_->naturalWidth()),due_->heightForWidth(w));
        }
    }
protected:
    void resizeEvent(QResizeEvent* e)override{QWidget::resizeEvent(e);refresh();}
};
class TaskCheck final:public QCheckBox {
public:
    explicit TaskCheck(QWidget* parent):QCheckBox(parent){
        setFixedSize(28,26);setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
    }
protected:
    bool hitButton(const QPoint& p)const override{return rect().contains(p);}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setOpacity(isEnabled()?1.:.55);
        const auto fg=palette().color(QPalette::WindowText);
        const auto accent=paper::blue(fg);
        const auto border=underMouse()?accent:paper::quiet(fg);
        p.translate(10.8,height()*.5);p.rotate(-3.5);
        if(isDown())p.scale(.91,.91);
        if(height()<25)p.scale(.92,.92);
        p.setPen(QPen(border,1.5));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(-7.6,-7.6,15.2,15.2),3.2,3.2);
        if(isChecked()){
            QPainterPath check;check.moveTo(-6.1,-4.);
            check.quadTo(-1.9,-2.,1.1,2.3);
            check.cubicTo(4.1,-3.1,9.1,-9.3,14.1,-11.4);
            p.setPen(QPen(accent,2.35,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPath(check);
        }
        if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange)){
            p.setPen(QPen(accent,1.,Qt::DashLine));p.drawRoundedRect(QRectF(-9,-9,19,19),4,4);
        }
    }
};
class HeaderButton final:public QPushButton {
    Glyph glyph_;
public:
    explicit HeaderButton(Glyph glyph,QWidget* parent):QPushButton(parent),glyph_(glyph){
        setFixedSize(32,32);setCursor(Qt::PointingHandCursor);setGlyph(glyph);
    }
    void setGlyph(Glyph g){
        glyph_=g;setProperty("memoHeaderGlyph",g==Glyph::Pin?"pin":g==Glyph::Up?"chevron-up":"chevron-down");
        update();
    }
protected:
    void paintEvent(QPaintEvent*)override {
        QPainter p(this);
        card_visual::action(p,glyph_,QRectF(rect()),palette().color(QPalette::ButtonText),
                            isChecked(),!isEnabled(),underMouse()||
                            (hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange)));
    }
    void enterEvent(QEnterEvent*e)override{QPushButton::enterEvent(e);update();}
    void leaveEvent(QEvent*e)override{QPushButton::leaveEvent(e);update();}
};
class Pencil final:public QPushButton {
public:
    explicit Pencil(QWidget* parent):QPushButton(parent){
        setObjectName("memoEditTask");setToolTip(QStringLiteral("编辑任务"));
        setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
        parent->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* sender,QEvent* e)override{
        if(sender==parent()&&(e->type()==QEvent::Enter||e->type()==QEvent::Leave))update();
        return QPushButton::eventFilter(sender,e);
    }
    void paintEvent(QPaintEvent*) override {
        // A fixed hit area avoids shifting text when the pencil appears.
        if(!parentWidget()->underMouse()&&!hasFocus()&&!underMouse()&&!isDown())return;
        QPainter p(this);card_visual::action(p,Glyph::Pen,QRectF(rect()),
            paper::quiet(palette().color(QPalette::ButtonText)),false,false,hasFocus()||underMouse());
    }
};
class FootAction final:public QPushButton {
    bool add_;
    QVariantAnimation feedback_;
public:
    FootAction(bool add,QWidget* parent):QPushButton(parent),add_(add){
        setObjectName(add?"memoAddTask":"memoCompletedToggle");setCursor(Qt::PointingHandCursor);
        setCheckable(!add);setFixedHeight(32);setMinimumWidth(0);
        if(!add_){
            feedback_.setDuration(320);feedback_.setStartValue(0.);
            feedback_.setKeyValueAt(.2,1.);feedback_.setEndValue(0.);
            connect(&feedback_,&QVariantAnimation::valueChanged,this,[this]{update();});
        }
        setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        if(add){
            setText(QStringLiteral("写一条"));setAccessibleName(QStringLiteral("新建任务"));
            setToolTip(accessibleName());
        }
        setFont(paper::ui(14,QFont::Medium));
    }
    QSize sizeHint()const override{return {add_?94:32,32};}
    void acknowledge(){
        if(add_||!isVisible())return;
        feedback_.stop();feedback_.start();
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setFont(font());p.setRenderHint(QPainter::Antialiasing);
        const auto ink=palette().color(QPalette::ButtonText);
        const auto fg=add_?paper::blue(ink):paper::quiet(ink);
        if(underMouse()||isDown()||(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange))){
            p.setPen(Qt::NoPen);p.setBrush(card_visual::selectionTint(ink));p.drawRoundedRect(rect(),7,7);
        }
        // A check appears only after the persisted state includes the completed
        // task. Feedback never delays input or starts another reminder timer.
        if(!add_&&feedback_.state()==QAbstractAnimation::Running){
            const auto opacity=feedback_.currentValue().toReal();
            auto tint=card_visual::selectionTint(ink);tint.setAlphaF(tint.alphaF()*opacity);
            p.setPen(Qt::NoPen);p.setBrush(tint);p.drawRoundedRect(rect(),7,7);
            p.save();p.setOpacity(opacity);p.setPen(QPen(card_visual::accentInk(ink),1.9,
                         Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            const QPointF at(width()-14,height()/2.);
            p.drawLine(at+QPointF(-5,0),at+QPointF(-1,4));
            p.drawLine(at+QPointF(-1,4),at+QPointF(6,-4));p.restore();
            p.setOpacity(1.-opacity);
        }
        if(add_){
            card_visual::symbol(p,Glyph::Pen,QRectF(5,7,18,18),fg);
            p.setPen(fg);
            p.drawText(rect().adjusted(30,0,-2,0),Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,text());
        }else{
            paper::eye(p,QPointF(width()-14,height()*.5),fg,isChecked());
        }
    }
};
// The hit area never changes, so revealing a thumb does not reflow long text.
class QuietBar final:public QScrollBar {
    QTimer pulse_;
    QPointer<QWidget> owner_;
public:
    explicit QuietBar(QWidget* parent):QScrollBar(Qt::Vertical,parent),owner_(parent) {
        setFixedWidth(9);setAttribute(Qt::WA_OpaquePaintEvent,false);setAutoFillBackground(false);
        pulse_.setSingleShot(true);
        connect(&pulse_,&QTimer::timeout,this,[this]{update();});
        connect(this,&QScrollBar::valueChanged,this,[this]{pulse_.start(800);update();});
        parent->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* sender,QEvent* ev)override {
        if(ev->type()==QEvent::Enter||ev->type()==QEvent::Leave)update();
        return QScrollBar::eventFilter(sender,ev);
    }
    void paintEvent(QPaintEvent*)override{
        if(maximum()<=minimum()||(!isSliderDown()&&!underMouse()&&!pulse_.isActive()&&
           (!owner_||!owner_->underMouse())))return;
        QStyleOptionSlider opt;initStyleOption(&opt);
        auto knob=style()->subControlRect(QStyle::CC_ScrollBar,&opt,QStyle::SC_ScrollBarSlider,this);
        auto color=palette().color(QPalette::WindowText);color.setAlpha(underMouse()?160:105);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);p.setBrush(color);
        p.drawRoundedRect(QRectF((width()-4)*.5,knob.y(),4,knob.height()),2,2);
    }
};
} // namespace memo::controls
