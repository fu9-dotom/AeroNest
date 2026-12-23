#include "Feed.hpp"
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <utility>

namespace studio::rail {
QString Feed::defaultChannel(){return QString::fromLatin1(defaultPipe);}
Feed::Feed(){
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    server_.setMaxPendingConnections(8);
    connect(&server_,&QLocalServer::newConnection,this,[this]{
        while (auto* s=server_.nextPendingConnection()) {
            if(!receive_ || clients_.size()>=16){s->abort();s->deleteLater();continue;}
            attach(s);
        }
    });
}

bool Feed::start(QString name,std::function<void(Event)> receive,std::function<void()> lost) {
    stop();
    if (!receive || name.isEmpty() || !server_.listen(name)) return false;
    receive_=std::move(receive);lost_=std::move(lost);
    return true;
}
void Feed::stop(){
    receive_={}; lost_={};routes_.clear();observed_.clear();streamIds_.clear();
    const auto sockets=clients_.keys();
    clients_.clear();
    for(auto* s:sockets){
        s->disconnect(this);s->abort();s->deleteLater();
    }
    server_.close();
}
void Feed::attach(QLocalSocket* s){
    s->setReadBufferSize(2*maxFrame+2);
    clients_.insert(s,Client{});
    connect(s,&QLocalSocket::disconnected,this,[this,s]{
        auto removed=clients_.take(s).chats;
        s->deleteLater();
        if(removed.isEmpty() || !receive_)return;
        bool allGone=true;
        for(const auto& client:std::as_const(clients_)){
            for(auto it=client.chats.cbegin();it!=client.chats.cend();++it)
                if(removed.value(it.key())==it.value())removed.remove(it.key());
            if(!client.chats.isEmpty())allGone=false;
        }
        if(allGone){auto onLost=lost_; if(onLost)onLost(); return;}
        QPointer<Feed> alive(this);
        for(const auto& chat:removed.keys()){
            auto notify=chatLost;
            if(notify)notify(chat);
            if(!alive || !receive_)return;
        }
    });
    connect(s,&QLocalSocket::readyRead,this,[this,s]{drain(s);});
    if(s->bytesAvailable())drain(s);
}
void Feed::drain(QLocalSocket* s){
    for(int n=0;n<32;++n){
        auto it=clients_.find(s);
        if(it==clients_.end())return;
        if(!it->pending.contains('\n') && s->bytesAvailable()) it->pending+=s->readAll();
        const auto end=it->pending.indexOf('\n');
        if(end<0){
            if(it->pending.size()>maxFrame)s->abort();
            return;
        }
        if(end>maxFrame){s->abort();return;}
        auto line=it->pending.left(end);
        it->pending.remove(0,end+1);
        if(line.endsWith('\r'))line.chop(1);
        auto decoded=decode(line,Source::Hook);
        if(!decoded || decoded->seq<=it->seq)continue;
        if(!it->chats.contains(decoded->chat) && it->chats.size()>=256)continue;
        it->seq=decoded->seq;
        // A trusted producer was already bound, but its first frame may still be queued.
        if(streamIds_.contains(decoded->chat))continue;
        decoded->seq=++serial_;
        auto deliver=receive_;QPointer<Feed> alive(this);
        if(deliver)deliver(*decoded);
        if(!alive||!receive_||!clients_.contains(s))return;
        if(current&&!current(*decoded))continue;
        // Only connections still reporting this turn can keep its timer alive.
        for(auto& client:clients_){
            if(client.chats.value(decoded->chat)!=decoded->turn)client.chats.remove(decoded->chat);
        }
        clients_[s].chats.insert(decoded->chat,decoded->turn);
    }
    QTimer::singleShot(0,this,[this,p=QPointer<QLocalSocket>(s)]{if(p)drain(p);});
}

bool Feed::acceptOwner(const OwnerChange& m){
    if(!receive_ || streamIds_.contains(m.chat) || !m.verifiedLocalMain || !validId(m.localId) ||
       m.localId.compare(QStringLiteral("new"),Qt::CaseInsensitive)==0) return false;
    if(routes_.contains(m.chat)&&routes_.value(m.chat)!=m.localId)return false;
    QString kind,request;
    switch(m.what){
        case OwnerChange::Started:kind="begin";break;
        case OwnerChange::Completed:kind="done";break;
        case OwnerChange::Failed:kind="failed";break;
        case OwnerChange::Interrupted:kind="interrupted";break;
        case OwnerChange::FlagOn:kind="waitApproval";request="flag";break;
        case OwnerChange::FlagOff:kind="resolved";request="flag";break;
        case OwnerChange::Input:
        case OwnerChange::Approval:
        case OwnerChange::Resolved:
            if(!validId(m.request))return false;
            kind=m.what==OwnerChange::Input?"waitInput":m.what==OwnerChange::Approval?"waitApproval":"resolved";
            request="r_"+m.request;
            break;
        default:return false;
    }
    QJsonObject o{{"kind",kind},{"turn",m.turn},{"chat",m.chat},{"project",m.project},{"seq",qint64(++serial_)}};
    if(!request.isEmpty())o.insert("request",request);
    const auto event=decode(QJsonDocument(o).toJson(QJsonDocument::Compact),Source::Owner);
    if(!event)return false;
    return deliverOwner(*event,m.localId);
}

bool Feed::bindStream(const QString& id){
    if(!receive_||!current||(routes_.contains(id)&&routes_.value(id)!=id))return false;
    // One authoritative in-process producer per conversation. Rebinding
    // revokes both the old callback and any stale navigation permission.
    streamIds_.insert(id);routes_.remove(id);
    return true;
}
void Feed::unbindStream(const QString& id){
    if(streamIds_.remove(id))routes_.remove(id);
}
bool Feed::acceptStream(Event e,bool navigable){
    if(!receive_||!current||!streamIds_.contains(e.chat)||e.source!=Source::Owner)return false;
    e.seq=++serial_;
    return deliverOwner(e,navigable?e.chat:QString{});
}

bool Feed::deliverOwner(const Event& event,const QString& localId){
    if(!routes_.contains(event.chat)&&routes_.size()>=256)return false;
    auto deliver=receive_;QPointer<Feed> alive(this);deliver(event);
    if(!alive||!receive_)return false;
    if(event.kind==Kind::Unavailable){
        if(!current||!current(event))routes_.remove(event.chat);
        return true;
    }
    if(current&&!current(event))return false;
    if(localId.isEmpty()||event.kind==Kind::Finalizing)routes_.remove(event.chat);
    else routes_.insert(event.chat,localId);
    return true;
}

bool Feed::acceptDesktop(const DesktopStatus& s){
    if(!receive_||!current||streamIds_.contains(s.localId)||!s.verifiedLocalMain||!validId(s.localId)||!validId(s.turn)||
       s.localId.compare(QStringLiteral("new"),Qt::CaseInsensitive)==0||
       !validProjectAlias(s.project)||s.sample<=observed_.value(s.localId)||
       (!observed_.contains(s.localId)&&observed_.size()>=256)||
       (routes_.contains(s.localId)&&routes_.value(s.localId)!=s.localId))return false;
    Event e{Source::Owner,s.localId,s.turn,s.project,{},Kind::Unavailable,0};
    if(s.type==u"active"){
        if(s.turnStatus!=u"inProgress"||s.activeFlags.size()>2)return false;
        e.kind=Kind::ActiveSnapshot;
        for(const auto& flag:s.activeFlags){
            if(flag==u"waitingOnApproval"&&!e.approvalFlag)e.approvalFlag=true;
            else if(flag==u"waitingOnUserInput"&&!e.inputFlag)e.inputFlag=true;
            else return false;
        }
        e.inputFlag=e.inputFlag&&s.blockingInputConfirmed;
    }else{
        if(!s.activeFlags.isEmpty())return false;
        if(s.type==u"idle"){
            if(s.turnStatus==u"completed")e.kind=Kind::Done;
            else if(s.turnStatus==u"failed")e.kind=Kind::Failed;
            else if(s.turnStatus==u"interrupted")e.kind=Kind::Interrupted;
            else if(s.turnStatus.isEmpty()||s.turnStatus==u"inProgress")e.kind=Kind::Finalizing;
            else return false;
        }else if(s.type!=u"notLoaded"&&s.type!=u"systemError")return false;
    }
    observed_.insert(s.localId,s.sample);
    e.seq=++serial_;
    return deliverOwner(e,s.localId);
}
} // namespace studio::rail
