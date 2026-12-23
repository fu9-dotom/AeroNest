#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Usage.hpp"
#include <windows.h>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QJsonObject>
#include <QJsonDocument>
#include <QMutex>
#include <algorithm>
#include <utility>
#include <cstring>

namespace studio::rail {
bool Units::valid()const{
    for(auto n:{input,output,cached,write5,write60})if(n<0||n>1000000000000LL)return false;
    return cached+write5+write60<=input;
}
std::optional<double> estimateUsd(QString name,const Units& u){
    if(!u.valid())return {};
    // Standard API equivalents, USD / million tokens, 2026-12-23.
    // https://developers.openai.com/api/docs/pricing/
    // https://platform.claude.com/docs/en/about-claude/pricing
    // Do not interpolate an unknown version, service tier or a subscription price.
    struct Price {const char* id;double in,read,out;bool longRate;};
    static constexpr Price prices[]={
        {"gpt-6.3-astra",8,.4,40,true},{"gpt-6.2-sol",2,.10,10,true},
        {"gpt-6.1-terra",1,.05,5,true},{"gpt-6-luna",.1,.01,.5,true},
        {"claude-fable-5-2",8,.20,40,false},{"claude-opus-5-6",4,.20,20,false},
        {"claude-opus-5-5",4,.20,20,false},{"claude-sonnet-5-6",2,.10,10,false},
        {"claude-haiku-5-5",.10,.01,.50,false},
        {"claude-opus-5",5,.5,25,false},{"claude-opus-4-8",5,.5,25,false},
        {"claude-opus-4-7",5,.5,25,false},{"claude-opus-4-6",5,.5,25,false},
        {"claude-opus-4-5",5,.5,25,false},{"claude-opus-4-1",15,1.5,75,false},
        {"claude-opus-4",15,1.5,75,false},{"claude-sonnet-5-5",2,.1,10,false},
        {"claude-sonnet-5",2,.2,10,false},{"claude-sonnet-4-6",3,.3,15,false},
        {"claude-sonnet-4-5",3,.3,15,false},{"claude-sonnet-4",3,.3,15,false},
        {"claude-haiku-4-5",1,.1,5,false}
    };
    name=name.toLower();
    const int suffix=name.lastIndexOf('-');
    if(suffix>0&&suffix==name.size()-9&&QDate::fromString(name.mid(suffix+1),"yyyyMMdd").isValid())
        name.truncate(suffix);
    for(const auto& p:prices){
        if(name!=QLatin1String(p.id))continue;
        const bool high=p.longRate&&u.input>272000;
        const auto ordinary=u.input-u.cached-u.write5-u.write60;
        const auto input=(ordinary+1.25*u.write5+2.*u.write60)*p.in+u.cached*p.read;
        const auto factor=name==QLatin1String("claude-haiku-5-5")&&u.input>100000?5.:1.;
        return factor*(input*(high?2.:1.)+u.output*p.out*(high?1.5:1.))/1000000.;
    }
    return {};
}
void Spend::add(const Units& units,std::optional<double> usd){
    tokens+=units.total();cached+=units.cached;
    if(usd){dollars+=*usd;chargedTokens+=units.total();}
}
Row freshLimits(Row r,qint64 now){
    // A limit without a reset is reliable only while the sample is recent.
    auto check=[&](int& left,qint64 reset,int minutes){
        if(left>100||r.limitsAt<=0||r.limitsAt>now+60000||
            (reset>0?reset<=now/1000:now-r.limitsAt>=1800000)||
            (minutes>0&&now-r.limitsAt>minutes*60000LL))left=-1;
    };
    check(r.primaryLeft,r.primaryReset,r.primaryMinutes);
    check(r.secondaryLeft,r.secondaryReset,r.secondaryMinutes);
    return r;
}
namespace {
constexpr int maxRecords=120000, maxSources=4096, block=256*1024, maxLine=512*1024;
struct Record {
    qint64 stamp;
    Units amount;
    QString model,project;
};
struct Part {
    qint64 modified=-1,birth=-1,size=-1,offset=0;
    QString model,project,chat;
    Row quota;
    QVector<Record> records;
    QHash<QString,int> messages;
    Units last;
    qint64 stamp=0;
    bool ready=false,ignore=false,missing=false,hasLast=false;
};
struct SourceFile { QString path; bool claude; qint64 modified,size,birth; };

bool regular(const QString& path){
    const auto attr=GetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str());
    return attr!=INVALID_FILE_ATTRIBUTES&&!(attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_DIRECTORY));
}
void list(QVector<SourceFile>& files,const QString& base,bool claude,int depth,
          qint64 after,const std::atomic_bool& stop,bool& limited){
    if(stop.load()||limited||!localDirectory(base))return;
    QDirIterator it(base,QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks);
    while(!stop.load()&&!limited&&it.hasNext()){
        it.next();
        const auto info=it.fileInfo();
        const auto name=info.fileName();
        if(depth<(claude?1:3)){
            if(!info.isDir()||name.size()>260)continue;
            if(!claude&&(name.size()!=(depth==0?4:2)||name.toInt()<=0))continue;
            list(files,info.filePath(),claude,depth+1,after,stop,limited);
            continue;
        }
        if(!name.endsWith(".jsonl")||!info.isFile()||
            (claude?(name.startsWith("agent-")||!validId(QStringView(name).chopped(6))):
                      !name.startsWith("rollout-")))continue;
        const auto stamp=info.lastModified().toMSecsSinceEpoch();
        if(stamp<after||info.size()<=0||!regular(info.filePath()))continue;
        if(files.size()>=maxSources){limited=true;return;}
        files.append({info.filePath(),claude,stamp,info.size(),info.birthTime().toMSecsSinceEpoch()});
    }
}
void identify(Part& part,const QJsonObject& o){
    const auto cwd=QDir::fromNativeSeparators(o["cwd"].toString());
    if(!cwd.isEmpty()){
        const auto leaf=QDir::cleanPath(cwd).section('/',-1);
        part.project=validProjectAlias(leaf)?leaf:QString{};
    }
    const auto model=o["model"].toString();
    if(!model.isEmpty()){
        auto clean=model;
        part.model=model.size()<=80&&validId(clean.replace('.','-'))?model:QString{};
    }
}
void limit(const QJsonObject& p,int& left,int& minutes,qint64& reset){
    const auto used=p["used_percent"].toDouble(-1);
    if(used<0||used>100)return;
    const auto secs=p["resets_at"].toInteger();
    left=qRound(100-used);minutes=qBound(0,p["window_minutes"].toInt(),525600);
    reset=secs>0&&secs<100000000000LL?secs:0;
}
bool child(const QJsonValue& source){
    if(source.isObject()){
        const auto o=source.toObject();
        return o.contains("subagent")||o.contains("sub_agent")||o.contains("internal");
    }
    const auto s=source.toString().toLower();
    return s.startsWith("subagent")||s.startsWith("sub_agent")||s.startsWith("internal");
}
qint64 number(const QJsonObject& o,const char* key,qint64 absent=-1){
    const auto value=o[key];
    return value.isUndefined()?absent:value.toInteger(-1);
}
Units units(const QJsonObject& o){
    return {number(o,"input_tokens"),number(o,"output_tokens"),number(o,"cached_input_tokens",0)};
}
void codex(Part& f,const QJsonObject& event,qint64 stamp,qint64 start){
    const auto what=event["type"].toString();
    const auto p=event["payload"].toObject();
    if(what=="session_meta"){
        const auto id=p["id"].toString(p["session_id"].toString());
        if(child(p["source"])||child(p["thread_source"])||!validId(id)||
           !p["parent_thread_id"].toString().isEmpty()||!p["agent_path"].toString().isEmpty()||
           (f.ready&&id!=f.chat)){f.ignore=true;return;}
        f.ready=true;f.chat=id;identify(f,p);return;
    }
    if(!f.ready)return;
    if(what=="turn_context"){identify(f,p);return;}
    if(what!="event_msg"||p["type"].toString()!="token_count"||stamp<=0||stamp<f.stamp)return;
    const auto limits=p["rate_limits"].toObject();
    if(limits["primary"].isObject()||limits["secondary"].isObject()){
        Row q;q.limitsAt=stamp;
        limit(limits["primary"].toObject(),q.primaryLeft,q.primaryMinutes,q.primaryReset);
        limit(limits["secondary"].toObject(),q.secondaryLeft,q.secondaryMinutes,q.secondaryReset);
        if(q.primaryLeft>=0||q.secondaryLeft>=0)f.quota=q;
    }
    const auto info=p["info"].toObject();
    const auto total=units(info["total_token_usage"].toObject());
    const auto one=units(info["last_token_usage"].toObject());
    Units delta;
    if(total.valid()){
        if(f.hasLast){
            delta={total.input-f.last.input,total.output-f.last.output,total.cached-f.last.cached};
            if(delta.total()==0&&delta.valid())return; // limit-only snapshot
            if(!delta.valid())delta=one;              // counter reset
        }else{
            // A resumed log can open with pre-existing lifetime counts.
            delta=one.valid()&&one.total()>0?one:total;
        }
        f.last=total;f.hasLast=true;
    }else{
        if(!one.valid()||stamp==f.stamp)return;
        delta=one;f.hasLast=false;
    }
    f.stamp=stamp;
    if(!delta.valid()){f.missing=true;return;}
    if(delta.total()>0&&stamp>=start)f.records.append({stamp,delta,f.model,f.project});
}
void claude(Part& f,const QJsonObject& o,qint64 stamp,qint64 start){
    if(o["type"].toString()!="assistant"||o["isSidechain"].toBool()||stamp<start)return;
    const auto msg=o["message"].toObject();
    const auto value=msg["usage"].toObject();
    if(value.isEmpty())return;
    const auto chat=o["sessionId"].toString(),key=msg["id"].toString(o["uuid"].toString());
    if(!validId(chat)||!validId(key)||(!f.chat.isEmpty()&&f.chat!=chat)){f.missing=true;return;}
    const auto read=number(value,"cache_read_input_tokens",0);
    const auto creation=value["cache_creation"].toObject();
    const auto sixty=number(creation,"ephemeral_1h_input_tokens",0);
    const auto five=number(creation,"ephemeral_5m_input_tokens",0);
    if(sixty<0||five<0||sixty>1000000000000LL||five>1000000000000LL){f.missing=true;return;}
    const auto write=number(value,"cache_creation_input_tokens",sixty+five);
    const auto plain=number(value,"input_tokens");
    if(plain<0||plain>1000000000000LL||read<0||read>1000000000000LL||write<0||
       write>1000000000000LL||sixty+five>write){f.missing=true;return;}
    const Units n{plain+read+write,number(value,"output_tokens"),read,write-sixty,sixty};
    if(!n.valid()||!n.total()){f.missing=true;return;}
    f.chat=chat;f.ready=true;identify(f,o);identify(f,msg);
    const Record r{stamp,n,f.model,f.project};
    // A streamed response can emit several copies of a message. Only use
    // the final counters for that id, including after an append-only refresh.
    auto it=f.messages.constFind(key);
    if(it==f.messages.cend()){
        f.messages.insert(key,int(f.records.size()));f.records.append(r);
    }else if(f.records.at(it.value()).stamp<=stamp)f.records[it.value()]=r;
}
void line(Part& f,QByteArrayView s,bool isClaude,qint64 now,qint64 start){
    // Fast prefilter; parse only metering/metadata envelopes. Never retain
    // prompts, generated text, instructions, secrets, or raw event lines.
    if(isClaude){
        if(!s.contains("\"assistant\"")||!s.contains("\"usage\""))return;
    }else if(!s.contains("\"session_meta\"")&&!s.contains("\"turn_context\"")&&!s.contains("\"token_count\""))return;
    const auto o=QJsonDocument::fromJson(QByteArray::fromRawData(s.data(),s.size())).object();
    const auto time=QDateTime::fromString(o["timestamp"].toString(),Qt::ISODateWithMs);
    const auto stamp=time.isValid()?time.toMSecsSinceEpoch():0;
    if(stamp>now+60000)return;
    if(isClaude)claude(f,o,stamp,start);else codex(f,o,stamp,start);
}

