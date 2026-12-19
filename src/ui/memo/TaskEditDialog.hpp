#pragma once
#include "MemoRules.hpp"
#include "ElaDialogHost.hpp"
#include <QBoxLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <vector>
namespace memo {
using SaveTask=std::function<void(Draft,bool,Done)>;
class TaskEditDialog final:public aero_ela::Dialog {
public:
 TaskEditDialog(Draft,SaveTask,QWidget* parent=nullptr,std::function<QTimeZone()>zone=[]{return QTimeZone::systemTimeZone();});
 bool dirty()const;void resolveClose(std::function<void(bool)>);void reject()override;
protected:
 void resizeEvent(QResizeEvent*)override;
private:
 SaveTask save_;QLineEdit*title_;QPlainTextEdit*note_;QCheckBox*hasDue_;QDateTimeEdit*due_,*at_;QComboBox*kind_,*dueChoice_,*atChoice_;QSpinBox*lead_;QPushButton*submit_;QLabel*error_;
 QWidget*dueFields_=nullptr,*leadFields_=nullptr,*atFields_=nullptr;
 QBoxLayout*columns_=nullptr;QWidget*timePanel_=nullptr;
 std::function<QTimeZone()>zone_;
 QByteArray initial_;bool pending_=false,allowClose_=false;std::vector<std::function<void(bool)>> waiters_;
 QByteArray signature()const;void submit(bool confirmed=false);void finish(Outcome);void enabled();
};
}
