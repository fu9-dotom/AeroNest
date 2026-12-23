#pragma once
#include "StudioControls.hpp"
#include "rail/Options.hpp"
#include <QLineEdit>
#include <QSignalBlocker>
#include <QSlider>
#include <functional>

namespace studio::ui {

// The checked ring stays visible on very dark and on very light wallpaper.
class TintChip final : public QAbstractButton {
    QColor tone_;
public:
    TintChip(const QString& colour,const QString& name):tone_(colour){
        setObjectName("tint_"+colour.mid(1));setAccessibleName(name);setToolTip(name);
        setCheckable(true);setFixedSize(28,28);setCursor(Qt::PointingHandCursor);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.45);
        const QPointF c(14,14);
        if(isChecked()||hasFocus()||underMouse()){
            p.setPen(QPen(isChecked()?QColor("#086cce"):QColor("#92bce4"),1.7));p.drawEllipse(c,12.7,12.7);
        }
        p.setPen(Qt::NoPen);p.setBrush(tone_);p.drawEllipse(c,10.,10.);
        if(isChecked()){
            p.setPen(QPen(Qt::white,1.8,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(QPointF(10,14),QPointF(13,17));p.drawLine(QPointF(13,17),QPointF(18,11));
        }
    }
};

class OpacitySlider final:public QSlider {
public:
    OpacitySlider():QSlider(Qt::Horizontal){setCursor(Qt::PointingHandCursor);setFixedHeight(24);}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.53);
        const qreal cy=height()/2.;
        const int span=qMax(1,width()-18);
        const qreal cx=9.+QStyle::sliderPositionFromValue(minimum(),maximum(),sliderPosition(),span,
                invertedAppearance()!=(layoutDirection()==Qt::RightToLeft));
        const auto start=invertedAppearance()!=(layoutDirection()==Qt::RightToLeft)?width()-9.:9.;
        p.setPen(QPen(QColor("#dce7f2"),4.5,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(9.,cy),QPointF(width()-9.,cy));
        p.setPen(QPen(QColor("#218add"),4.5,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(start,cy),QPointF(cx,cy));
        if(underMouse()||isSliderDown()||(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange))){
            p.setPen(Qt::NoPen);p.setBrush(QColor(27,145,234,35));p.drawEllipse(QPointF(cx,cy),9.,9.);
        }
        p.setBrush(Qt::white);p.setPen(QPen(QColor("#1b81d0"),1.8));
        p.drawEllipse(QPointF(cx,cy),6.4,6.4);
    }
};

class IslandGlass final : public QWidget {
    QLineEdit* hex_=new QLineEdit;
    QSlider* slider_=new OpacitySlider;
    QLabel* percent_=label("",13,QColor("#1366ac"),QFont::DemiBold,true);
    QVector<TintChip*> chips_;
    QString colour_=QStringLiteral("#101d33");
    void selectColour(const QString& value){
        colour_=value.toLower();hex_->setText(colour_.toUpper());
        for(auto* chip:chips_)chip->setChecked(chip->objectName().mid(5)==colour_.mid(1));
    }
    void showLevel(){percent_->setText(QString::number(slider_->value())+'%');}
    void commit(){if(save)save({{"tint",colour_},{"transparency",slider_->value()}});}
public:
    std::function<void(QString,int)> sample;
    std::function<void(QJsonObject)> save;
    IslandGlass(){
        setObjectName("islandPalette");
        auto* col=vertical(this,7);auto* line=new QHBoxLayout;line->setSpacing(5);col->addLayout(line);
        const QList<QPair<QString,QString>> colours={
            {"#101d33",QStringLiteral("墨蓝")},{"#303239",QStringLiteral("石墨")},
            {"#145d62",QStringLiteral("松绿")},{"#473673",QStringLiteral("暮紫")},{"#773655",QStringLiteral("莓红")}
        };
        for(const auto& v:colours){
            auto* chip=new TintChip(v.first,v.second);line->addWidget(chip);chips_.append(chip);
            connect(chip,&QAbstractButton::clicked,this,[this,name=v.first]{selectColour(name);commit();});
        }
        hex_->setMaxLength(7);hex_->setFixedSize(86,28);hex_->setAlignment(Qt::AlignCenter);
        hex_->setObjectName("islandTint");hex_->setAccessibleName(QStringLiteral("自定义颜色 #RRGGBB"));
        hex_->setToolTip(QStringLiteral("输入颜色，例如 #215678，回车保存"));
        hex_->setStyleSheet("QLineEdit{border:1px solid #c4d8ed;color:#193c61;background:white;border-radius:8px;font:13px 'Segoe UI';}"
                            "QLineEdit:focus{border:1px solid #2583d9;}QLineEdit:disabled{color:#8391a6;}");
        line->addSpacing(2);line->addWidget(hex_);
        auto* reset=new QPushButton(QStringLiteral("重置"));
        reset->setObjectName("resetIslandGlass");reset->setAutoDefault(false);reset->setCursor(Qt::PointingHandCursor);
        reset->setAccessibleName(QStringLiteral("重置灵动岛颜色和透明度"));
        reset->setStyleSheet("QPushButton{color:#156bbe;background:transparent;padding:3px 2px;border:0;font:13px 'Microsoft YaHei UI';}"
                             "QPushButton:hover,QPushButton:focus{color:#064989;background:#eaf4ff;border-radius:6px;}");
        line->addWidget(reset);
        auto* levels=new QHBoxLayout;levels->setSpacing(10);col->addLayout(levels);
        levels->addWidget(label(QStringLiteral("透明度"),12,QColor("#58708c")));
        slider_->setObjectName("islandTransparency");slider_->setRange(0,85);slider_->setSingleStep(1);slider_->setPageStep(5);
        slider_->setAccessibleName(QStringLiteral("灵动岛背景透明度（百分比）"));
        percent_->setFixedWidth(34);percent_->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        levels->addWidget(slider_,1);levels->addWidget(percent_);
        connect(hex_,&QLineEdit::editingFinished,this,[this]{
            QString value=hex_->text().trimmed();if(value.size()==6)value.prepend('#');
            if(!rail::Options::validTint(value)){selectColour(colour_);return;}
            selectColour(value);commit();
        });
        connect(slider_,&QSlider::valueChanged,this,[this](int value){
            showLevel();if(sample)sample(colour_,value);
            if(!slider_->isSliderDown())commit();
        });
        // No disk churn during a drag. Only the in-window art changes until release.
        connect(slider_,&QSlider::sliderReleased,this,[this]{commit();});
        connect(reset,&QPushButton::clicked,this,[this]{sync(rail::Options{}.appearance());commit();});
        sync(rail::Options{}.appearance());
    }
    void sync(const QJsonObject& value){
        const auto opts=rail::Options{}.withAppearance(value).value_or(rail::Options{});
        if(!hex_->hasFocus()||opts.tint!=colour_)selectColour(opts.tint);
        if(!slider_->isSliderDown()){
            const QSignalBlocker guard(slider_);slider_->setValue(opts.transparency);showLevel();
        }else if(sample)sample(colour_,slider_->value());
    }
};
} // namespace studio::ui