bool read(Part& f,const SourceFile& src,const std::atomic_bool& stop,qint64 now,qint64 start,
          qint64& bytes,int room){
    if(f.size==src.size&&f.birth==src.birth&&f.modified==src.modified)return true;
    if(f.birth!=src.birth||src.size<=f.size||src.modified<f.modified)f={};
    if(!regular(src.path))return false;
    QFile input(src.path);
    if(!input.open(QIODevice::ReadOnly)||!input.seek(f.offset))return false;
    f.birth=src.birth;f.modified=src.modified;f.size=src.size;
    QByteArray piece(block,Qt::Uninitialized),carry;
    bool discard=false;
    qint64 pos=f.offset;
    while(!f.ignore&&pos<src.size){
        if(stop.load())return false;
        const auto n=input.read(piece.data(),qMin<qint64>(block,src.size-pos));
        if(n<=0)return false;
        bytes+=n;
        const char* begin=piece.constData();
        const char* end=begin+n;
        while(begin<end){
            const auto* nl=static_cast<const char*>(std::memchr(begin,'\n',size_t(end-begin)));
            const auto count=(nl?nl:end)-begin;
            if(carry.size()+count>maxLine){
                discard=true;
                if(!src.claude&&!f.ready){f.missing=true;f.ignore=true;break;}
                if(carry.left(256).contains("\"turn_context\""))f.model.clear();
            }
            if(!discard){
                if(!nl||!carry.isEmpty())carry.append(begin,count);
                if(nl)line(f,carry.isEmpty()?QByteArrayView(begin,count):QByteArrayView(carry),src.claude,now,start);
            }
            pos+=count;
            if(!nl)break;
            ++pos;begin=nl+1;f.offset=pos;carry.clear();discard=false;
            if(f.ignore)break;
            if(f.records.size()>=room){f.missing=true;return true;}
        }
    }
    // An incomplete final JSON line will be read again after the writer
    // appends the terminator, without retaining a potentially sensitive tail.
    return !stop.load();
}
} // namespace

