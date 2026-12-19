#pragma once
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <functional>
namespace memo {
class SystemEvents final:public QAbstractNativeEventFilter {
 std::function<void()>changed_;
public:
 explicit SystemEvents(std::function<void()>f):changed_(std::move(f)){QCoreApplication::instance()->installNativeEventFilter(this);}
 ~SystemEvents(){QCoreApplication::instance()->removeNativeEventFilter(this);}
 bool nativeEventFilter(const QByteArray&,void*message,qintptr*)override{auto*m=static_cast<MSG*>(message);if(m->message==WM_TIMECHANGE||m->message==WM_POWERBROADCAST||m->message==WM_SETTINGCHANGE)if(changed_)changed_();return false;}
};
}
