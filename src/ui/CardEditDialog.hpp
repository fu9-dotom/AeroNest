#pragma once

#include "CardName.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QVBoxLayout>
#include <functional>
#include <limits>
#include <utility>
#include "MemoTypes.hpp"
#include <QMessageBox>
#include <QPointer>
#include <QStandardItemModel>
#include <vector>

class CardEditDialog final : public QDialog {
public:
    enum class Mode { Create, Rename };
    using Submit=std::function<bool(QString kind,QString rawName,QString* error)>;
    using AsyncSubmit=std::function<void(QString,QString,memo::Done)>;

    CardEditDialog(Mode mode,QString kind,QString initialRawName,Submit submit,QWidget* parent=nullptr)
        : QDialog(parent),kind_(std::move(kind)),submit_(std::move(submit)) {
        const bool create=mode==Mode::Create;
        setWindowTitle(create?QStringLiteral("新建卡片"):QStringLiteral("重命名卡片"));
        setWindowModality(Qt::WindowModal);
        setMinimumWidth(340);
        auto* outer=new QVBoxLayout(this);
        auto* fields=new QFormLayout;
        outer->addLayout(fields);
        if(create){
            kinds_=new QComboBox(this);
            kinds_->addItem(QStringLiteral("快捷方式"),QStringLiteral("grid"));
            kinds_->addItem(QStringLiteral("文件"),QStringLiteral("files"));
            kinds_->setCurrentIndex(kind_==QStringLiteral("files")?1:0);
            fields->addRow(QStringLiteral("类型："),kinds_);
        }
        name_=new QLineEdit(this);
        // The shared validator must see the whole input, including leading
        // whitespace and an invalid suffix. Do not truncate before validation.
        name_->setMaxLength(std::numeric_limits<int>::max());
        name_->setText(create?kinds_->currentText():initialRawName);
        if(create){
            connect(name_,&QLineEdit::textEdited,this,[this]{suggestName_=false;});
            connect(kinds_,&QComboBox::currentTextChanged,this,[this](const QString& suggestion){
                if(suggestName_){name_->setText(suggestion);name_->selectAll();}
            });
        }
        fields->addRow(QStringLiteral("名称："),name_);
        error_=new QLabel(this);
        error_->setObjectName(QStringLiteral("cardEditError"));
        error_->setTextFormat(Qt::PlainText);
        error_->setWordWrap(true);
        error_->hide();
        outer->addWidget(error_);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
        auto* confirm=buttons->button(QDialogButtonBox::Ok);confirm_=confirm;
        confirm->setText(create?QStringLiteral("新建"):QStringLiteral("保存"));
        confirm->setDefault(true);
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        outer->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,this,&CardEditDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,this,&CardEditDialog::reject);
        name_->setFocus();
        name_->selectAll();
    }

    CardEditDialog(Mode mode,QString kind,QString raw,AsyncSubmit submit,QWidget* parent=nullptr)
      :CardEditDialog(mode,kind,raw,Submit{},parent){
        async_=std::move(submit);
        if(kinds_){kinds_->addItem(QStringLiteral("备忘录"),QStringLiteral("memo"));kinds_->setCurrentIndex(kinds_->findData(kind));}
        initialRaw_=name_->text();initialKind_=currentKind();
    }
    void setPageMode(){
        setWindowTitle(QStringLiteral("新建标签页"));
        if(kinds_){
            const int i=kinds_->findData(QStringLiteral("memo"));
            if(i>=0)kinds_->removeItem(i);
        }
    }
    void setKindsAvailability(bool nativeAllowed,bool memoAllowed){if(!kinds_)return;auto*m=qobject_cast<QStandardItemModel*>(kinds_->model());if(!m)return;for(int i=0;i<kinds_->count();++i)m->item(i)->setEnabled(kinds_->itemData(i).toString()==u"memo"?memoAllowed:nativeAllowed);confirm_->setEnabled(!submitting_&&(currentKind()==u"memo"?memoAllowed:nativeAllowed));}
    void resolveClose(std::function<void(bool)> cb){
        if(submitting_){waiters_.push_back(std::move(cb));return;}
        if(!async_||currentKind()!=u"memo"||(initialRaw_==name_->text()&&initialKind_==currentKind())){cb(true);return;}
        const auto answer=QMessageBox::question(this,QStringLiteral("未保存的卡片"),QStringLiteral("保存卡片修改吗？"),QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
        if(answer==QMessageBox::Discard){allowClose_=true;cb(true);}else if(answer==QMessageBox::Save){waiters_.push_back(std::move(cb));accept();if(!submitting_&&!waiters_.empty()){auto wait=std::move(waiters_);for(auto&f:wait)f(result()==QDialog::Accepted);}}else cb(false);
    }

    void accept() override {
        if(submitting_||result()==QDialog::Accepted)return;
        const auto raw=name_->text();
        QString error;
        if(!card_name::normalize(raw,nullptr,&error)){
            showError(error);
            return;
        }
        const auto kind=kinds_?kinds_->currentData().toString():kind_;
        if(async_){submitting_=true;confirm_->setEnabled(false);name_->setEnabled(false);if(kinds_)kinds_->setEnabled(false);QPointer<CardEditDialog>self=this;
            async_(kind,raw,[self](memo::Outcome out){if(!self)return;self->submitting_=false;self->confirm_->setEnabled(true);self->name_->setEnabled(true);if(self->kinds_)self->kinds_->setEnabled(true);if(out.ok()){self->initialRaw_=self->name_->text();self->initialKind_=self->currentKind();self->QDialog::accept();}else self->showError(out.message);auto wait=std::move(self->waiters_);for(auto&f:wait)f(out.ok());});return;}
        bool committed=false;
        {
            QScopedValueRollback<bool> inSubmit(submitting_,true);
            try {committed=submit_&&submit_(kind,raw,&error);}
            catch(...){error.clear();}
        }
        if(!committed){
            showError(error.isEmpty()?QStringLiteral("未能保存卡片，请重试。"):error);
            return;
        }
        QDialog::accept();
    }

    void reject() override {
        if(allowClose_){QDialog::reject();return;}if(submitting_)return;
        QPointer<CardEditDialog>self=this;resolveClose([self](bool yes){if(self&&yes)self->QDialog::reject();});
    }

private:
    void showError(const QString& message) {
        error_->setText(message);
        error_->show();
        name_->setFocus(Qt::OtherFocusReason);
    }

    QString kind_;
    QString currentKind()const{return kinds_?kinds_->currentData().toString():kind_;}
    AsyncSubmit async_;QPushButton*confirm_=nullptr;QString initialRaw_,initialKind_;bool allowClose_=false;std::vector<std::function<void(bool)>>waiters_;
    Submit submit_;
    QComboBox* kinds_=nullptr;
    QLineEdit* name_=nullptr;
    QLabel* error_=nullptr;
    bool submitting_=false;
    bool suggestName_=true;
};
