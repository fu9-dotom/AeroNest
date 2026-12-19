#include "MemoController.hpp"
#include "MemoRules.hpp"
#include "CardName.h"
#include <QUuid>
#include <QTimer>
#include <algorithm>
#include <limits>
namespace memo {namespace {
Card* card(Snapshot&s,const Id&id){for(auto&c:s.cards)if(c.id==id)return &c;return nullptr;}
Task* task(Snapshot&s,const Id&id){for(auto&t:s.tasks)if(t.id==id)return &t;return nullptr;}
Outcome absent(){return failure(ErrorCode::Stale,QStringLiteral("记录已改变或已删除，请查看最新内容。"));}
bool samePose(const Pose&a,const Pose&b){return a.anchorDip==b.anchorDip&&a.expandedSizeDip==b.expandedSizeDip&&a.collapsed==b.collapsed&&a.scroll==b.scroll&&a.screenName==b.screenName;}
bool sameStyle(const Style&a,const Style&b){return a.color==b.color&&a.fontSize==b.fontSize&&a.transparency==b.transparency;}
}
MemoController::MemoController(QString config,std::function<QDateTime()> clock,QObject*p):QObject(p),path_(pathForConfig(config)),clock_(std::move(clock)){
 worker_=new QObject;worker_->moveToThread(&thread_);connect(&thread_,&QThread::finished,worker_,&QObject::deleteLater);thread_.start();
}
MemoController::~MemoController(){stopping_=true;notificationsPaused_=true;queue_.clear();thread_.quit();thread_.wait();}
void MemoController::load(Done done){if(writing()||stopping_){QTimer::singleShot(0,this,[done]{if(done)done(failure(ErrorCode::Busy,QStringLiteral("备忘录正在保存，请稍后重试。")));});return;}loading_=true;auto seq=active_=++serial_;
 QMetaObject::invokeMethod(worker_,[this,path=path_,seq,done]{auto out=memo::load(path);QMetaObject::invokeMethod(this,[this,seq,done,out=std::move(out)]()mutable{
 if(seq!=active_)return;loading_=false;loaded_=true;status_=out.status;readOnly_=!out.status.ok();if(out.status.ok()){state_=std::move(out.value);token_=out.token;lastWriteError_={};}finish(done,status_,out.status.ok());},Qt::QueuedConnection);},Qt::QueuedConnection);
}
void MemoController::enqueue(Mutate fn,Done done,QString key,bool internal){if(!ready()||(!internal&&editingPaused_)){auto result=!ready()?status_:failure(ErrorCode::Closing,QStringLiteral("正在退出，暂缓新的备忘录操作。"));if(result.ok())result=failure(ErrorCode::ReadOnly,QStringLiteral("备忘录暂不可写，请检查文件状态。"));QTimer::singleShot(0,this,[done,result]{if(done)done(result);});return;}
 if(!key.isEmpty())for(auto it=queue_.rbegin();it!=queue_.rend();++it)if(!it->barrier&&it->key==key){auto previous=std::move(it->done);it->mutate=std::move(fn);it->done=[previous,done](Outcome o){if(previous)previous(o);if(done)done(o);};schedulePump();return;}
 queue_.push_back({std::move(fn),std::move(done),std::move(key),false});schedulePump();
}
void MemoController::schedulePump(){if(pumpScheduled_||stopping_)return;pumpScheduled_=true;QTimer::singleShot(0,this,[this]{pumpScheduled_=false;pump();});}
void MemoController::finish(Done done,Outcome out,bool changed){auto observer=changed_;QPointer<MemoController> alive(this);if(changed&&observer)observer();if(!alive)return;if(done)done(out);if(alive)schedulePump();}
void MemoController::pump(){if(writing_||loading_||queue_.empty()||stopping_)return;auto command=std::move(queue_.front());queue_.pop_front();if(command.barrier){finish(command.done,lastWriteError_,false);return;}
 if(!ready()){finish(command.done,status_.ok()?failure(ErrorCode::ReadOnly,QStringLiteral("备忘录已进入只读状态。")):status_,false);return;}
 Snapshot next=state_;bool changed=true;Outcome check;try{check=command.mutate(next,changed);}catch(...){check=failure(ErrorCode::Invalid,QStringLiteral("备忘录操作失败。"));}
 if(!check.ok()||!changed){finish(command.done,check,false);return;}if(state_.revision==std::numeric_limits<quint64>::max()){finish(command.done,failure(ErrorCode::Invalid,QStringLiteral("备忘录版本达到上限。")),false);return;}
 next.revision=state_.revision+1;check=validate(next);if(!check.ok()){finish(command.done,check,false);return;}writing_=true;auto seq=active_=++serial_;
 QMetaObject::invokeMethod(worker_,[this,path=path_,next,expected=token_,seq,done=command.done]{auto out=save(path,next,expected);QMetaObject::invokeMethod(this,[this,next,out,seq,done]()mutable{
 if(seq!=active_)return;writing_=false;status_=out.status;if(out.status.ok()){state_=std::move(next);token_=out.token;lastWriteError_={};}
 else{lastWriteError_=out.status;if(out.status.code==ErrorCode::Stale||out.status.code==ErrorCode::ReadOnly)readOnly_=true;}
 finish(done,out.status,out.status.ok());},Qt::QueuedConnection);},Qt::QueuedConnection);
}
void MemoController::createCard(Card c,int native,Done done){enqueue([c,native](Snapshot&s,bool&)->Outcome{auto allowed=admitCard(s,native,0);if(!allowed.ok())return allowed;if(card(s,c.id))return absent();s.cards.push_back(c);return {};},std::move(done));}
void MemoController::renameCard(Id id,QString raw,Done done){enqueue([id,raw](Snapshot&s,bool&changed)->Outcome{auto*c=card(s,id);if(!c)return absent();QString name,error;if(!card_name::normalize(raw,&name,&error))return failure(ErrorCode::Invalid,error);changed=c->name!=name;c->name=name;return {};},std::move(done));}
void MemoController::removeCard(Id id,quint64 expected,Done done){enqueue([id,expected](Snapshot&s,bool&)->Outcome{if(s.revision!=expected||!card(s,id))return absent();s.cards.erase(std::remove_if(s.cards.begin(),s.cards.end(),[&](const Card&c){return c.id==id;}),s.cards.end());s.tasks.erase(std::remove_if(s.tasks.begin(),s.tasks.end(),[&](const Task&t){return t.cardId==id;}),s.tasks.end());return {};},std::move(done));}
void MemoController::saveTask(Id cid,std::optional<Id> id,quint64 expected,Draft d,bool confirmed,Done done){auto now=clock_();enqueue([cid,id,expected,d,confirmed,now](Snapshot&s,bool&changed)->Outcome{
 if(!card(s,cid))return absent();Task next;std::optional<Task> old;
 if(id){auto*t=task(s,*id);if(!t||t->cardId!=cid||t->version!=expected)return absent();old=*t;next=*t;
  if(d.title.trimmed()==t->title&&d.note==t->note&&d.zoneId==t->zoneId&&d.dueAtUtc==t->dueAtUtc&&d.kind==t->reminder.kind&&d.leadMinutes==t->reminder.leadMinutes&&d.atUtc==t->reminder.atUtc){changed=false;return {};}
 }else{if(s.tasks.size()>=MaxTasks)return failure(ErrorCode::Limit,QStringLiteral("最多保存512条任务。"));if(expected)return absent();next.id="task-"+QUuid::createUuid().toString(QUuid::WithoutBraces);next.cardId=cid;next.createdAtUtc=now;}
 next.title=d.title;next.note=d.note;next.zoneId=d.zoneId;next.dueAtUtc=d.dueAtUtc;next.reminder.kind=d.kind;next.reminder.leadMinutes=d.leadMinutes;next.reminder.atUtc=d.atUtc;auto result=applyTaskEdit(next,old,now,confirmed);if(!result.ok())return result;if(id)*task(s,*id)=next;else s.tasks.push_back(next);return {};},std::move(done));}
void MemoController::setDone(Id id,quint64 version,bool value,Done done){auto now=clock_();enqueue([id,version,value,now](Snapshot&s,bool&changed)->Outcome{auto*t=task(s,id);if(!t||t->version!=version)return absent();if(t->done==value){changed=false;return {};}if(t->version==std::numeric_limits<quint64>::max())return failure(ErrorCode::Invalid,QStringLiteral("任务版本达到上限。"));++t->version;t->done=value;t->completedAtUtc=value?std::optional<QDateTime>(now):std::nullopt;t->updatedAtUtc=now;if(value)t->reminder.unread=false;return {};},std::move(done));}
void MemoController::removeTask(Id id,quint64 version,Done done){enqueue([id,version](Snapshot&s,bool&)->Outcome{auto*t=task(s,id);if(!t||t->version!=version)return absent();s.tasks.erase(std::remove_if(s.tasks.begin(),s.tasks.end(),[&](const Task&v){return v.id==id;}),s.tasks.end());return {};},std::move(done));}
void MemoController::markRead(Id id,Done done){enqueue([id](Snapshot&s,bool&changed)->Outcome{auto*t=task(s,id);if(!t)return absent();changed=t->reminder.unread;t->reminder.unread=false;return {};},std::move(done));}
void MemoController::savePose(Id id,Pose pose,Done done){enqueue([id,pose](Snapshot&s,bool&changed)->Outcome{auto*c=card(s,id);if(!c)return absent();changed=!samePose(c->pose,pose);c->pose=pose;return {};},std::move(done),"pose:"+id);}
void MemoController::savePinned(Id id,bool value,Done done){enqueue([id,value](Snapshot&s,bool&changed)->Outcome{auto*c=card(s,id);if(!c)return absent();changed=c->pinned!=value;c->pinned=value;return {};},std::move(done),"pin:"+id);}
void MemoController::saveStyle(Id id,Style style,bool all,Done done){enqueue([id,style,all](Snapshot&s,bool&changed)->Outcome{if(!card(s,id))return absent();changed=false;for(auto&c:s.cards)if(all||c.id==id){changed|=!sameStyle(c.style,style);c.style=style;}return {};},std::move(done));}
void MemoController::checkReminders(QObject*context,std::function<void(Notice)>deliver,Done completion){if(!ready()||checking_||notificationsPaused_){if(completion)completion(!ready()?status_:Outcome{});return;}const auto now=clock_();if(due(state_,now).isEmpty()){if(completion)completion({});return;}checking_=true;auto claimed=std::make_shared<QVector<Ticket>>();QPointer<QObject> target(context);
 enqueue([this,claimed](Snapshot&s,bool&changed)->Outcome{if(notificationsPaused_){changed=false;return {};}*claimed=due(s,clock_());changed=!claimed->isEmpty();for(auto&ticket:*claimed)if(auto*t=task(s,ticket.taskId)){t->reminder.submittedRevision=ticket.reminderRevision;t->reminder.unread=true;}return {};},[this,target,claimed,deliver,completion](Outcome result){
 checking_=false;QPointer<MemoController>self(this);if(target&&completion)completion(result);if(!self||!result.ok()||notificationsPaused_||!target)return;Notice n;for(auto&ticket:*claimed){auto*t=task(state_,ticket.taskId);if(t&&!t->done&&t->reminder.revision==ticket.reminderRevision&&t->reminder.unread)n.tickets.push_back(ticket);}if(n.tickets.isEmpty())return;n.title=QStringLiteral("备忘录提醒 · %1项").arg(n.tickets.size());QStringList names;for(auto ticket:n.tickets){if(auto*t=task(state_,ticket.taskId))names<<t->title;if(names.size()==3)break;}n.body=names.join(QStringLiteral("\n"));if(n.tickets.size()>3)n.body+=QStringLiteral("\n还有%1项待查看").arg(n.tickets.size()-3);if(deliver)deliver(std::move(n));},QString{},true);
}
void MemoController::flush(Done done){queue_.push_back({{},std::move(done),{},true});schedulePump();}
}
