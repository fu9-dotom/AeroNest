#include "TaskEditDialog.hpp"
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaComboBox.h>
#include <ElaCheckBox.h>
#include <ElaSpinBox.h>
#include <QResizeEvent>
#include <QFrame>
#include <QScrollArea>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QPointer>
#include <QDataStream>
#include <limits>
namespace memo {
TaskEditDialog::TaskEditDialog(Draft d,SaveTask save,QWidget*p,std::function<QTimeZone()>zone):aero_ela::Dialog(p),save_(std::move(save)),zone_(std::move(zone)){
 const auto openedZone=zone_();zone_=[openedZone]{return openedZone;};
 setObjectName("taskEditDialog");setWindowTitle(QStringLiteral("编辑任务"));setAttribute(Qt::WA_DeleteOnClose,false);
 auto root=new QVBoxLayout(this);root->setContentsMargins(24,52,24,16);root->setSpacing(12);
 auto header=new QHBoxLayout;header->setContentsMargins(0,0,0,0);header->setSpacing(16);
 auto heading=aero_ela::label(QStringLiteral("编辑任务"),22,this,true);heading->setObjectName("taskHeading");aero_ela::role(heading,"heading");header->addWidget(heading);header->addStretch();
 auto zoneHint=aero_ela::label(QStringLiteral("当前时区：%1").arg(QString::fromUtf8(openedZone.id())),12,this);zoneHint->setObjectName("taskTimeZone");zoneHint->setTextFormat(Qt::PlainText);zoneHint->setWordWrap(false);zoneHint->setMinimumWidth(std::max(200,zoneHint->fontMetrics().horizontalAdvance(zoneHint->text())+2));zoneHint->setAlignment(Qt::AlignRight|Qt::AlignVCenter);aero_ela::role(zoneHint,"caption");header->addWidget(zoneHint);root->addLayout(header);
 auto scroll=new QScrollArea(this);scroll->setObjectName("taskFormScroll");scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);scroll->setFocusPolicy(Qt::NoFocus);scroll->setStyleSheet(QStringLiteral("QScrollArea {background:transparent;border:0;} QScrollArea > QWidget > QWidget {background:transparent;}"));
 auto content=new QWidget(scroll);content->setObjectName("taskFormContent");auto form=new QVBoxLayout(content);form->setContentsMargins(0,0,0,0);form->setSpacing(0);
 auto columns=new QWidget(content);columns->setObjectName("taskColumns");columns_=new QBoxLayout(QBoxLayout::LeftToRight,columns);columns_->setContentsMargins(0,0,0,0);columns_->setSpacing(16);form->addWidget(columns,1);
 auto section=[&](const QString&text,const char*name,int margin){auto frame=new QFrame(columns);frame->setObjectName(name);frame->setProperty("aeroRole","surface");frame->setStyleSheet(QStringLiteral("QFrame#%1 {background:#FFFFFF;border:1px solid #E5E5E5;border-radius:8px;}").arg(QString::fromLatin1(name)));auto box=new QVBoxLayout(frame);box->setContentsMargins(margin,margin,margin,margin);box->setSpacing(8);auto label=aero_ela::label(text,14,frame,true);aero_ela::role(label,"section");box->addWidget(label);columns_->addWidget(frame);return box;};
 auto field=[](QVBoxLayout*box,const QString&text,QWidget*control,const char*name,int stretch=0){auto label=aero_ela::label(text,12,control->parentWidget());label->setObjectName(name);label->setBuddy(control);aero_ela::role(label,"caption");box->addWidget(label);box->addWidget(control,stretch);};
 auto info=section(QStringLiteral("任务信息"),"taskInfoSection",16);
 title_=new ElaLineEdit(this);title_->setText(d.title);title_->setObjectName("taskTitle");title_->setMaxLength(std::numeric_limits<int>::max());title_->setPlaceholderText(QStringLiteral("给任务起一个清晰的标题"));field(info,QStringLiteral("任务标题"),title_,"taskTitleLabel");
 note_=new ElaPlainTextEdit(d.note,this);note_->setObjectName("taskNote");note_->setMinimumHeight(160);note_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);note_->setPlaceholderText(QStringLiteral("添加说明、待办细节或相关记录…"));field(info,QStringLiteral("备注"),note_,"taskNoteLabel",1);
 auto timing=section(QStringLiteral("时间与提醒"),"taskTimeSection",12);timePanel_=timing->parentWidget();timePanel_->setFixedWidth(240);timing->setSpacing(7);columns_->setStretch(0,1);columns_->setStretch(1,0);
 hasDue_=new ElaCheckBox(QStringLiteral("设置截止时间"),this);hasDue_->setObjectName("taskHasDue");hasDue_->setChecked(d.dueAtUtc.has_value());timing->addWidget(hasDue_);
 auto date=[this](const char*name,std::optional<QDateTime>utc){auto w=new QDateTimeEdit(this);w->setObjectName(name);w->setMinimumHeight(32);w->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);w->setTimeZone(QTimeZone::utc());w->setDisplayFormat("yyyy-MM-dd HH:mm");w->setCalendarPopup(true);w->setDateTimeRange(QDateTime({1900,1,1},{0,0},QTimeZone::utc()),QDateTime({9999,12,31},{23,59},QTimeZone::utc()));auto local=utc.value_or(QDateTime::currentDateTimeUtc().addSecs(3600)).toTimeZone(zone_());w->setDateTime(QDateTime(local.date(),local.time(),QTimeZone::utc()));return w;};
 auto choice=[this](const char*name){auto w=new ElaComboBox(this);w->setObjectName(name);w->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);w->setMinimumContentsLength(0);w->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);w->addItem(QStringLiteral("选择重复时刻偏移"),0);w->addItem(QStringLiteral("转换前 UTC 偏移"),1);w->addItem(QStringLiteral("转换后 UTC 偏移"),2);w->setItemData(0,QStringLiteral("请选择重复时刻的偏移"),Qt::ToolTipRole);w->setItemData(1,QStringLiteral("转换前的 UTC 偏移"),Qt::ToolTipRole);w->setItemData(2,QStringLiteral("转换后的 UTC 偏移"),Qt::ToolTipRole);w->hide();return w;};
 dueFields_=new QWidget(this);dueFields_->setObjectName("taskDueFields");auto dueBox=new QVBoxLayout(dueFields_);dueBox->setContentsMargins(0,0,0,0);dueBox->setSpacing(4);due_=date("taskDue",d.dueAtUtc);field(dueBox,QStringLiteral("截止时间"),due_,"taskDueLabel");dueChoice_=choice("taskDueOffset");dueBox->addWidget(dueChoice_);timing->addWidget(dueFields_);
 auto kindFields=new QWidget(this);auto kindBox=new QVBoxLayout(kindFields);kindBox->setContentsMargins(0,0,0,0);kindBox->setSpacing(4);kind_=new ElaComboBox(this);kind_->setObjectName("taskReminderKind");kind_->addItem(QStringLiteral("不提醒"),0);kind_->addItem(QStringLiteral("截止时提醒"),1);kind_->addItem(QStringLiteral("提前提醒"),2);kind_->addItem(QStringLiteral("指定时间提醒"),3);kind_->setCurrentIndex(int(d.kind));field(kindBox,QStringLiteral("提醒方式"),kind_,"taskReminderKindLabel");timing->addWidget(kindFields);
 leadFields_=new QWidget(this);leadFields_->setObjectName("taskLeadFields");auto leadBox=new QVBoxLayout(leadFields_);leadBox->setContentsMargins(0,0,0,0);leadBox->setSpacing(4);lead_=new ElaSpinBox(this);lead_->setObjectName("taskLeadMinutes");lead_->setRange(1,525600);lead_->setSuffix(QStringLiteral(" 分钟"));lead_->setValue(d.leadMinutes>0?d.leadMinutes:60);field(leadBox,QStringLiteral("提前分钟数"),lead_,"taskLeadLabel");timing->addWidget(leadFields_);
 atFields_=new QWidget(this);atFields_->setObjectName("taskAtFields");auto atBox=new QVBoxLayout(atFields_);atBox->setContentsMargins(0,0,0,0);atBox->setSpacing(4);at_=date("taskReminderAt",d.atUtc);field(atBox,QStringLiteral("提醒时间"),at_,"taskReminderAtLabel");atChoice_=choice("taskReminderOffset");atBox->addWidget(atChoice_);timing->addWidget(atFields_);timing->addStretch();scroll->setWidget(content);root->addWidget(scroll,1);
 auto footer=new QWidget(this);footer->setObjectName("taskFooter");auto footerLayout=new QVBoxLayout(footer);footerLayout->setContentsMargins(0,0,0,0);footerLayout->setSpacing(8);
 error_=aero_ela::label({},12,footer);error_->setObjectName("taskError");error_->setTextFormat(Qt::PlainText);error_->setWordWrap(true);error_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);aero_ela::role(error_,"error");footerLayout->addWidget(error_);auto buttons=new QHBoxLayout;buttons->setSpacing(12);buttons->addStretch();auto cancel=aero_ela::button(QStringLiteral("取消"),footer);cancel->setObjectName("taskCancel");cancel->setAutoDefault(true);buttons->addWidget(cancel);submit_=aero_ela::button(QStringLiteral("保存"),footer,true);submit_->setObjectName("taskSave");submit_->setAutoDefault(true);submit_->setDefault(true);aero_ela::role(submit_,"primary");buttons->addWidget(submit_);footerLayout->addLayout(buttons);root->addWidget(footer);
 connect(cancel,&QPushButton::clicked,this,&TaskEditDialog::reject);connect(submit_,&QPushButton::clicked,this,[this]{submit();});connect(hasDue_,&QCheckBox::toggled,this,[this]{enabled();});connect(kind_,&QComboBox::currentIndexChanged,this,[this]{enabled();});
 // A changed civil time requires a fresh explicit ambiguity choice.
 connect(due_,&QDateTimeEdit::dateTimeChanged,this,[this]{dueChoice_->setCurrentIndex(0);dueChoice_->hide();});connect(at_,&QDateTimeEdit::dateTimeChanged,this,[this]{atChoice_->setCurrentIndex(0);atChoice_->hide();});
 // Preserve an already selected UTC instant if its local representation is ambiguous.
 auto initChoice=[this](QComboBox*w,std::optional<QDateTime>utc){if(!utc)return;auto local=utc->toTimeZone(zone_());auto a=localToUtc(local.date(),local.time(),zone_(),LocalChoice::Before);auto b=localToUtc(local.date(),local.time(),zone_(),LocalChoice::After);if(a.ambiguous&&a.utc&&b.utc){w->setCurrentIndex(*a.utc==*utc?1:2);w->show();}};initChoice(dueChoice_,d.dueAtUtc);initChoice(atChoice_,d.atUtc);enabled();initial_=signature();aero_ela::setup(this,{760,520});setMinimumSize(std::min(520,width()),std::min(420,height()));
 // Ela includes auto-default icon buttons; start in the first field rather than
 // allowing an internal icon button to take the dialog default on first show.
 title_->setFocus(Qt::OtherFocusReason);
}
void TaskEditDialog::resizeEvent(QResizeEvent*event){
 aero_ela::Dialog::resizeEvent(event);
 if(!columns_||!timePanel_)return;
 const bool narrow=width()<700;
 columns_->setDirection(narrow?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
 timePanel_->setMinimumWidth(narrow?0:240);timePanel_->setMaximumWidth(narrow?QWIDGETSIZE_MAX:240);
}
QByteArray TaskEditDialog::signature()const{QByteArray a;QDataStream s(&a,QIODevice::WriteOnly);s<<title_->text()<<note_->toPlainText()<<hasDue_->isChecked()<<due_->dateTime()<<kind_->currentIndex()<<lead_->value()<<at_->dateTime()<<dueChoice_->currentIndex()<<atChoice_->currentIndex();return a;}
bool TaskEditDialog::dirty()const{return signature()!=initial_;}
void TaskEditDialog::enabled(){title_->setEnabled(!pending_);note_->setEnabled(!pending_);hasDue_->setEnabled(!pending_);kind_->setEnabled(!pending_);due_->setEnabled(!pending_&&hasDue_->isChecked());lead_->setEnabled(!pending_&&kind_->currentIndex()==2);at_->setEnabled(!pending_&&kind_->currentIndex()==3);dueChoice_->setEnabled(!pending_);atChoice_->setEnabled(!pending_);submit_->setEnabled(!pending_);dueFields_->setVisible(hasDue_->isChecked());leadFields_->setVisible(kind_->currentIndex()==2);atFields_->setVisible(kind_->currentIndex()==3);}
void TaskEditDialog::submit(bool confirmed){if(pending_)return;error_->clear();Draft d;d.title=title_->text();d.note=note_->toPlainText();d.zoneId=QString::fromUtf8(zone_().id());d.kind=ReminderKind(kind_->currentData().toInt());d.leadMinutes=d.kind==ReminderKind::BeforeDeadline?lead_->value():0;
 auto convert=[this](QDateTimeEdit*w,QComboBox*choice,std::optional<QDateTime>&out){auto r=localToUtc(w->date(),w->time(),zone_(),LocalChoice(choice->currentData().toInt()));choice->setVisible(r.ambiguous);if(!r.status.ok()){error_->setText(r.status.message);return false;}out=r.utc;return true;};
 if(hasDue_->isChecked()&&!convert(due_,dueChoice_,d.dueAtUtc))return;if(d.kind==ReminderKind::Absolute&&!convert(at_,atChoice_,d.atUtc))return;
 pending_=true;enabled();QPointer<TaskEditDialog> self=this;save_(d,confirmed,[self](Outcome o){if(!self)return;if(o.code==ErrorCode::NeedsPastConfirmation){self->pending_=false;self->enabled();self->error_->setText(o.message);if(QMessageBox::question(self,QStringLiteral("过去的提醒"),QStringLiteral("保存后将补提醒一次，继续保存吗？"),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)self->submit(true);else{auto wait=std::move(self->waiters_);for(auto&cb:wait)cb(false);}return;}self->finish(o);});
}
void TaskEditDialog::finish(Outcome o){pending_=false;enabled();auto wait=std::move(waiters_);if(o.ok()){initial_=signature();allowClose_=true;accept();}else error_->setText(o.message);for(auto&cb:wait)cb(o.ok());}
void TaskEditDialog::resolveClose(std::function<void(bool)> cb){if(pending_){waiters_.push_back(std::move(cb));return;}if(!dirty()){cb(true);return;}auto result=QMessageBox::question(this,QStringLiteral("未保存的任务"),QStringLiteral("保存当前任务修改吗？"),QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);if(result==QMessageBox::Discard){allowClose_=true;initial_=signature();cb(true);}else if(result==QMessageBox::Save){waiters_.push_back(std::move(cb));submit();if(!pending_&&!waiters_.empty()){auto wait=std::move(waiters_);for(auto&f:wait)f(false);}}else cb(false);}
void TaskEditDialog::reject(){if(allowClose_){QDialog::reject();return;}QPointer<TaskEditDialog>self=this;resolveClose([self](bool yes){if(self&&yes){self->allowClose_=true;self->QDialog::reject();}});}
}
