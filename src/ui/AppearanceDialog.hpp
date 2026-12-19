#pragma once

#include "CardAppearance.h"
#include "CardAppearanceUi.hpp"
#include <QColorDialog>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>
#include <utility>

// A small modeless editor. Material and optional file-list typography previews
// are committed independently of the native desktop/layout transactions.
class AppearanceDialog final : public aero_ela::Dialog {
public:
    using Settings=card_appearance::Settings;
    using Preview=std::function<void(Settings)>;
    using Commit=std::function<bool(Settings,bool,QString*)>;

    AppearanceDialog(QString title,Settings initial,Preview preview,Commit commit,
                     QWidget* parent=nullptr,bool showFileFont=false)
        :aero_ela::Dialog(parent),current_(initial),committed_(initial),
          preview_(std::move(preview)),commit_(std::move(commit)) {
        setObjectName(QStringLiteral("cardAppearanceDialog"));
        auto* reset=aero_ela::button(QStringLiteral("恢复默认"),this);
        reset->setObjectName("resetAppearanceButton");
        auto* layout=card_appearance_ui::header(this,title.isEmpty()?QStringLiteral("未命名卡片"):title,reset);
        auto* sections=card_appearance_ui::sections(layout,"appearanceSections");
        transparency_=card_appearance_ui::slider(sections,QStringLiteral("背景透明度"),
            "transparencySlider","transparencyValue","appearanceTransparencySection",
            percent_,0,90,5,QStringLiteral("更厚实"),QStringLiteral("更清透"));
        if(showFileFont){
            fileFontSize_=card_appearance_ui::slider(sections,QStringLiteral("文件名字号"),
                "fileFontSizeSlider","fileFontSizeValue","appearanceTypographySection",fileFontValue_,
                card_appearance::MinFileFontSize,card_appearance::MaxFileFontSize,2,
                QStringLiteral("较小 12"),QStringLiteral("较大 24"));
        }
        auto* colors=card_appearance_ui::section(sections,"appearanceColorSection");
        colors->addWidget(card_appearance_ui::label(colors->parentWidget(),QStringLiteral("玻璃颜色"),"section",15,true));
        auto*swatches=new QHBoxLayout;
        addPreset(swatches,QStringLiteral("冰蓝"),QStringLiteral("presetIce"),QColor(QStringLiteral("#C7E5FB")));
        addPreset(swatches,QStringLiteral("雾白"),QStringLiteral("presetWhite"),QColor(QStringLiteral("#EBEEF3")));
        addPreset(swatches,QStringLiteral("浅紫"),QStringLiteral("presetViolet"),QColor(QStringLiteral("#C7B8E8")));
        addPreset(swatches,QStringLiteral("墨灰"),QStringLiteral("presetInk"),QColor(QStringLiteral("#536275")));
        colors->addLayout(swatches);
        custom_=aero_ela::button(QString(),colors->parentWidget());custom_->setObjectName(QStringLiteral("customColorButton"));
        colors->addWidget(custom_);
        connect(custom_,&QPushButton::clicked,this,[this]{openColorPicker();});

        connect(reset,&QPushButton::clicked,this,[this]{current_=Settings{};syncControls();schedulePreview();});
        error_=card_appearance_ui::errorLabel(layout);
        auto* buttons=new QHBoxLayout;
        auto* apply=aero_ela::button(QStringLiteral("应用"),this,true);
        apply->setObjectName("applyAppearanceButton");
        auto* all=aero_ela::button(QStringLiteral("应用到全部"),this);
        all->setObjectName("applyAllAppearanceButton");
        auto* close=aero_ela::button(QStringLiteral("关闭"),this);
        close->setObjectName("closeAppearanceButton");
        buttons->addWidget(close);buttons->addStretch();buttons->addWidget(all);buttons->addWidget(apply);
        layout->addLayout(buttons);
        connect(apply,&QPushButton::clicked,this,[this]{applySettings(false);});
        connect(all,&QPushButton::clicked,this,[this]{applySettings(true);});
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        previewTimer_.setSingleShot(true);previewTimer_.setInterval(16);
        connect(&previewTimer_,&QTimer::timeout,this,[this]{if(!closing_){const auto callback=preview_;const auto settings=current_;if(callback)callback(settings);}});
        syncControls();
        connect(transparency_,&QSlider::valueChanged,this,[this](int value){
            current_.transparency=value;percent_->setText(QStringLiteral("%1%").arg(value));schedulePreview();
        });
        if(fileFontSize_)connect(fileFontSize_,&QSlider::valueChanged,this,[this](int value){
            current_.fileFontSize=value;fileFontValue_->setText(QString::number(value));schedulePreview();
        });
        aero_ela::setup(this,QSize(520,showFileFont?564:452));
    }

