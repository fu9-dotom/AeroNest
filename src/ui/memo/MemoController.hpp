#pragma once
#include "MemoStore.hpp"
#include <QObject>
#include <QThread>
#include <QPointer>
#include <deque>
namespace memo {
class MemoController final:public QObject {
public:
 MemoController(QString config,std::function<QDateTime()> clock,QObject* parent=nullptr);
 ~MemoController()override;
 const Snapshot& state()const{return state_;}bool ready()const{return loaded_&&!readOnly_&&!stopping_;}
 bool loaded()const{return loaded_;}
 bool writing()const{return writing_||loading_||!queue_.empty()||pumpScheduled_;}Outcome status()const{return status_;}
 void load(Done);void createCard(Card,int,Done);void renameCard(Id,QString,Done);void removeCard(Id,quint64,Done);
 void saveTask(Id,std::optional<Id>,quint64,Draft,bool,Done);void setDone(Id,quint64,bool,Done);void removeTask(Id,quint64,Done);void markRead(Id,Done);
 void savePose(Id,Pose,Done);void savePinned(Id,bool,Done);void saveStyle(Id,Style,bool,Done);void setChanged(std::function<void()> f){changed_=std::move(f);}
 void checkReminders(QObject*,std::function<void(Notice)>,Done completion={});void setNotificationsPaused(bool v){notificationsPaused_=v;}
 bool notificationsPaused()const{return notificationsPaused_;}void setEditingPaused(bool v){editingPaused_=v;}
 void flush(Done);void discardWriteError(){lastWriteError_={};}
private:
 using Mutate=std::function<Outcome(Snapshot&,bool&)>;
 struct Command{Mutate mutate;Done done;QString key;bool barrier=false;};
 QString path_;std::function<QDateTime()>clock_;QThread thread_;QObject*worker_=nullptr;
 Snapshot state_;DiskToken token_;Outcome status_,lastWriteError_;std::deque<Command>queue_;
 bool loaded_=false,readOnly_=false,loading_=false,writing_=false,pumpScheduled_=false,stopping_=false,editingPaused_=false,notificationsPaused_=false,checking_=false;
 quint64 serial_=0,active_=0;std::function<void()>changed_;
 void enqueue(Mutate,Done,QString key={},bool internal=false);void schedulePump();void pump();void finish(Done,Outcome,bool);
};
}
