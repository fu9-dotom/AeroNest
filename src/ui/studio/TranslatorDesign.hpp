#pragma once
#include "ExchangeGlyph.hpp"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QEnterEvent>
#include <QInputMethodEvent>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QCloseEvent>

namespace studio::translation::art {
inline QFont type(int px,QFont::Weight weight=QFont::Normal){
    QFont f;f.setFamilies({"Segoe UI Variable Text","Segoe UI","Microsoft YaHei UI"});
    f.setPixelSize(px);f.setWeight(weight);f.setHintingPreference(QFont::PreferNoHinting);return f;
}
inline void draw(QPainter& p,const QString& s,QPointF center,QColor ink,int size){
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.translate(center);p.scale(size/24.,size/24.);
    p.setPen(QPen(ink,1.85,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const auto line=[&](double a,double b,double c,double d){p.drawLine(QPointF(a,b),QPointF(c,d));};
    const auto box=[&](double x,double y,double w,double h,double r=2.5){p.drawRoundedRect(QRectF(x,y,w,h),r,r);};
    const auto dot=[&](double x,double y,double r){p.drawEllipse(QPointF(x,y),r,r);};
    if(s=="close"||s=="clear"){
        line(-6.5,-6.5,6.5,6.5);line(-6.5,6.5,6.5,-6.5);
    }else if(s=="min")line(-7,0,7,0);
    else if(s=="swap")board::exchangeGlyph(p,{},ink,23);
    else if(s=="copy"){
        box(-3,-3,12,12);QPainterPath a;a.moveTo(-6,3);a.quadTo(-9,3,-9,0);
        a.lineTo(-9,-6);a.quadTo(-9,-9,-6,-9);a.lineTo(0,-9);a.quadTo(3,-9,3,-6);p.drawPath(a);
    }else if(s=="clip"){
        box(-7.5,-7,15,16);p.setBrush(QColor("#1d2538"));box(-3.5,-10,7,5,1.7);
        line(-3.5,1,3.5,1);line(.5,-2,3.5,1);line(3.5,1,.5,4);
    }else if(s=="snip"){
        for(int i=0;i<4;++i){line(-9,-4,-9,-7);line(-9,-7,-7,-9);line(-7,-9,-4,-9);p.rotate(90);}
        line(-8,0,8,0);
    }else if(s=="listen"){
        QPainterPath a;a.moveTo(-10,-3);a.lineTo(-6,-3);a.lineTo(-1,-8);a.lineTo(-1,8);
        a.lineTo(-6,3);a.lineTo(-10,3);a.closeSubpath();p.drawPath(a);
        p.drawArc(QRectF(-4,-5,10,10),-42*16,84*16);
        p.drawArc(QRectF(-8,-9,18,18),-42*16,84*16);
    }else if(s=="stop"){
        p.setBrush(ink);box(-5.5,-5.5,11,11,1.6);
    }else if(s=="tick"){line(-7,0,-2,5);line(-2,5,8,-5);}
    else if(s=="down"){line(-4.8,-2,0,2.5);line(0,2.5,4.8,-2);}
    else if(s=="refresh"||s=="recent"){
        p.drawArc(QRectF(-8.5,-8.5,17,17),175*16,310*16);line(-9,-7,-9,-1.6);line(-9,-1.6,-3.8,-1.6);
        if(s=="recent"){line(0,-4,0,0);line(0,0,4,2.6);}
    }else if(s=="options"){
        line(-9,-5,-6,-5);line(-.5,-5,9,-5);dot(-3.3,-5,2.7);
        line(-9,5,.5,5);line(6,5,9,5);dot(3.3,5,2.7);
    }else if(s=="dock"||s=="float"){
        box(-10,-7.5,20,15,3);p.setBrush(ink);
        if(s=="dock")box(-4.5,-5,9,2,1);
        else box(-4,-3,8,6,1.4);
    }else if(s=="go"){line(-8,0,8,0);line(2,-6,8,0);line(8,0,2,6);}
    else if(s=="spark"){
        QPainterPath path;path.moveTo(-1,-9);path.quadTo(0,0,8,1);path.quadTo(0,2,-1,10);
        path.quadTo(-2,2,-10,1);path.quadTo(-2,0,-1,-9);p.drawPath(path);
        line(6,-9,6,-5);line(4,-7,8,-7);
    }else if(s=="translate"){
        line(-10,-6,2,-6);line(-4,-9,-4,-6);
        QPainterPath a;a.moveTo(-.8,-6);a.quadTo(-1.2,1,-9,5);a.moveTo(-7,-2);a.quadTo(-5,2,-1,3);p.drawPath(a);
        line(0,9,4.8,-3);line(4.8,-3,9.5,9);line(1.7,5,8,5);
    }else if(s=="delete"){
        line(-8,-6,8,-6);line(-3,-9,3,-9);box(-6,-6,12,15,2);line(-2,-2,-2,5);line(2,-2,2,5);
    }else if(s=="back"){line(-7,0,7,0);line(-7,0,-1,-6);line(-7,0,-1,6);}
    else if(s=="route"){
        dot(0,0,8.7);p.drawEllipse(QRectF(-3.6,-8.7,7.2,17.4));line(-8,0,8,0);
    }else if(s=="pc"){box(-9,-7.5,18,12.5);line(0,5,0,8);line(-5,8,5,8);}
    else if(s=="note"){dot(0,0,8.7);line(0,-4,0,1);line(0,4.5,0,4.5);}
    p.restore();
}
inline QIcon icon(const QString& key,int size=17,const QColor& color=QColor("#ccd9f1")){
    QIcon result;
    for(auto mode:{QIcon::Normal,QIcon::Disabled,QIcon::Active}){
        QPixmap canvas(3*size,3*size);canvas.setDevicePixelRatio(3.);canvas.fill(Qt::transparent);
        QPainter p(&canvas);if(mode==QIcon::Disabled)p.setOpacity(.4);
        draw(p,key,QPointF(size*.5,size*.5),mode==QIcon::Active?color.lighter(116):color,size);
        p.end();result.addPixmap(canvas,mode);
    }
    return result;
}
inline QPushButton* button(const QString& id,const QString& label,const QString& glyph={},
                           const QString& tip={},int size=17){
    auto* w=new QPushButton(label);
    w->setAutoDefault(false);w->setDefault(false);w->setObjectName(id);w->setFont(type(13,QFont::Medium));
    w->setCursor(Qt::PointingHandCursor);w->setAccessibleName(tip.isEmpty()?label:tip);w->setToolTip(tip);
    w->setFixedHeight(31);
    if(!glyph.isEmpty()){w->setIcon(icon(glyph,size));w->setIconSize({size,size});}
    if(label.isEmpty())w->setFixedWidth(32);
    return w;
}
inline QLabel* caption(const QString& s,int px=12,const char* color="#c6d2e9",QFont::Weight weight=QFont::Normal){
    auto* l=new QLabel(s);l->setTextFormat(Qt::PlainText);l->setFont(type(px,weight));
    l->setStyleSheet("color:"+QString(color)+";background:transparent;border:none;");return l;
}
template<class L=QHBoxLayout> L* layout(QWidget* owner,int gap=6,int x=0,int y=0){
    auto* l=new L(owner);l->setContentsMargins(x,y,x,y);l->setSpacing(gap);return l;
}
inline void refresh(QWidget* w){w->style()->unpolish(w);w->style()->polish(w);w->update();}
class Select final:public QComboBox {
    bool textOnly_;
public:
    Select(const QString& id,bool lang=false):textOnly_(lang){
        setObjectName(id);setFont(type(lang?15:13,lang?QFont::DemiBold:QFont::Medium));setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);setFixedHeight(32);
        setFixedWidth(lang?114:152);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);
        if(!isEnabled())p.setOpacity(.55);
        if(!textOnly_||underMouse()||hasFocus()){
            p.setBrush(underMouse()||hasFocus()?QColor(201,213,255,48):QColor(211,226,255,24));
            p.drawRoundedRect(rect(),9,9);
        }
        const auto left=textOnly_?6:11;
        const int n=qMin(width()-left-25,fontMetrics().horizontalAdvance(currentText()));
        p.setPen(textOnly_?QColor("#f0f3ff"):QColor("#dce3fa"));
        p.drawText(QRect(left,0,width()-left-22,height()),Qt::AlignLeft|Qt::AlignVCenter,
                   fontMetrics().elidedText(currentText(),Qt::ElideRight,width()-left-22));
        draw(p,"down",{textOnly_?double(n+left+13):double(width()-17),height()*.5},QColor("#ccd7ec"),17);
    }
    void wheelEvent(QWheelEvent* e)override{e->ignore();}
    void showPopup()override{
        auto* m=new QMenu(this);m->setAttribute(Qt::WA_DeleteOnClose);
        m->setWindowFlags(m->windowFlags()|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint);
        m->setAttribute(Qt::WA_TranslucentBackground);m->setFont(type(13));
        m->setStyleSheet("QMenu{background:#202a40;color:#e1e8ff;border:1px solid #36425b;border-radius:12px;padding:6px;}"
            "QMenu::item{padding:7px 14px 7px 14px;border-radius:7px;}QMenu::item:selected{background:#3b4675;}");
        for(int i=0;i<count();++i){
            auto* a=m->addAction((i==currentIndex()?QStringLiteral("✓  "):QStringLiteral("     "))+itemText(i));
            connect(a,&QAction::triggered,this,[this,i]{setCurrentIndex(i);emit activated(i);});
        }
        m->setMinimumWidth(qMax(150,width()));m->popup(mapToGlobal(QPoint(0,height()+4)));
    }
};

class Editor final: public QPlainTextEdit {
    QPoint press_;
    bool composing_=false;
public:
    std::function<void()> submit;
    std::function<void()> copyAll;
    std::function<void(QImage)> pasteImage;
    Editor(const char* id,bool result){
        setObjectName(id);setFrameStyle(QFrame::NoFrame);setTabChangesFocus(true);
        setMinimumSize(68,52);setReadOnly(result);setFont(type(17));
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        document()->setDocumentMargin(2.);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        setPlaceholderText(result?QStringLiteral("译文"):QStringLiteral("输入或粘贴原文"));
        QPalette colors=palette();colors.setColor(QPalette::PlaceholderText,QColor("#b8c6df"));
        colors.setColor(QPalette::Text,QColor("#eef2ff"));colors.setColor(QPalette::Base,Qt::transparent);
        colors.setColor(QPalette::Highlight,QColor("#505d9c"));colors.setColor(QPalette::HighlightedText,Qt::white);
        setPalette(colors);
        if(result)setToolTip(QStringLiteral("单击复制全部，拖动选择部分文字"));
    }
    void inputMethodEvent(QInputMethodEvent* e)override{
        composing_=!e->preeditString().isEmpty();
        QPlainTextEdit::inputMethodEvent(e);
    }
    void keyPressEvent(QKeyEvent* e)override{
        const bool enter=e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter;
        if(enter&&submit&&!isReadOnly()&&!composing_&&!(e->modifiers()&~Qt::KeypadModifier)){
            e->accept();if(!e->isAutoRepeat())submit();return;
        }
        QPlainTextEdit::keyPressEvent(e);
    }
    void mousePressEvent(QMouseEvent* e)override{press_=e->pos();QPlainTextEdit::mousePressEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e)override{
        QPlainTextEdit::mouseReleaseEvent(e);
        if(copyAll&&e->button()==Qt::LeftButton&&!textCursor().hasSelection()&&!toPlainText().isEmpty()
            &&(e->pos()-press_).manhattanLength()<QApplication::startDragDistance())copyAll();
    }
    void insertFromMimeData(const QMimeData* mime)override{
        if(!isReadOnly()&&mime&&mime->hasImage()&&!mime->hasText()&&pasteImage){
            pasteImage(qvariant_cast<QImage>(mime->imageData()));return;
        }
        QPlainTextEdit::insertFromMimeData(mime);
    }
    bool canInsertFromMimeData(const QMimeData* mime)const override{
        return (mime&&!isReadOnly()&&mime->hasImage())||QPlainTextEdit::canInsertFromMimeData(mime);
    }
};
class Knob final: public QPushButton {
public:
    explicit Knob(const QString& name,const QString& title):QPushButton(title){
        setObjectName(name);setAutoDefault(false);setCheckable(true);setFont(type(12));
        setCursor(Qt::PointingHandCursor);setFixedHeight(30);setFixedWidth(fontMetrics().horizontalAdvance(title)+46);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.5);
        p.setPen(isChecked()?QColor("#edf1ff"):QColor("#ccd7eb"));
        p.drawText(rect().adjusted(2,0,-38,0),Qt::AlignLeft|Qt::AlignVCenter,text());
        p.setPen(Qt::NoPen);p.setBrush(isChecked()?QColor("#8177ff"):QColor(212,224,255,underMouse()?72:45));
        p.drawRoundedRect(QRectF(width()-34,7,32,16),8,8);
        p.setBrush(isChecked()?QColor("#fcfcff"):QColor("#e1e7f5"));
        p.drawEllipse(QPointF(width()-(isChecked()?11.:25.),15.),5.6,5.6);
        if(hasFocus()){p.setBrush(Qt::NoBrush);p.setPen(QColor("#747fbb"));p.drawRoundedRect(rect().adjusted(0,0,-1,-1),7,7);}
    }
};
inline QString sheet(){
    return QStringLiteral(R"(
QDialog#workspaceTranslate { background: transparent; color: #e9edff; }
QWidget#sourcePane, QWidget#outputPane, QWidget#servicePage, QWidget#historyPage {
    background:qlineargradient(x1:0,y1:0,x2:.8,y2:1,stop:0 rgba(220,237,255,28),stop:1 rgba(188,211,255,13));
    border-radius:16px;
}
QWidget#outputPane {
    background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(185,193,255,35),stop:1 rgba(176,198,255,16));
}
QWidget#chooser {background:rgba(211,226,255,24);border-radius:10px;}
QWidget#hairline {background:rgba(204,221,255,34); border:none;}
QWidget#divider {background:rgba(206,224,255,47); border:none;}
QPlainTextEdit, QScrollArea, QScrollArea>QWidget>QWidget {background:transparent;border:0;color:#f2f5ff;}
QLineEdit, QKeySequenceEdit QLineEdit {background:rgba(6,12,27,102); color:#f4f6ff; border:1px solid rgba(178,195,239,36);
      border-radius:9px; padding:5px 10px;selection-background-color:#4e5990;selection-color:white;}
QLineEdit:focus, QKeySequenceEdit QLineEdit:focus {border-color:#7f86d7;}
QLineEdit:disabled {color:#778299;}
QPushButton {background:transparent; border:none; color:#d7e1f3; border-radius:8px; padding:0 6px;}
QPushButton:hover {background:rgba(214,228,255,39);color:#fafbff;}
QPushButton:pressed {background:rgba(137,153,221,54); color:#e5eaff;}
QPushButton:checked {background:rgba(157,162,255,70); color:#e4e7ff;}
QPushButton:disabled {color:#9baac4;}
QPushButton:focus {border:1px solid #6775b1;}
QPushButton#close:hover {background:#91434e;}
QPushButton#machine, QPushButton#ai {font-weight:600; padding:0 10px; font-size:12px; color:#c4cfe7;}
QPushButton#machine:checked, QPushButton#ai:checked {background:qlineargradient(x1:0,y1:0,x2:1,y2:1,
    stop:0 rgba(159,160,255,114),stop:1 rgba(114,128,230,77)); color:#fafbff;}
QPushButton#primary, QPushButton#done {
    background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #998aff,stop:1 #746dea);
    color:white;font-size:14px; font-weight:600; border-radius:11px;padding:0 15px;}
QPushButton#primary:hover, QPushButton#done:hover {background:#948aff;}
QPushButton#primary:pressed, QPushButton#done:pressed {background:#6767d4;}
QPushButton#primary:disabled {background:rgba(159,166,246,57);color:#c0cce8;}
QPushButton#swap {background:rgba(90,101,161,214);border:4px solid rgba(14,21,40,198);border-radius:21px;padding:0;}
QPushButton#swap:hover {background:#515989;} QPushButton#swap:pressed {background:#414877;}
QPushButton#copy {background:rgba(202,210,255,34); color:#eef3ff; padding:0 11px;}
QPushButton#copy:hover {background:rgba(158,174,248,77);} QPushButton#copy:disabled {background:rgba(206,218,255,17); color:#a1aec4;}
QPushButton#retry,QPushButton#tryOther {color:#dedbff; background:rgba(149,153,235,60); padding:0 10px;}
QPushButton#eraseAll:hover,QPushButton#remove:hover {color:#ffc3be; background:#563645;}
QScrollBar:vertical{background:transparent;width:6px;margin:3px 0;}
QScrollBar::handle:vertical{background:rgba(209,222,255,59);min-height:24px;border-radius:3px;}
QScrollBar::handle:vertical:hover{background:#626e91;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:none;}
QToolTip {color:#f0f2ff; background:#242e44; border:none; padding:5px;}
QMenu {background:#232d43;color:#eef2ff;border:none;padding:6px;}
QMenu::item {padding:6px 16px;border-radius:6px;}QMenu::item:selected{background:#3c4974;}
)");
}
} // namespace studio::translation::art
