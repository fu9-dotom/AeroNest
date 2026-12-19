#pragma once
#include "MemoController.hpp"
#include <QTimer>
#include <QElapsedTimer>
namespace memo {
class ReminderScheduler final:public QObject {
public:
 ReminderScheduler(MemoController&,std::function<QDateTime()>,std::function<void(Notice)>,QObject* parent=nullptr);
 void start();void reconcile();void stop();
 int remainingRetryMs()const{return timer_.remainingTime();}void setErrorHandler(Done f){error_=std::move(f);}
private:
 MemoController&controller_;std::function<QDateTime()>clock_;std::function<void(Notice)>deliver_;QTimer timer_;bool running_=false;
 Done error_;int failures_=0;qint64 retryAfter_=0;bool checking_=false;QElapsedTimer backoffClock_;
 void arm();
};
}