struct UsageCache::Store {
    QMutex mutex;
    QHash<QString,Part> parts;
};
UsageCache::UsageCache():store_(std::make_unique<Store>()){}
UsageCache::~UsageCache()=default;
Usage UsageCache::scan(const QString& providers,qint64 now,const std::atomic_bool& stop,std::atomic_int* filesCompleted){
    QMutexLocker guard(&store_->mutex);
    Usage out;
    if(stop.load())return out;
    const auto day=QDateTime::fromMSecsSinceEpoch(now).date();
    const qint64 since[]={day.startOfDay().toMSecsSinceEpoch(),
        day.addDays(-6).startOfDay().toMSecsSinceEpoch(),day.addDays(-29).startOfDay().toMSecsSinceEpoch(),now-3600000};
    QVector<SourceFile> files;
    bool limited=false;
    if(providers.contains('c'))list(files,agentRoot(Format::Codex),false,0,since[Month],stop,limited);
    if(providers.contains('a'))list(files,agentRoot(Format::Claude),true,0,since[Month],stop,limited);
    if(limited)++out.partial;
    std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){
        return a.modified==b.modified?a.path<b.path:a.modified>b.modified;
    });
    QSet<QString> kept,seen;
    int left=maxRecords;
    int processed=0;
    for(const auto& src:std::as_const(files)){
        if(stop.load())return {};
        if(filesCompleted)filesCompleted->store(processed++);
        if(left<=0){++out.partial;break;}
        auto part=store_->parts.value(src.path);
        if(!read(part,src,stop,now,since[Month],out.bytes,left)){
            if(stop.load())return {};
            ++out.partial;continue;
        }
        if(part.missing)++out.partial;
        if(part.ignore){part.messages.clear();part.records.clear();}
        if(part.records.size()>left){++out.partial;break;}
        left-=int(part.records.size());
        store_->parts.insert(src.path,part);kept.insert(src.path);
        if(!part.ready||part.ignore)continue;
        const auto id=(src.claude?"a:":"c:")+part.chat;
        if(seen.contains(id))continue;
        seen.insert(id);++out.files;
        if(part.quota.limitsAt>out.quota.limitsAt)out.quota=part.quota;
        for(const auto& r:std::as_const(part.records)){
            if(stop.load())return {};
            if(r.stamp<since[Month]||r.stamp>now)continue;
            const auto name=r.model.isEmpty()?QStringLiteral("未知模型"):r.model;
            const auto project=r.project.isEmpty()?QStringLiteral("未分组"):r.project;
            const auto usd=estimateUsd(name,r.amount);
            for(int i=0;i<Periods;++i)if(r.stamp>=since[i]){
                auto& b=out.periods[i];
                b.total.add(r.amount,usd);
                b.models[name].add(r.amount,usd);
                b.projects[project].add(r.amount,usd);
            }
        }
    }
    if(filesCompleted)filesCompleted->store(processed);
    store_->parts.removeIf([&](const auto& it){return !kept.contains(it.key());});
    out.at=now;out.quota=freshLimits(out.quota,now);
    return out;
}
} // namespace studio::rail
