#include "Ledger.hpp"
#include <algorithm>
#include <utility>

namespace studio::rail {
namespace {
constexpr qint64 historyMs=300000;
constexpr qsizetype maxChats=256, maxRequests=512, maxTurns=4096;
bool opening(Kind k){return k==Kind::Submit||k==Kind::Begin||k==Kind::ActiveSnapshot;}
bool request(Kind k){return k==Kind::WaitApproval||k==Kind::WaitInput;}
int tier(State s,bool notify) {
    if(waiting(s))return 0;
    if(s==State::Hint)return 1;
    if(notify)return 2;
    if(s==State::Running)return 3;
    if(s==State::Submitted)return 4;
    if(s==State::Checking)return 5;
    return terminal(s)?6:7;
}
}

const Row* View::find(const Key& k) const {
    for(const auto& row:rows)if(row.key==k)return &row;
    return nullptr;
}
void Ledger::Record::unknown(qint64 when){
    row.state=State::Unknown;row.since.reset();started.reset();
    touched=when;requests.clear();notifyUntil=0;
}
void Ledger::Record::activity(){
    if(!requests.isEmpty()){updateRequests();return;}
    row.state=State::Running;row.since=started;
}
void Ledger::Record::updateRequests(){
    if(requests.isEmpty()){activity();return;}
    auto oldest=std::min_element(requests.cbegin(),requests.cend(),[](Request a,Request b){
        return a.since==b.since ? a.type<b.type : a.since<b.since;
    });
    row.state=oldest->type;row.since=oldest->since;
}
bool Ledger::Record::expire(qint64 now){
    const auto s=row.state;
    if(!terminal(s)&&s!=State::Unknown){
        const auto life=(s==State::Submitted)?30000:((s==State::Hint||s==State::Checking)?5000:600000);
        if(now-touched>=life)unknown(touched+life);
    }
    return (terminal(row.state)||row.state==State::Unknown) && now-touched>=historyMs;
}
void Ledger::prune(qint64 now){
    now_=std::max(now_,now);
    for(auto it=active_.begin();it!=active_.end();){
        if(!it->expire(now_)){++it;continue;}
        const auto& key=it->row.key;
        if(terminal(it->row.state)){
            auto& retired=key.source==Source::Owner?retired_:retiredHints_;
            retired[it.key()].insert(key.turn);
        }
        else dormant_.insert(it.key(),Dormant{key.source,key.turn,std::move(it->resolved)});
        it=active_.erase(it);
    }
}

bool Ledger::current(const Key& key) const{
    const auto it=active_.constFind(key.chat);
    return it!=active_.cend()&&it->row.key==key&&it->row.state!=State::Unknown;
}

bool Ledger::accepted(const Event& e) const{
    const auto it=active_.constFind(e.chat);
    return it!=active_.cend()&&it->lastEvent==e.seq&&it->row.state!=State::Unknown&&
           it->row.key==Key{e.source,e.chat,e.turn};
}
bool Ledger::hasLiveOwner() const{
    for(const auto& r:active_)
        if(r.row.key.source==Source::Owner&&r.row.state!=State::Unknown&&!terminal(r.row.state))return true;
    return false;
}
void Ledger::detachOwner(const QString& chat,qint64 now){
    prune(now);
    auto it=active_.find(chat);
    if(it!=active_.end() && it->row.key.source==Source::Owner &&
       !terminal(it->row.state)&&it->row.state!=State::Unknown)it->unknown(now_);
}

void Ledger::apply(const Event& e,quint64 epoch,qint64 now){
    if(epoch!=epoch_)return;
    auto& last=e.source==Source::Hook?hookSeq_:ownerSeq_;
    if(e.seq<=last)return;
    last=e.seq;
    if(e.source==Source::Hook && (request(e.kind)||e.kind==Kind::Resolved||
        e.kind==Kind::Done||e.kind==Kind::Failed||e.kind==Kind::ActiveSnapshot||
        e.kind==Kind::Finalizing||e.kind==Kind::Unavailable))return;
    prune(now);
    auto it=active_.find(e.chat);
    const bool owner=e.source==Source::Owner;
    if(it!=active_.end() && it->row.key.source==Source::Owner && !owner)return;
    // A provisional hint never owns the official ID, project, start time or result.
    // Rebuild the row from an independent owner event, not from a late resolution.
    const bool takeover=owner&&it!=active_.end()&&it->row.key.source==Source::Hook;
    const bool confirmed=takeover&&it->row.key.turn==e.turn&&
        (e.kind==Kind::Done||e.kind==Kind::Failed||e.kind==Kind::Interrupted);
    const bool silentResult=confirmed&&(terminal(it->row.state)||it->row.state==State::Unknown);
    if(it==active_.end() || it->row.key.turn!=e.turn || takeover){
        auto quiet=dormant_.find(e.chat);
        const bool asleep=quiet!=dormant_.end();
        const bool resume=asleep&&quiet->turn==e.turn&&quiet->source==e.source;
        if(asleep&&quiet->source==Source::Owner&&!owner)return;
        if(resume){
            if(e.kind==Kind::Resolved&&e.request!=u"flag"&&quiet->resolved.size()<maxRequests)
                quiet->resolved.insert(e.request);
            // A replayed submit, stop or terminal message cannot revive the pill.
            if(e.kind!=Kind::Begin&&e.kind!=Kind::ActiveSnapshot&&
               (!request(e.kind)||quiet->resolved.contains(e.request)))return;
        }
        if(!opening(e.kind) && !confirmed && !(owner&&request(e.kind)&&(it==active_.end()||takeover)))return;
        auto& retired=owner?retired_:retiredHints_;
        const auto history=retired.constFind(e.chat);
        if(history!=retired.cend() && (history->contains(e.turn)||history->size()>=maxTurns))return;
        if(!owner&&retired_.value(e.chat).contains(e.turn))return;
        if(it==active_.end() && active_.size()>=maxChats)return;
        if(!numbers_.value(e.project).contains(e.chat)&&allocated_>=maxChats*4)return;
        if(it!=active_.end()&&!takeover)retired[e.chat].insert(it->row.key.turn);
        auto& ord=numbers_[e.project];
        if(!ord.contains(e.chat)){ord.insert(e.chat,int(ord.size())+1);++allocated_;}
        Record record;
        if(asleep){
            if(resume)record.resolved=std::move(quiet->resolved);
            else if(quiet->source==e.source)retired[e.chat].insert(quiet->turn);
            dormant_.erase(quiet);
        }
        record.row.key={e.source,e.chat,e.turn};
        record.row.project=e.project;record.row.number=ord.value(e.chat);
        record.created=record.touched=now_;
        it=active_.insert(e.chat,std::move(record));
    }
    auto& r=it.value();
    auto& row=r.row;
    if(terminal(row.state))return;
    r.lastEvent=e.seq;
    if(e.kind==Kind::Submit)return; // a replay never moves the 30 s boundary
    if(e.kind==Kind::Unavailable){
        if(row.state!=State::Unknown)r.unknown(now_);
        return;
    }
    if(e.kind==Kind::Finalizing){
        // Roll up pending requests, but don't hide the pill before the
        // definitive turn result. A disconnect must still suppress replay.
        if(row.state==State::Unknown||row.state==State::Checking)return;
        r.requests.clear();row.state=State::Checking;row.since.reset();
        r.touched=now_;return;
    }
    if(e.kind==Kind::ActiveSnapshot){
        // A sampled active thread has no known start time. Preserve a known
        // one if we have it. Only aggregate flags are replaced; concrete
        // pending requests still need their own matching resolution.
        const auto sync=[&](const QString& id,bool on,State state){
            if(!on)r.requests.remove(id);
            else if(!r.requests.contains(id))r.requests.insert(id,{state,now_});
        };
        sync(QStringLiteral("flag"),e.approvalFlag,State::Approval);
        sync(QStringLiteral("inputFlag"),e.inputFlag,State::Input);
        if(r.requests.size()+r.resolved.size()>maxRequests){r.unknown(now_);return;}
        r.updateRequests();
    }else if(e.kind==Kind::Begin){
        if(!r.started)r.started=now_;
        r.activity();
    }else if(request(e.kind)){
        if(e.request.isEmpty()||r.resolved.contains(e.request)||r.requests.contains(e.request))return;
        if(r.requests.size()+r.resolved.size()>=maxRequests){r.unknown(now_);return;}
        r.requests.insert(e.request,{e.kind==Kind::WaitInput?State::Input:State::Approval,now_});
        r.updateRequests();
    }else if(e.kind==Kind::Resolved){
        const bool pending=r.requests.remove(e.request);
        // A resolution can arrive before its matching request. Concrete IDs
        // stay retired; the aggregate approval flag can rise again.
        if(e.request!=u"flag"&&!r.resolved.contains(e.request)){
            if(r.requests.size()+r.resolved.size()>=maxRequests){r.unknown(now_);return;}
            r.resolved.insert(e.request);
        }
        if(!pending)return;
        r.updateRequests();
    }else if(e.kind==Kind::StopCandidate || e.kind==Kind::AskSoon){
        if(!r.requests.isEmpty())return;
        const State state=e.kind==Kind::AskSoon?State::Hint:State::Checking;
        if(row.state==state)return;
        row.state=state;row.since.reset();
    }else{
        const bool caughtUp=silentResult||row.state==State::Unknown;
        row.state=e.kind==Kind::Done?State::Done:e.kind==Kind::Failed?State::Failed:State::Interrupted;
        row.since=now_; r.requests.clear();r.resolved.clear();
        // A result first discovered on reconnect belongs in recent tasks,
        // not in the four-second banner. Don't cancel another chat's banner.
        if(caughtUp){r.touched=now_;return;}
        silence();
        bool pending=false;
        for(const auto& other:std::as_const(active_))
            if(waiting(other.row.state)||other.row.state==State::Hint)pending=true;
        if(!pending)r.notifyUntil=now_+4000;
    }
    r.touched=now_;
}

void Ledger::silence(){for(auto& r:active_)r.notifyUntil=0;}
void Ledger::invalidate(quint64 next){
    if(next<=epoch_)return;
    epoch_=next;hookSeq_=ownerSeq_=0;
    for(auto& r:active_){
        r.notifyUntil=0;
        if(!terminal(r.row.state)&&r.row.state!=State::Unknown)r.unknown(now_);
    }
}
void Ledger::disconnectHook(const QString& chat,qint64 now){
    prune(now);
    for(auto& r:active_){
        if(r.row.key.source!=Source::Hook || (!chat.isEmpty()&&chat!=r.row.key.chat))continue;
        if(!terminal(r.row.state)&&r.row.state!=State::Unknown)r.unknown(now_);
    }
}
void Ledger::select(Key k){
    auto it=active_.find(k.chat);
    if(it!=active_.end() && it->row.key==k)it->chosen=++choice_;
}
void Ledger::clear(){*this=Ledger{};}

View Ledger::snapshot(qint64 now){
    prune(now);
    View v;v.nowMs=now_;
    QVector<const Record*> sorted;
    sorted.reserve(active_.size());
    for(const auto& r:std::as_const(active_))sorted.push_back(&r);
    const auto rank=[this](const Record* r){return tier(r->row.state,r->notifyUntil>now_);};
    std::sort(sorted.begin(),sorted.end(),[&](const Record* a,const Record* b){
        const int x=rank(a),y=rank(b);
        if(x!=y)return x<y;
        if(x==3 && a->chosen!=b->chosen)return a->chosen>b->chosen;
        auto order=[x](const Record* r){
            if(x==0)return -r->row.since.value_or(r->touched);
            if(x==1)return -r->touched;
            if(x==3)return r->started.value_or(r->created);
            return r->touched;
        };
        if(order(a)!=order(b))return order(a)>order(b);
        return a->row.key.chat<b->row.key.chat;
    });
    for(auto* r:std::as_const(sorted)){
        Row row=r->row;
        row.numbered=numbers_.value(row.project).size()>1;
        if(!v.primary&&rank(r)<6)v.primary=row.key;
        v.running+=int(row.state==State::Running);
        v.waiting+=int(waiting(row.state));
        v.done+=int(row.state==State::Done);
        v.rows.push_back(std::move(row));
    }
    return v;
}
} // namespace studio::rail
