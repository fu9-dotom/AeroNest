#include "MemoAppearanceDialog.hpp"
#include "CardAppearanceUi.hpp"
#include <QColorDialog>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPointer>
#include <QSignalBlocker>
namespace memo {
MemoAppearanceDialog::MemoAppearanceDialog(Id id,Style s,std::function<void(Style)>p,std::function<void(Style,bool,Done)>a,QWidget*parent)
 :aero_ela::Dialog(parent),style_(s),committed_(s),preview_(std::move(p)),apply_(std::move(a)) {
 setObjectName("memoAppearanceDialog");
 setProperty("memoId",id);
 auto* reset=aero_ela::button(QStringLiteral("恢复默认"),this);
 reset->setToolTip(QStringLiteral("恢复奶油便笺的纸色、透明度和字号"));
 reset->setObjectName("memoResetAppearance");
 auto* layout=card_appearance_ui::header(this,QStringLiteral("备忘录卡片"),reset);
 auto* sections=card_appearance_ui::sections(layout,"memoAppearanceSections");
 transparency_=card_appearance_ui::slider(sections,QStringLiteral("背景透明度"),
     "memoTransparency","transparencyValue","memoAppearanceTransparencySection",
     percent_,0,90,5,QStringLiteral("更厚实"),QStringLiteral("更清透"));
 font_=card_appearance_ui::slider(sections,QStringLiteral("任务字号"),
     "memoFontSize","fileFontSizeValue","memoAppearanceTypographySection",
     fontValue_,12,24,2,QStringLiteral("较小 12"),QStringLiteral("较大 24"));
 controls_={reset,transparency_,font_};

 auto* colors=card_appearance_ui::section(sections,"memoAppearanceColorSection");
 colors->addWidget(card_appearance_ui::label(colors->parentWidget(),QStringLiteral("纸张颜色"),"section",15,true));
 auto* swatches=new QHBoxLayout;
 const auto preset=[&](const QString& name,const char* object,const char* hex){
  const QColor c(QString::fromLatin1(hex));
  auto* button=new card_appearance_ui::Swatch(name,c,colors->parentWidget());
  button->setObjectName(object);
  button->setAccessibleName(QStringLiteral("纸张颜色：%1").arg(name));
  swatches->addWidget(button);
  controls_.push_back(button);
  connect(button,&QPushButton::clicked,this,[this,c]{style_.color=c;syncControls();preview();});
 };
 preset(QStringLiteral("奶油"),"memoPresetCream","#FFF3BF");
 preset(QStringLiteral("冰蓝"),"memoPresetIce","#C7E5FB");
 preset(QStringLiteral("雾白"),"memoPresetWhite","#EBEEF3");
 preset(QStringLiteral("浅紫"),"memoPresetViolet","#C7B8E8");
 preset(QStringLiteral("墨灰"),"memoPresetInk","#536275");
 colors->addLayout(swatches);
 color_=aero_ela::button(QString(),colors->parentWidget());
 color_->setObjectName("memoColor");
 colors->addWidget(color_);
 controls_.push_back(color_);

 error_=card_appearance_ui::errorLabel(layout);
 auto* buttons=new QHBoxLayout;
 save_=aero_ela::button(QStringLiteral("应用"),this,true);
 save_->setObjectName("memoApplyAppearance");
 saveAll_=aero_ela::button(QStringLiteral("应用到全部备忘录"),this);
 saveAll_->setObjectName("memoApplyAll");
 auto* close=aero_ela::button(QStringLiteral("关闭"),this);
 close->setObjectName("memoCloseAppearance");
 buttons->addWidget(close);buttons->addStretch();buttons->addWidget(saveAll_);buttons->addWidget(save_);
 layout->addLayout(buttons);
 controls_.push_back(save_);
 controls_.push_back(saveAll_);
 syncControls();
 connect(transparency_,&QSlider::valueChanged,this,[this]{preview();});connect(font_,&QSlider::valueChanged,this,[this]{preview();});
 connect(color_,&QPushButton::clicked,this,[this]{QPointer<MemoAppearanceDialog>self(this);const auto before=style_.color;auto c=QColorDialog::getColor(before,this,QStringLiteral("选择纸张颜色"),QColorDialog::DontUseNativeDialog);if(!self)return;if(c.isValid()){style_.color=c;syncControls();preview();}});
 connect(reset,&QPushButton::clicked,this,[this]{style_=Style{};syncControls();preview();});
 connect(save_,&QPushButton::clicked,this,[this]{applyStyle(false);});connect(saveAll_,&QPushButton::clicked,this,[this]{applyStyle(true);});connect(close,&QPushButton::clicked,this,&MemoAppearanceDialog::reject);
 aero_ela::setup(this,QSize(520,564));
}
void MemoAppearanceDialog::syncControls(){const QSignalBlocker a(transparency_),b(font_);transparency_->setValue(style_.transparency);font_->setValue(style_.fontSize);percent_->setText(QStringLiteral("%1%").arg(style_.transparency));fontValue_->setText(QString::number(style_.fontSize));color_->setText(QStringLiteral("自定义颜色  %1").arg(style_.color.name().toUpper()));card_appearance_ui::syncPresets(this,style_.color);}
void MemoAppearanceDialog::preview(){style_.transparency=transparency_->value();style_.fontSize=font_->value();syncControls();error_->clear();const auto callback=preview_;const auto settings=style_;if(callback)callback(settings);}
void MemoAppearanceDialog::applyStyle(bool all){
 if(pending_||!apply_)return;pending_=true;for(auto c:controls_)c->setEnabled(false);error_->clear();const auto submitted=style_;const auto callback=apply_;QPointer<MemoAppearanceDialog>self=this;
 callback(submitted,all,[self,submitted](Outcome o){if(!self)return;self->pending_=false;for(auto c:self->controls_)c->setEnabled(true);if(o.ok())self->committed_=submitted;else self->error_->setText(o.message);auto wait=std::move(self->waiters_);for(auto&cb:wait)cb(o.ok());});
}
void MemoAppearanceDialog::resolveClose(std::function<void(bool)>cb){if(pending_)waiters_.push_back(std::move(cb));else cb(true);}
void MemoAppearanceDialog::reject(){QPointer<MemoAppearanceDialog>self=this;resolveClose([self](bool yes){if(self&&yes){const auto settings=self->committed_;const auto callback=self->preview_;self->style_=settings;if(callback)callback(settings);if(!self)return;self->QDialog::reject();}});}
}
