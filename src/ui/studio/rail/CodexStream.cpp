#include "CodexStream.hpp"
#include <QJsonArray>
#include <utility>

namespace studio::rail {
namespace {
// RequestId is a JSON union. The server may use "7" and 7 concurrently.
QString requestKey(const QJsonValue& id){
    if(id.isString()){
        const auto value=id.toString();
        if(validId(value))return QStringLiteral("s_")+value;
    }else if(id.isDouble()){
        constexpr qint64 limit=9007199254740991LL;
        const auto n=id.toInteger(limit+1);
        if(n>=-limit&&n<=limit)return QStringLiteral("n_")+QString::number(n);
    }
    return {};
}
bool approval(const QString& method){
    return method==u"item/commandExecution/requestApproval"||
           method==u"item/fileChange/requestApproval"||
           method==u"item/permissions/requestApproval";
}
}

CodexStream::CodexStream(StreamBinding binding):binding_(std::move(binding)){}
bool CodexStream::valid() const{
    return binding_.verifiedLocalMain&&validId(binding_.localId)&&
        binding_.localId.compare(QStringLiteral("new"),Qt::CaseInsensitive)!=0&&
        validProjectAlias(binding_.project);
}

CodexStream::Sink CodexStream::projectFromHost(const StreamBinding& binding,Sink metadata){
    if(!metadata||!CodexStream(binding).valid())
        return [](quint64,const QJsonObject&){return false;};
    // The producer already owns this one thread. Build a new object from
    // allowlisted scalars: never copy "items", text, arguments, URLs or errors.
    return [id=binding.localId,emitMetadata=std::move(metadata)]
        (quint64 seq,const QJsonObject& wire){
        if(!seq||(wire.contains("jsonrpc")&&wire.value("jsonrpc")!="2.0")||
           wire.contains("result")||wire.contains("error"))return false;
        const QString method=wire.value("method").toString();
        const auto p=wire.value("params").toObject();
        if(p.value("threadId")!=id)return false;
        const bool input=method==u"item/tool/requestUserInput";
        const bool request=input||approval(method);
        if(request!=wire.contains("id"))return false;
        QJsonObject f{{"method",method}},out{{"threadId",id}};
        if(method==u"turn/started"||method==u"turn/completed"){
            const auto turn=p.value("turn").toObject();
            const auto key=turn.value("id").toString(),status=turn.value("status").toString();
            if(!validId(key))return false;
            if(method==u"turn/started"){
                if(status!=u"inProgress")return false;
            }else if(status!=u"completed"&&status!=u"failed"&&status!=u"interrupted")return false;
            out["turn"]=QJsonObject{{"id",key},{"status",status}};
        }else if(method==u"thread/status/changed"){
            const auto state=p.value("status").toObject();
            const QString type=state.value("type").toString();
            QJsonObject projected{{"type",type}};
            if(type==u"active"){
                if(!state.value("activeFlags").isArray())return false;
                const auto flags=state.value("activeFlags").toArray();
                if(flags.size()>2)return false;
                QJsonArray safe;
                for(const auto& flag:flags){
                    if((flag!="waitingOnApproval"&&flag!="waitingOnUserInput")||safe.contains(flag))return false;
                    safe.append(flag);
                }
                projected["activeFlags"]=safe;
            }else if(type!=u"idle"&&type!=u"notLoaded"&&type!=u"systemError")return false;
            out["status"]=projected;
        }else if(request){
            const auto turn=p.value("turnId").toString();
            if(!validId(turn)||requestKey(wire.value("id")).isEmpty())return false;
            out["turnId"]=turn;
            if(input){
                if(!p.value("isBlocking").isBool())return false;
                out["isBlocking"]=p.value("isBlocking");
            }
            f["id"]=wire.value("id");
        }else if(method==u"serverRequest/resolved"){
            if(requestKey(p.value("requestId")).isEmpty())return false;
            out["requestId"]=p.value("requestId");
        }else if(method!=u"thread/closed")return false;
        f["params"]=out;
        return emitMetadata(seq,f);
    };
}

std::optional<Event> CodexStream::next(quint64 sequence,const QJsonObject& frame){
    if(!valid()||detached_||sequence<=last_)return {};
    const auto method=frame.value("method").toString();
    const bool input=method==u"item/tool/requestUserInput";
    const bool request=input||approval(method);
    const auto p=frame.value("params").toObject();
    if(frame.size()!=(request?3:2)||p.value("threadId")!=binding_.localId)return {};
    Event e{Source::Owner,binding_.localId,turn_,binding_.project,{},Kind::Unavailable,sequence};
    if(method==u"turn/started"||method==u"turn/completed"){
        const auto turn=p.value("turn").toObject();
        const auto id=turn.value("id").toString(),status=turn.value("status").toString();
        if(p.size()!=2||turn.size()!=2||!validId(id)||retired_.contains(id))return {};
        if(method==u"turn/started"){
            if(status!=u"inProgress"||turn_==id||retired_.size()>=4096)return {};
            if(!turn_.isEmpty())retired_.insert(turn_);
            e.turn=turn_=id;
            e.kind=Kind::Begin;
        }else{
            if(turn_!=id)return {};
            if(status==u"completed")e.kind=Kind::Done;
            else if(status==u"failed")e.kind=Kind::Failed;
            else if(status==u"interrupted")e.kind=Kind::Interrupted;
            else return {};
            retired_.insert(turn_);turn_.clear();
        }
        closing_=false;
    }else if(method==u"thread/closed"&&p.size()==1){
        detached_=true;
        if(turn_.isEmpty())return {};
    }else if(method==u"thread/status/changed"&&p.size()==2){
        const auto status=p.value("status").toObject();
        const auto type=status.value("type").toString();
        if(type==u"notLoaded"&&status.size()==1){
            detached_=true;
            if(turn_.isEmpty())return {};
        }else if(turn_.isEmpty()||closing_)return {};
        else if(type==u"active"&&status.size()==2&&status.value("activeFlags").isArray()){
            const auto flags=status.value("activeFlags").toArray();
            if(flags.size()>2)return {};
            bool inputSeen=false;
            for(const auto& flag:flags){
                if(flag=="waitingOnApproval"&&!e.approvalFlag)e.approvalFlag=true;
                else if(flag=="waitingOnUserInput"&&!inputSeen)inputSeen=true;
                else return {};
            }
            // This flag is also emitted for non-blocking questions. Only a
            // concrete request marked isBlocking=true can pause the pill.
            e.kind=Kind::ActiveSnapshot;
        }else if((type==u"idle"||type==u"systemError")&&status.size()==1){
            // The thread transition normally PRECEDES turn/completed.
            e.kind=Kind::Finalizing;closing_=true;
        }else return {};
    }else if(!turn_.isEmpty()&&!closing_&&request){
        if(p.size()!=(input?3:2)||p.value("turnId")!=turn_)return {};
        e.request=requestKey(frame.value("id"));
        if(e.request.isEmpty())return {};
        if(input&&!p.value("isBlocking").isBool())return {};
        if(input&&!p.value("isBlocking").toBool()){last_=sequence;return {};}
        e.kind=input?Kind::WaitInput:Kind::WaitApproval;
    }else if(!turn_.isEmpty()&&!closing_&&method==u"serverRequest/resolved"&&p.size()==2){
        e.request=requestKey(p.value("requestId"));
        if(e.request.isEmpty())return {};
        e.kind=Kind::Resolved;
    }else return {};
    last_=sequence;
    return e;
}
} // namespace studio::rail
