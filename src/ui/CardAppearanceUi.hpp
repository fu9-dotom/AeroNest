#pragma once

#include "ElaDialogHost.hpp"
#include <ElaScrollArea.h>
#include <ElaSlider.h>
#include <QFrame>
#include <QHBoxLayout>
#include <QPainter>
#include <QSignalBlocker>
#include <QVBoxLayout>

// Both editors share the visual hierarchy; preview and persistence stay separate.
namespace card_appearance_ui {
inline QLabel* label(QWidget* parent,const QString& text,const char* role,int pixels,bool bold=false) {
    auto* result=aero_ela::label(text,pixels,parent,bold);
    aero_ela::role(result,role);
    result->setWordWrap(false);
    return result;
}

inline QLabel* caption(QWidget* parent,const QString& text) {
    auto* result=label(parent,text,"caption",12);
    result->setObjectName("appearanceHint");
    return result;
}

inline QVBoxLayout* header(aero_ela::Dialog* dialog,const QString& subtitle,QPushButton* reset) {
    dialog->setWindowTitle(QStringLiteral("卡片外观"));
    dialog->setModal(false);
    auto* root=new QVBoxLayout(dialog);
    root->setContentsMargins(24,dialog->getAppBarHeight()+12,24,18);
    root->setSpacing(10);
    auto* row=new QHBoxLayout;
    auto* heading=label(dialog,dialog->windowTitle(),"heading",24,true);
    heading->setObjectName("appearanceHeading");
    row->addWidget(heading);
    row->addStretch();
    row->addWidget(reset);
    root->addLayout(row);
    auto* hint=caption(dialog,subtitle);
    hint->setWordWrap(true);
    hint->setToolTip(subtitle);
    root->addWidget(hint);
    return root;
}

inline QVBoxLayout* sections(QVBoxLayout* root,const char* name) {
    auto* scroll=new ElaScrollArea(root->parentWidget());
    scroll->setObjectName(name);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setStyleSheet(QStringLiteral("QScrollArea {background: transparent; border: none;}"));
    auto* content=new QWidget;
    auto* layout=new QVBoxLayout(content);
    layout->setContentsMargins(0,0,2,0);
    layout->setSpacing(12);
    layout->setAlignment(Qt::AlignTop);
    scroll->setWidget(content);
    content->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll,1);
    return layout;
}

inline QVBoxLayout* section(QVBoxLayout* parent,const char* name) {
    auto* frame=new QFrame(parent->parentWidget());
    frame->setObjectName(name);
    aero_ela::role(frame,"surface");
    frame->setStyleSheet(QStringLiteral(
        "QFrame[aeroRole=\"surface\"] {background:white;border:1px solid #E0E3E8;border-radius:8px;}"));
    auto* layout=new QVBoxLayout(frame);
    layout->setContentsMargins(16,12,16,12);
    layout->setSpacing(8);
    parent->addWidget(frame);
    return layout;
}

inline QSlider* slider(QVBoxLayout* parent,const QString& text,const char* name,
                       const char* valueName,const char* sectionName,QLabel*& value,
                       int low,int high,int page,const QString& left,const QString& right) {
    auto* group=section(parent,sectionName);
    auto* frame=group->parentWidget();
    auto* row=new QHBoxLayout;
    auto* title=label(frame,text,"section",15,true);
    row->addWidget(title);
    row->addStretch();
    value=label(frame,QString(),"value",15,true);
    value->setObjectName(valueName);
    value->setMinimumWidth(value->fontMetrics().horizontalAdvance(QStringLiteral("100%")));
    value->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    row->addWidget(value);
    group->addLayout(row);

    auto* control=new ElaSlider(Qt::Horizontal,frame);
    control->setObjectName(name);
    control->setAccessibleName(text);
    control->setRange(low,high);
    control->setSingleStep(1);
    control->setPageStep(page);
    control->setMinimumHeight(24);
    title->setBuddy(control);
    group->addWidget(control);
    auto* ends=new QHBoxLayout;
    ends->addWidget(caption(frame,left));
    ends->addStretch();
    ends->addWidget(caption(frame,right));
    group->addLayout(ends);
    return control;
}

// ElaPushButton does not paint the checked state itself. A scalable mark keeps
// the selection visible without relying on hue, glyph coverage or a bitmap.
class Swatch final : public ElaPushButton {
public:
    Swatch(const QString& name,const QColor& color,QWidget* parent)
        : ElaPushButton(name,parent) {
        aero_ela::role(this,"swatch");
        setAccessibleName(QStringLiteral("玻璃颜色：%1").arg(name));
        setProperty("appearancePresetColor",color.name());
        setCheckable(true);
        setAutoDefault(false);
        setMinimumHeight(36);
        setBorderRadius(6);
        setLightDefaultColor(color);
        setLightHoverColor(color.lighter(105));
        setLightPressColor(color.darker(108));
        setLightTextColor(color.lightness()<120?QColor("#FFFFFF"):QColor("#20354A"));
    }
protected:
    void paintEvent(QPaintEvent* event) override {
        ElaPushButton::paintEvent(event);
        if(!isChecked()&&!hasFocus())return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor ink=isEnabled()?getLightTextColor():QColor("#627182");
        if(isChecked()) {
            painter.setPen(QPen(ink,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            const qreal y=height()/2.0;
            const QPointF tick[]={{8,y},{11,y+3},{17,y-4}};
            painter.drawPolyline(tick,3);
        }
        if(hasFocus()) {
            painter.setPen(QPen(ink,1,Qt::DashLine));
            painter.drawRoundedRect(rect().adjusted(3,3,-4,-4),4,4);
        }
    }
};

inline void syncPresets(QWidget* dialog,const QColor& color) {
    for(auto* button:dialog->findChildren<QPushButton*>()){
        const auto presetColor=button->property("appearancePresetColor");
        if(!presetColor.isValid())continue;
        const QSignalBlocker guard(button);
        button->setChecked(QColor(presetColor.toString())==color);
    }
}

inline QLabel* errorLabel(QVBoxLayout* root) {
    auto* error=label(root->parentWidget(),QString(),"error",13);
    error->setObjectName("appearanceError");
    error->setWordWrap(true);
    error->setMinimumHeight(error->fontMetrics().height());
    root->addWidget(error);
    return error;
}
} // namespace card_appearance_ui
