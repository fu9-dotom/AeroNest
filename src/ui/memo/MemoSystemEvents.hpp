#pragma once
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <functional>
namespace memo {
class SystemEvents final:public QAbstractNativeEventFilter {
 std::function<void()>changed_,resumed_;
public:
 explicit SystemEvents(std::function<void()> f,std::function<void()> resumed={}):
  changed_(std::move(f)),resumed_(std::move(resumed)){
  QCoreApplication::instance()->installNativeEventFilter(this);
 }
 ~SystemEvents(){QCoreApplication::instance()->removeNativeEventFilter(this);}
 bool nativeEventFilter(const QByteArray&,void* message,qintptr*)override{
  const auto* m=static_cast<const MSG*>(message);
  if(!m)return false;
  if(m->message==WM_POWERBROADCAST&&resumed_&&
     (m->wParam==PBT_APMRESUMEAUTOMATIC||m->wParam==PBT_APMRESUMESUSPEND||
      m->wParam==PBT_APMRESUMECRITICAL))resumed_();
  if(m->message==WM_TIMECHANGE||m->message==WM_POWERBROADCAST||m->message==WM_SETTINGCHANGE)
   if(changed_)changed_();
  return false;
 }
};
}
