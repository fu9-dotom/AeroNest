#include "ReminderScheduler.hpp"
#include "MemoRules.hpp"
#include <algorithm>
namespace memo {
ReminderScheduler::ReminderScheduler(MemoController&c,std::function<QDateTime()>clock,std::function<void(Notice)>deliver,QObject*p):QObject(p),controller_(c),clock_(std::move(clock)),deliver_(std::move(deliver)){backoffClock_.start();timer_.setSingleShot(true);connect(&timer_,&QTimer::timeout,this,[this]{reconcile();});}
void ReminderScheduler::start(){running_=true;reconcile();}
void ReminderScheduler::stop(){running_=false;timer_.stop();}
void ReminderScheduler::reconcile(){if(!running_)return;if(!checking_&&backoffClock_.elapsed()>=retryAfter_&&controller_.ready()&&!controller_.notificationsPaused()){checking_=true;controller_.checkReminders(this,[this](Notice n){if(running_&&!controller_.notificationsPaused()&&deliver_)deliver_(std::move(n));},[this](Outcome o){checking_=false;if(!running_)return;if(!o.ok()){bool first=failures_==0;failures_=std::min(5,failures_+1);retryAfter_=backoffClock_.elapsed()+std::min(30000,1000<<failures_);if(first&&error_)error_(o);}else{failures_=0;retryAfter_=0;}arm();});}arm();}
void ReminderScheduler::arm(){timer_.stop();if(!running_||!controller_.ready()||controller_.notificationsPaused())return;auto now=clock_();qint64 delay=30000;bool active=false;for(auto&t:controller_.state().tasks){auto at=effectiveAt(t);if(t.done||!at||t.reminder.submittedRevision>=t.reminder.revision)continue;active=true;delay=std::min(delay,std::max<qint64>(1000,now.msecsTo(*at)));}if(active){delay=std::max(delay,retryAfter_-backoffClock_.elapsed());timer_.start(int(std::clamp<qint64>(delay,1000,30000)));}}
}