    Settings currentSettings()const{return current_;}
    Settings committedSettings()const{return committed_;}

protected:
    void done(int code)override {
        QPointer<AppearanceDialog> self(this);
        if(!closing_){
            closing_=true;previewTimer_.stop();
            if(colorPicker_)colorPicker_->reject();
            if(!self)return;
            current_=committed_;syncControls();
            const auto callback=preview_;const auto settings=committed_;
            if(callback)callback(settings);
            if(!self)return;
        }
        QDialog::done(code);
    }

private:
    Settings current_,committed_;
    Preview preview_;Commit commit_;
    QSlider*transparency_=nullptr;QLabel*percent_=nullptr;QLabel*error_=nullptr;
    QSlider*fileFontSize_=nullptr;QLabel*fileFontValue_=nullptr;
    QPushButton*custom_=nullptr;
    QTimer previewTimer_;QPointer<QColorDialog>colorPicker_;
    bool closing_=false;

    void addPreset(QHBoxLayout*row,const QString&name,const QString&objectName,const QColor&color){
        auto* button=new card_appearance_ui::Swatch(name,color,this);
        button->setObjectName(objectName);
        row->addWidget(button);
        connect(button,&QPushButton::clicked,this,[this,color]{current_.color=color;syncControls();schedulePreview();});
    }
    void syncControls(){
        const bool wasBlocked=transparency_->blockSignals(true);
        transparency_->setValue(current_.transparency);transparency_->blockSignals(wasBlocked);
        percent_->setText(QStringLiteral("%1%").arg(current_.transparency));
        if(fileFontSize_){
            const bool blocked=fileFontSize_->blockSignals(true);
            fileFontSize_->setValue(current_.fileFontSize);fileFontSize_->blockSignals(blocked);
            fileFontValue_->setText(QString::number(current_.fileFontSize));
        }
        custom_->setText(QStringLiteral("自定义颜色  %1").arg(current_.color.name().toUpper()));
        card_appearance_ui::syncPresets(this,current_.color);
    }
    void schedulePreview(){
        if(closing_)return;
        error_->clear();
        if(!previewTimer_.isActive())previewTimer_.start();
    }
    void flushPreview(){
        if(previewTimer_.isActive()){previewTimer_.stop();const auto callback=preview_;const auto settings=current_;if(callback)callback(settings);}
    }
    void applySettings(bool all){
        if(closing_)return;QPointer<AppearanceDialog> self(this);flushPreview();if(!self)return;
        QString error;const auto callback=commit_;const auto submitted=current_;
        const bool applied=callback&&callback(submitted,all,&error);if(!self)return;
        if(!applied){
            error_->setText(error.isEmpty()?QStringLiteral("外观设置尚未保存，请重试。") : error);return;
        }
        committed_=submitted;error_->clear();
    }
    void openColorPicker(){
        if(closing_)return;
        if(colorPicker_){colorPicker_->raise();colorPicker_->activateWindow();return;}
        const QColor before=current_.color;
        auto*picker=new QColorDialog(before,this);colorPicker_=picker;
        picker->setAttribute(Qt::WA_DeleteOnClose);
        picker->setWindowTitle(QStringLiteral("选择玻璃颜色"));
        picker->setOption(QColorDialog::ShowAlphaChannel,false);
        picker->setOption(QColorDialog::DontUseNativeDialog,true);
        picker->setObjectName(QStringLiteral("appearanceColorPicker"));
        connect(picker,&QColorDialog::currentColorChanged,this,[this](const QColor&color){
            if(closing_||!color.isValid())return;
            current_.color=QColor(color.red(),color.green(),color.blue());syncControls();schedulePreview();
        });
        connect(picker,&QColorDialog::rejected,this,[this,before]{
            if(closing_)return;current_.color=before;syncControls();schedulePreview();
        });
        picker->open();
    }
};
