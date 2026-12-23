#pragma once
#include "StudioArt.hpp"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QTextDocument>

namespace studio::ui {
inline QLabel* label(const QString& text,int px,const QColor& color=QColor("#162d48"),
                    QFont::Weight weight=QFont::Normal,bool latin=false){
    auto* l=new QLabel;
    l->setTextFormat(Qt::PlainText);
    l->setText(text);
    l->setFont(fontFor(px,weight,latin));
    auto palette=l->palette();
    palette.setColor(QPalette::WindowText,color);
    l->setPalette(palette);
    return l;
}

inline QHBoxLayout* horizontal(QWidget* host,int spacing=0){
    auto* layout=new QHBoxLayout(host);
    layout->setContentsMargins(0,0,0,0);layout->setSpacing(spacing);
    return layout;
}
inline QVBoxLayout* vertical(QWidget* host,int spacing=0){
    auto* layout=new QVBoxLayout(host);
    layout->setContentsMargins(0,0,0,0);layout->setSpacing(spacing);
    return layout;
}

class NavButton final:public QPushButton {
    Art& art_;
    QString glyph_;
public:
    NavButton(Art& art,const QString& icon,const QString& name):QPushButton(name),art_(art),glyph_(icon){
        setAutoDefault(false);setCheckable(true);setFixedHeight(45);
        setCursor(Qt::PointingHandCursor);setToolTip(name);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto color=isChecked()?QColor("#0766c4"):QColor("#415977");
        const auto r=QRectF(rect()).adjusted(1,1,-1,-1);
        if(isChecked()||underMouse()||isDown())box(p,r,10,isChecked()?QColor("#d5e9ff"):QColor("#e0ebf8"));
        const bool simple=width()<106;
        const auto left=simple?(width()-18.)/2:width()>=150?15.:10.;
        art_.icon(p,glyph_,{left,(height()-18.)/2,18,18},color);
        if(!simple)caption(p,{left+31.,0,width()-left-31.,qreal(height())},text(),color,
                           isCheckable()?15:13,isChecked()?QFont::Bold:QFont::Normal,Qt::AlignVCenter|Qt::AlignLeft);
        if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange))box(p,r,10,Qt::transparent,QPen(QColor("#4d91da"),1.4));
    }
};

class Switch final:public QCheckBox {
public:
    Switch(const QString& key,const QString& name){
        setObjectName(key);setAccessibleName(name);setFixedSize(49,32);
        setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
    }
    bool hitButton(const QPoint& pos)const override{return rect().contains(pos);}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.46);
        const bool hover=underMouse()&&isEnabled();
        const auto color=isChecked()?QColor(hover?"#045bb8":"#096bcb"):QColor(hover?"#a8b8ca":"#bfccdb");
        box(p,{3,4,43,24},12,color);
        const QRectF knob(isChecked()?25.:6.,7,isDown()?19.:18.,18);
        box(p,knob.translated(0,1),9,QColor(10,47,92,32));box(p,knob,9,Qt::white);
        if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange))box(p,{.9,1.8,47.2,28.4},14.,Qt::transparent,QPen(QColor("#3687d0"),1.3));
    }
};

inline QPushButton* action(QString id,QString text,bool primary=false){
    auto* b=new QPushButton(text);
    b->setObjectName(id);b->setAutoDefault(false);
    b->setFont(fontFor(13,QFont::Medium));
    b->setCursor(Qt::PointingHandCursor);b->setFixedHeight(36);
    b->setProperty("role",primary?"primary":"action");
    return b;
}

class Choice final:public QComboBox {
    Art& art_;
public:
    Choice(Art& art):art_(art){
        setFont(fontFor(12));setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setMinimumContentsLength(5);setFixedHeight(36);setMinimumWidth(98);setMaximumWidth(210);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(QStringLiteral("选择卡片"));setObjectName("card");
        connect(this,&QComboBox::currentTextChanged,this,[this]{setToolTip(Qt::convertFromPlainText(currentText()));});
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.52);
        box(p,QRectF(rect()).adjusted(1,1,-1,-1),9,Qt::white,
            QPen(QColor(hasFocus()||underMouse()?"#3180c7":"#cfdef0"),1.35));
        caption(p,{11,0,width()-37.,qreal(height())},fontMetrics().elidedText(currentText(),Qt::ElideRight,width()-37),
                QColor("#162d48"),12,QFont::Normal,Qt::AlignVCenter|Qt::AlignLeft);
        art_.icon(p,"down",{width()-24.,11,14,14});
    }
};

class Options final:public QFrame {
    QButtonGroup* group_;
public:
    Options(QString name,const QStringList& labels,const QString& accessible){
        setObjectName(name);setAccessibleName(accessible);setProperty("kind","options");
        setFixedSize(215,38);
        group_=new QButtonGroup(this);
        auto* line=horizontal(this,3);line->setContentsMargins(4,4,4,4);
        for(int i=0;i<labels.size();++i){
            auto* b=new QPushButton(labels[i]);b->setObjectName(name+QString::number(i));
            b->setFont(fontFor(13,QFont::Medium));b->setProperty("role","option");
            b->setAutoDefault(false);b->setCursor(Qt::PointingHandCursor);b->setCheckable(true);
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
            b->setAccessibleName(accessible+QStringLiteral(" · ")+labels[i]);
            group_->addButton(b,i);line->addWidget(b,1);
        }
    }
    void choose(int i){if(auto* b=group_->button(i))b->setChecked(true);}
    QButtonGroup* buttons()const{return group_;}
};

// Scoped to this dialog; it never resets the application's palette or theme.
inline const char* sheet(){
    return R"QSS(
      #studioSettings, #canvas, QScrollArea#body { background: #f5f8fc; border: 0; }
      #sidebar { background:#edf3f9; border:0; border-right:1px solid #dce6f0; }
      QFrame[kind="panel"] { background:#ffffff; border:1px solid #dae5f3; border-radius:16px; }
      QFrame[kind="rule"] { background:#e3ebf4; border:0; }
      QFrame[kind="options"] { background:#eef3f8;border:0; border-radius:10px; }
      QPushButton[role] { border:1px solid #cedff2; border-radius:9px; background:#ffffff;
                          padding:0 12px; color:#19344e; }
      QPushButton[role="action"]:hover { background:#edf6ff; border-color:#b1d3f8; }
      QPushButton[role="primary"] { background:#096dcd; color:#ffffff; border-color:#096dcd; }
      QPushButton[role="primary"]:hover { background:#075bb2; }
      QPushButton[role="option"] { background:transparent; color:#516985; border:1px solid transparent;
                                    border-radius:7px; padding:0; }
      QPushButton[role="option"]:hover { background:#e2ecf7; }
      QPushButton[role="option"]:checked { background:#ffffff; color:#0069cf; border-color:#dce8f4; }
      QPushButton[role]:focus { border-color:#408fe2; }
      QPushButton[role="primary"]:focus { border-color:#123a70; }
      QPushButton[role]:pressed { background:#dbeeff;color:#054780; }
      QPushButton[role]:disabled { background:#eff3f6; color:#879eb0; border-color:#e6edf4; }
      #notice { background:#fff1df; border:1px solid #f8d9b5; border-radius:8px; padding:8px 12px; }
      #startupQuestion { background:#f8fbff; }
      QScrollBar:vertical {background:#f5f8fc; width:10px; border:none; margin:0;}
      QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
      QScrollBar::handle:vertical {background:#b1c4d7; border-radius:4px; margin:1px; min-height:26px;}
      QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
    )QSS";
}
} // namespace studio::ui
