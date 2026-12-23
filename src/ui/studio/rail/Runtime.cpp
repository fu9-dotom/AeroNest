#include "Runtime.hpp"
#include <utility>
#include <memory>
#include <QPointer>
#include <QDateTime>
#include <QThread>

namespace studio::rail {
Runtime::Runtime(QString name,Publish publish)
    :channel_(std::move(name)),publish_(std::move(publish)){
    clock_.start();
    update_.setSingleShot(true);
    connect(&update_,&QTimer::timeout,this,[this]{refresh();});
    feed_.current=[this](const Event& e){
        return ledger_.accepted(e);
    };
    feed_.chatLost=[this](const QString& chat){
        ledger_.disconnectHook(chat,clock_.elapsed());schedule();
    };
}
Runtime::~Runtime(){stop();}
void Runtime::stop(){
    configured_=suspended_=quiet_=local_=false;
    poller_.reset();selected_.reset();localStatus_=Signal::None;streams_.clear();
    update_.stop();feed_.stop();
    ledger_.clear();last_={};hookConnected_=false;
    ledger_.invalidate(++epoch_);
}
void Runtime::suspend(){
    if(!configured_||suspended_)return;
    suspended_=true;hookConnected_=false;
    poller_.reset();selected_.reset();localStatus_=Signal::None;streams_.clear();
    update_.stop();feed_.stop();
    const auto now=clock_.elapsed();
    ledger_.snapshot(now);ledger_.invalidate(++epoch_);
    last_=ledger_.snapshot(now);
    if(publish_)publish_(last_);
}
void Runtime::resume(){
    if(!configured_||!suspended_)return;
    suspended_=false;configure(true,!local_,local_);
    if(listening())refresh();
}
bool Runtime::quiet(bool value){
    if(value==quiet_)return false;
    quiet_=value;
    if(local_)return true;
    ledger_.silence();
    // A transition can be detected inside publish(). Replace the snapshot
    // in place before the window is allowed to repaint, without recursion.
    last_=ledger_.snapshot(clock_.elapsed());
    return true;
}
void Runtime::configure(bool enabled,bool consent,bool localProgress){
    // Exactly one source at a time: switching does not duplicate tasks or
    // implicitly enable local reads for a previously approved Hook client.
    if(!enabled||consent==localProgress){
        if(configured_||listening()||poller_||!last_.rows.isEmpty()){stop();if(publish_)publish_(last_);}
        return;
    }
    if(configured_&&local_!=localProgress){
        const bool asleep=suspended_;
        stop();suspended_=asleep;
        if(publish_)publish_(last_);
    }
    configured_=true;local_=localProgress;
    if(suspended_||listening()||poller_)return;
    if(local_){
        localStatus_=Signal::Searching;
        poller_=std::make_unique<ProgressPoller>([this,epoch=epoch_](ProgressBatch result){
            if(!local_||!configured_||suspended_||epoch!=epoch_)return;
            last_=std::move(result.view);
            localStatus_=!result.available?Signal::Unavailable:last_.rows.isEmpty()?Signal::Idle:Signal::Recent;
            preferLocal();
            update_.stop();
            if(last_.running||last_.waiting)update_.start(1000);
            if(publish_)publish_(last_);
        });
        return;
    }
    const quint64 generation=epoch_;
    feed_.start(channel_,[this,generation](Event e){
        if(generation!=epoch_)return;
        ledger_.apply(e,generation,clock_.elapsed());
        if(e.source==Source::Hook&&ledger_.accepted(e))hookConnected_=true;
        if(quiet_)ledger_.silence();
        schedule();
    },[this,generation]{
        if(generation!=epoch_)return;
        hookConnected_=false;ledger_.disconnectHook({},clock_.elapsed());schedule();
    });
}
std::function<bool(const OwnerChange&)> Runtime::ownerSink(){return sink(&Feed::acceptOwner);}
std::function<bool(const DesktopStatus&)> Runtime::desktopSink(){return sink(&Feed::acceptDesktop);}
template<class T> std::function<bool(const T&)> Runtime::sink(bool (Feed::*accept)(const T&)){
    const auto generation=epoch_;
    const bool enabled=listening()&&configured_&&!suspended_;
    return [self=QPointer<Runtime>(this),generation,enabled,accept,origin=thread()](const T& change){
        if(!enabled||origin!=QThread::currentThread()||!self||self->epoch_!=generation||
           !self->configured_||self->suspended_||!self->listening())return false;
        return (self->feed_.*accept)(change);
    };
}
CodexStream::Sink Runtime::streamSink(const StreamBinding& binding){
    const auto state=std::make_shared<CodexStream>(binding);
    const auto id=binding.localId;
    if(thread()!=QThread::currentThread()||!state->valid()||!listening()||!configured_||suspended_||
       (!streams_.contains(id)&&streams_.size()>=256)||!feed_.bindStream(id))
        return [](quint64,const QJsonObject&){return false;};
    // The producer now owns this ID. Do not display stale work during
    // the gap before its first frame, nor inherit another producer's requests.
    const auto now=clock_.elapsed();
    ledger_.disconnectHook(id,now);
    ledger_.detachOwner(id,now);
    schedule();
    const auto token=++streamSerial_;
    streams_.insert(id,token);
    return [self=QPointer<Runtime>(this),origin=thread(),generation=epoch_,token,id,state,
            navigable=binding.navigable](quint64 sequence,const QJsonObject& frame){
        if(origin!=QThread::currentThread()||!self||self->epoch_!=generation||
           !self->listening()||self->suspended_||!self->configured_||
           self->streams_.value(id)!=token)return false;
        // After a rebind, the ledger knows about retired turns that the new
        // parser has not seen. A rejected start must not replace its live turn.
        auto candidate=*state;
        const auto e=candidate.next(sequence,frame);
        const bool delivered=e&&self->feed_.acceptStream(*e,navigable);
        if(!e||delivered||candidate.detached())*state=std::move(candidate);
        // A close following turn/completed has no current turn and hence no
        // ledger event. It must still revoke navigation and free the slot.
        if(state->detached()&&self&&self->streams_.value(id)==token){
            self->streams_.remove(id);
            self->feed_.unbindStream(id);
            self->ledger_.detachOwner(id,self->clock_.elapsed());
            self->schedule();
        }
        return delivered;
    };
}
void Runtime::preferLocal(){
    if(!selected_)return;
    // Following a project tracks its specific conversation across turns.
    // Key::turn still protects input events; never fall back to the name.
    for(const auto& row:std::as_const(last_.rows)){
        if(row.key.source==Source::Local&&row.key.chat==selected_->chat){
            selected_=row.key;last_.primary=row.key;return;
        }
    }
    selected_.reset();
}
Runtime::Signal Runtime::signalQuality()const{
    if(suspended_||!configured_)return Signal::None;
    if(local_)return localStatus_;
    if(!listening())return Signal::None;
    auto level=hookConnected_?Signal::Hints:Signal::None;
    for(const auto& row:last_.rows){
        if(row.key.source!=Source::Owner||!ledger_.current(row.key))continue;
        if(!feed_.verifiedId(row.key.chat).isEmpty())return Signal::Located;
        if(streams_.contains(row.key.chat)||!terminal(row.state))level=Signal::Confirmed;
    }
    return level;
}
QString Runtime::verified(const Key& key)const{
    if(key.source!=Source::Owner||!listening()||!last_.find(key)||!ledger_.current(key))return {};
    return feed_.verifiedId(key.chat);
}
void Runtime::select(const Key& key){
    if(local_){
        if(!suspended_&&last_.find(key)){selected_=key;last_.primary=key;schedule();}
        return;
    }
    ledger_.select(key);schedule();
}
void Runtime::schedule(){
    if(!update_.isActive()||update_.remainingTime()>15)update_.start(15);
}
void Runtime::refresh(){
    if(local_){
        if(!poller_||suspended_)return;
        last_.nowMs=QDateTime::currentMSecsSinceEpoch();
        if(last_.running||last_.waiting)update_.start(1000);
        if(publish_)publish_(last_);
        return;
    }
    if(!listening())return;
    last_=ledger_.snapshot(clock_.elapsed());
    if(!last_.rows.isEmpty())update_.start(1000);
    if(publish_)publish_(last_);
}
} // namespace studio::rail
