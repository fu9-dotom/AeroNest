#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Progress.hpp"
#include "SessionCatalog.hpp"
#include <windows.h>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPromise>
#include <QThreadPool>
#include <algorithm>
#include <utility>

namespace studio::rail {
bool localDirectory(const QString& path){
    // Never follow a profile redirect, network share, or offline placeholder.
    if(path.size()<4||path[1]!=u':'||path[2]!=u'/'||!path[0].isLetter()
       ||path.contains(QChar::Null)||path.endsWith(u'/')||path.indexOf(u':',2)!=-1)
        return false;
    const auto volume=QDir::toNativeSeparators(path.left(3)).toStdWString();
    const auto kind=GetDriveTypeW(volume.c_str());
    if(kind!=DRIVE_FIXED&&kind!=DRIVE_REMOVABLE&&kind!=DRIVE_RAMDISK)return false;
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    for(auto n=native.find(L'\\',3);;n=native.find(L'\\',n+1)){
        const DWORD bits=GetFileAttributesW(native.substr(0,n).c_str());
        if(bits==INVALID_FILE_ATTRIBUTES||!(bits&FILE_ATTRIBUTE_DIRECTORY)||
           (bits&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE)))return false;
        if(n==std::wstring::npos)break;
    }
    return true;
}

namespace {
constexpr qint64 recent=30*60*1000, quietLimit=10*60*1000;
constexpr qint64 tailLimit=256*1024, headLimit=256*1024;
constexpr int maxRecent=64;
QString projectLabel(QString cwd){
    cwd=QDir::fromNativeSeparators(cwd);
    while(cwd.endsWith(u'/'))cwd.chop(1);
    const auto leaf=cwd.section(u'/',-1).trimmed();
    return validProjectAlias(leaf)?leaf:QString();
}

void project(Row& row,const QString& cwd){
    if(cwd.isEmpty()||cwd.contains(QChar::Null)||cwd.size()>1024)return;
    const auto label=projectLabel(cwd);
    if(label.isEmpty())return;
    row.project=label;
    const auto path=QDir::cleanPath(QDir::fromNativeSeparators(cwd));
    row.folder=path.size()>3&&path.at(1)==u':'&&path.at(2)==u'/'&&path.at(0).isLetter()&&
               path.indexOf(u':',2)<0?path:QString{};
}
bool modelName(QString model){
    if(model.size()>80)return false;
    // Dots are common in model names, but do not loosen event/session IDs.
    model.replace('.', '-');return validId(model);
}
void readLimit(const QJsonObject& slot,int& left,int& minutes,qint64& reset){
    const double used=slot["used_percent"].toDouble(-1);
    if(used<0||used>100)return;
    left=qRound(100.-used);
    minutes=qBound(0,slot["window_minutes"].toInt(),525600);
    reset=slot["resets_at"].toInteger();
}
struct FileState {
    Format format=Format::Codex;
    Row row;
    qint64 modified=-1,size=-1,offset=0,birth=-1;
    quint64 fileId=0;
    qint64 started=0,window=0;
    bool excluded=false,skipLine=false;
    FileState(){row.key.source=Source::Local;row.state=State::Unknown;}
};

bool internal(const QJsonValue& source){
    if(source.isObject()){
        auto o=source.toObject();
        return o.contains("subagent")||o.contains("sub_agent")||o.contains("internal");
    }
    const auto s=source.toString().toLower();
    return s.startsWith(u"subagent")||s.startsWith(u"sub_agent")||s.startsWith(u"internal");
}

int percent(const QJsonObject& data,qint64 window){
    // Last context window only. Cumulative token totals would hit 100% early.
    const auto last=data["last_token_usage"].toObject();
    if(window<=0||last.isEmpty())return -1;
    double total=double(last["total_tokens"].toInteger(-1));
    if(total<=0){
        const auto in=last["input_tokens"].toInteger(-1),out=last["output_tokens"].toInteger(-1);
        if(in<0||out<0)return -1;
        // Cached input is a subset of input_tokens, never an extra window.
        total=double(in)+double(out);
    }
    return total>0?qRound(qBound(0.,100.*total/double(window),100.)):-1;
}

// Claude Code emits a separate JSONL shape. Consume only top-level events
// in project transcripts. Child agent files live below subdirectories.
void claudeLine(FileState& f,QByteArrayView bytes,qint64 now,bool headerOnly){
    if(!bytes.contains("\"sessionId\""))return;
    const auto o=QJsonDocument::fromJson(QByteArray::fromRawData(bytes.data(),bytes.size())).object();
    if(o["isSidechain"].toBool()||o["isSubagent"].toBool()||o["is_subagent"].toBool()||
       o["subagent"].toBool()||o["isMeta"].toBool())return;
    const auto id=o["sessionId"].toString();
    auto& row=f.row;
    if(!validId(id))return;
    if(!row.key.chat.isEmpty()&&row.key.chat!=id){f.excluded=true;return;}
    row.key.chat=id;
    project(row,o["cwd"].toString());
    if(o["type"].toString()==u"custom-title"){row.title=sessionTitle(o["customTitle"].toString());return;}
    if(o["type"].toString()==u"ai-title"&&row.title.isEmpty()){row.title=sessionTitle(o["aiTitle"].toString());return;}
    if(headerOnly)return;
    const auto ts=QDateTime::fromString(o["timestamp"].toString(),Qt::ISODateWithMs);
    if(!ts.isValid())return;
    const auto when=ts.toMSecsSinceEpoch();
    if(when<row.lastActivity||when>now+60000)return;
    const auto type=o["type"].toString(),subtype=o["subtype"].toString();
    const auto msg=o["message"].toObject();
    const auto content=msg["content"].toArray();
    auto set=[&](State s,Activity a=Activity::None){
        row.lastActivity=when;row.state=s;row.activity=a;
        if(s==State::Running&&!f.started)row.since.reset();
        else row.since=s==State::Running?f.started:when;
    };
    if(type==u"system"){
        if(subtype==u"turn_duration"||subtype==u"stop_hook_summary"||subtype==u"away_summary"){
            if(row.state!=State::Failed&&row.state!=State::Interrupted)set(State::Done);
        }else if(subtype==u"compact_boundary")set(State::Running,Activity::Compacting);
        return;
    }
    if(type==u"api-request"){set(State::Running,Activity::Thinking);return;}
    if(type==u"user"){
        bool result=false;
        for(const auto& block:content)if(block.toObject()["type"].toString()==u"tool_result")result=true;
        if(!result){
            f.started=when;
            const auto uuid=o["uuid"].toString();
            row.key.turn=validId(uuid)?uuid:QString::number(when);
        }else if(terminal(row.state))return;
        set(State::Running,Activity::Thinking);
        return;
    }
    if(type!=u"assistant")return;
    if(o["isApiErrorMessage"].toBool()||msg["error"].isObject()){set(State::Failed);return;}
    const auto model=msg["model"].toString();
    if(modelName(model))row.model=model;
    const auto usage=msg["usage"].toObject();
    if(usage["input_tokens"].isDouble()&&usage["output_tokens"].isDouble()){
        qint64 total=0;
        for(const char* key:{"input_tokens","cache_read_input_tokens","cache_creation_input_tokens","output_tokens"})
            total+=qBound(qint64(0),usage[key].toInteger(),qint64(100000000));
        if(total>0)row.turnTokens=total;
    }
    QString tool;
    for(const auto& b:content){
        const auto v=b.toObject();const auto ty=v["type"].toString();
        if(ty==u"tool_use")tool=v["name"].toString();

    }
    const auto stop=msg["stop_reason"].toString();
    if(stop==u"end_turn"||stop==u"stop_sequence"){set(State::Done);return;}
    if(stop==u"max_tokens"||stop==u"refusal"){set(State::Interrupted);return;}
    if(tool==u"AskUserQuestion"){set(State::Input);return;}
    if(!tool.isEmpty()||stop==u"tool_use"){
        set(State::Running,tool==u"Bash"?Activity::Command:
            tool==u"Edit"||tool==u"Write"||tool==u"MultiEdit"?Activity::Editing:Activity::Tool);
    }else set(State::Running,Activity::Thinking); // Text alone can be an intermediate step.
}

void reduceLine(FileState& f,QByteArrayView bytes,qint64 now,bool headerOnly=false){
    if(bytes.isEmpty()||bytes.size()>tailLimit||f.excluded)return;
    if(f.format==Format::Claude){claudeLine(f,bytes,now,headerOnly);return;}
    // Skip ordinary response/message lines. Strings inside a message cannot
    // select the branch below; the envelope and the payload type must match.
    const bool meta=bytes.contains("\"session_meta\"")||bytes.contains("\"turn_context\"");
    if(!meta&&(headerOnly||(!bytes.contains("\"event_msg\"")&&
       !(bytes.contains("\"response_item\"")&&bytes.contains("function_call"))&&
       !(bytes.contains("\"response_item\"")&&bytes.contains("custom_tool_call")))))return;
    const auto doc=QJsonDocument::fromJson(QByteArray::fromRawData(bytes.data(),bytes.size()));
    const auto envelope=doc.object();
    const auto tag=envelope["type"].toString();
    const auto p=envelope["payload"].toObject();
    auto& r=f.row;
    if(tag==u"session_meta"){
        if(internal(p["source"])||internal(p["thread_source"])||!p["parent_thread_id"].toString().isEmpty()
           ||!p["agent_path"].toString().isEmpty()){f.excluded=true;return;}
        const auto id=p["id"].toString(p["session_id"].toString());
        if(!validId(id)||(!r.key.chat.isEmpty()&&r.key.chat!=id)){f.excluded=true;return;}
        r.key.chat=id;
        project(r,p["cwd"].toString());
        r.title=sessionTitle(p["thread_name"].toString(p["name"].toString()));
        return;
    }
    if(tag==u"turn_context"){
        project(r,p["cwd"].toString());
        const auto model=p["model"].toString();
        if(modelName(model))r.model=model;
        return;
    }
    const bool msg=tag==u"event_msg";
    if(headerOnly||(!msg&&tag!=u"response_item"))return;
    const auto stamp=QDateTime::fromString(envelope["timestamp"].toString(),Qt::ISODateWithMs);
    if(!stamp.isValid())return;
    const auto when=stamp.toMSecsSinceEpoch();
    if(when<r.lastActivity||when>now+60000)return;
    const auto type=p["type"].toString();
    const auto id=p["turn_id"].toString();
    if(!id.isEmpty()&&!validId(id))return;
    const bool start=msg&&(type==u"task_started"||type==u"turn_started"||type==u"user_message");
    if(!start&&!id.isEmpty()&&!r.key.turn.isEmpty()&&r.key.turn!=id)return;

    auto transition=[&](State s,Activity a=Activity::None){
        if(!id.isEmpty())r.key.turn=id;
        if(s==State::Running&&!f.started)r.since.reset();
        else r.since=s==State::Running?f.started:when;
        r.lastActivity=when;
        r.state=s;r.activity=a;
    };
    if(start){
        if(type!=u"user_message"||r.state!=State::Running||(!id.isEmpty()&&r.key.turn!=id)){
            const auto seconds=p["started_at"].toInteger();
            f.started=seconds>0&&seconds<=when/1000&&seconds>=(when-recent)/1000?seconds*1000:when;
            r.key.turn=id;
            const auto window=p["model_context_window"].toInteger();
            if(window>0&&window!=f.window){f.window=window;r.contextPercent=-1;}
        }
        transition(State::Running,Activity::Thinking);
    }else if(msg&&type==u"token_count"){
        // Local counters, not a billing or account query.
        const auto limits=p["rate_limits"].toObject();
        if(limits["primary"].isObject()||limits["secondary"].isObject()){
            r.primaryLeft=r.secondaryLeft=-1;
            r.primaryReset=r.secondaryReset=0;
            r.primaryMinutes=r.secondaryMinutes=0;r.limitsAt=when;
            readLimit(limits["primary"].toObject(),r.primaryLeft,r.primaryMinutes,r.primaryReset);
            readLimit(limits["secondary"].toObject(),r.secondaryLeft,r.secondaryMinutes,r.secondaryReset);
        }
        const auto info=p["info"].toObject();
        const auto tokens=info["last_token_usage"].toObject()["total_tokens"].toInteger();
        if(tokens>0)r.turnTokens=tokens;
        const auto cumulative=info["total_token_usage"].toObject();
        auto count=[&](const char* key){
            const auto n=cumulative[key].toInteger(-1);
            return n>=0&&n<=10000000000000LL?n:qint64(-1);
        };
        const auto in=count("input_tokens"),out=count("output_tokens"),cached=count("cached_input_tokens");
        auto total=count("total_tokens");
        if(total<0&&in>=0&&out>=0)total=in+out;
        if(total>=0&&total<=10000000000000LL){
            r.sessionTokens=total;
            r.sessionInput=in<=total?in:-1;
            r.sessionOutput=out<=total?out:-1;
            r.sessionCached=cached<=r.sessionInput?cached:-1;
        }
        const auto window=info["model_context_window"].toInteger(-1);
        // Changing the denominator invalidates the previous percentage.
        if(window>0&&window!=f.window){f.window=window;r.contextPercent=-1;}
        const int value=percent(info,info.contains("model_context_window")?window:f.window);
        if(value>=0)r.contextPercent=value;
        if(value>=0&&r.state==State::Running)r.lastActivity=when;
    }else if(msg&&(type==u"task_complete"||type==u"turn_complete")){
        const auto status=p["status"].toString();
        // The current Codex format also reports errors inside task_complete.
        transition(status==u"failed"||p["error"].isObject()?State::Failed:
                   status==u"interrupted"||status==u"cancelled"||status==u"canceled"?State::Interrupted:State::Done);
    }else if(msg&&(type==u"turn_aborted"||type==u"task_aborted"||type==u"turn_interrupted")){
        transition(State::Interrupted);
    }else if(msg&&(type==u"turn_failed"||type==u"task_failed")){
        transition(State::Failed);
    }else if(terminal(r.state)){
        return; // Straggling output/usage is not the beginning of a new turn.
    }else if(msg&&type==u"context_compacted"){
        r.contextPercent=-1;transition(State::Running,Activity::Compacting);
    }else if(msg&&(type==u"exec_approval_request"||type==u"apply_patch_approval_request")){
        transition(State::Approval);
    }else if(msg&&type==u"request_user_input"&&p["is_blocking"].toBool()){
        transition(State::Input);
    }else if(!msg&&(type==u"function_call"||type==u"custom_tool_call")){
        const auto tool=p["name"].toString();
        // Map to an allowlist of human labels, not arguments or arbitrary tool names.
        const auto phase=tool==u"apply_patch"?Activity::Editing:
            tool==u"exec_command"||tool==u"shell_command"||tool==u"shell"?Activity::Command:Activity::Tool;
        transition(State::Running,phase);
    }else if((!msg&&(type==u"function_call_output"||type==u"custom_tool_call_output"))||
             (msg&&(type==u"patch_apply_end"||type==u"mcp_tool_call_end"||type==u"web_search_end"))){
        transition(State::Running,Activity::Thinking);
    }else if(msg&&type==u"item_completed"&&r.state==State::Running){
        r.lastActivity=when;
    }
}

struct Candidate {
    QString path;
    qint64 modified=0,size=0,birth=0;
    quint64 fileId=0;
};

struct Reader {
    HANDLE file=INVALID_HANDLE_VALUE;
    ~Reader(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
    bool open(Candidate& c){
        const auto name=QDir::toNativeSeparators(c.path).toStdWString();
        file=CreateFileW(name.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if(file==INVALID_HANDLE_VALUE||GetFileType(file)!=FILE_TYPE_DISK||
           !GetFileInformationByHandle(file,&info)||info.nNumberOfLinks!=1||
           (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_DIRECTORY)))
            return false;
        // A writer may keep its handle open across many turns. NTFS directory
        // enumeration can continue to say size=0 even after complete lines
        // have been flushed. Use the opened file's size and identity instead.
        const auto combine=[](DWORD high,DWORD low){return (quint64(high)<<32)|low;};
        c.size=qint64(combine(info.nFileSizeHigh,info.nFileSizeLow));
        c.fileId=combine(info.nFileIndexHigh,info.nFileIndexLow);
        c.modified=qint64(combine(info.ftLastWriteTime.dwHighDateTime,info.ftLastWriteTime.dwLowDateTime));
        c.birth=qint64(combine(info.ftCreationTime.dwHighDateTime,info.ftCreationTime.dwLowDateTime));
        return true;
    }
    QByteArray take(qint64 offset,qint64 length,ProgressBatch& batch) const{
        LARGE_INTEGER at{};at.QuadPart=offset;
        if(length<=0||length>tailLimit||!SetFilePointerEx(file,at,nullptr,FILE_BEGIN))return {};
        QByteArray out(length,Qt::Uninitialized);
        DWORD n=0;
        if(!ReadFile(file,out.data(),DWORD(length),&n,nullptr)||n!=DWORD(length))return {};
        batch.bytes+=n;
        return out;
    }
};

void consume(FileState& state,QByteArrayView chunk,qint64 start,qint64 now,
             bool header,const std::atomic_bool& cancelled){
    qsizetype pos=0;
    while(pos<chunk.size()&&!state.excluded&&!cancelled.load()){
        const auto end=chunk.indexOf('\n',pos);
        if(end<0)break; // Retry an incomplete JSON line on the next append.
        if(header||!state.skipLine)reduceLine(state,chunk.sliced(pos,end-pos),now,header);
        if(!header)state.skipLine=false;
        pos=end+1;
    }
    if(!header)state.offset=start+pos;
}

bool updateFile(Candidate c,FileState& state,qint64 now,ProgressBatch& batch,
                const std::atomic_bool& cancelled){
    Reader file;
    if(!file.open(c)||c.size<=0)return false;
    const bool same=state.size>=0&&state.birth==c.birth&&state.fileId==c.fileId;
    if(same&&c.size==state.size&&c.modified==state.modified)return true;
    const bool fresh=!same||c.size<=state.size||c.modified<state.modified;
    if(fresh){const auto source=state.format;state=FileState{};state.format=source;}
    state.fileId=c.fileId;state.birth=c.birth;
    if(state.excluded){
        state.modified=c.modified;state.size=c.size;return true;
    }
    ++batch.reads;
    auto offset=state.offset;
    if(c.size-offset>tailLimit){
        // Read a bounded head for identity and a bounded tail for state. Never
        // represent an older active phase as live after a gap in the records.
        if(fresh){
            const auto head=file.take(0,qMin(c.size,headLimit),batch);
            if(head.isEmpty())return false;
            consume(state,head,0,now,true,cancelled);
        }
        if(cancelled.load())return false;
        if(state.excluded){
            state.modified=c.modified;state.size=c.size;state.birth=c.birth;return true;
        }
        auto& r=state.row;
        r.key.turn.clear();r.state=State::Unknown;r.since.reset();r.activity=Activity::None;
        // With no positive evidence, display unknown rather than claiming
        // that a long operation is still running, or showing a stale result.
        r.contextPercent=-1;state.started=state.window=0;r.turnTokens=-1;
        r.primaryLeft=r.secondaryLeft=-1;r.limitsAt=0;
        offset=c.size-tailLimit;
        // Always discard the line fragment at the front of a truncated tail.
        state.skipLine=true;
    }
    const auto chunk=file.take(offset,c.size-offset,batch);
    if(chunk.isEmpty())return false;
    consume(state,chunk,offset,now,false,cancelled);
    state.size=c.size;state.modified=c.modified;state.birth=c.birth;
    return !cancelled.load();
}

bool calendarPart(const QString& s,int depth){
    if(s.size()!=(depth==0?4:2))return false;
    for(auto c:s)if(c<u'0'||c>u'9')return false;
    const int x=s.toInt();
    return depth==0?(x>=2020&&x<2200):depth==1?(x>0&&x<=12):(x>0&&x<=31);
}
bool newest(const Candidate& a,const Candidate& b){
    return a.modified==b.modified?a.path<b.path:a.modified>b.modified;
}

struct Discovery {
    const std::atomic_bool& cancelled;
    qint64 cutoff;
    const QHash<QString,FileState>& previous;
    Format format;
    QVector<Candidate> files;
    void list(const QString& dir,int depth){
        if(cancelled.load()||!localDirectory(dir))return;
        QDirIterator it(dir,QDir::NoDotAndDotDot|QDir::NoSymLinks|QDir::Files|QDir::Dirs);
        while(!cancelled.load()&&it.hasNext()){
            it.next();
            const auto name=it.fileName();
            if(format==Format::Claude){
                if(!depth){
                    if(name.size()<260&&it.fileInfo().isDir())list(it.filePath(),1);
                    continue;
                }
                if(!name.endsWith(u".jsonl")||name.startsWith(u"agent-")||
                   !validId(QStringView(name).chopped(6)))continue;
            }else if(depth<3&&calendarPart(name,depth)){
                if(it.fileInfo().isDir())list(it.filePath(),depth+1);
                continue;
            }
            if(format==Format::Codex&&(!name.startsWith(u"rollout-")||!name.endsWith(u".jsonl")))continue;
            const auto info=it.fileInfo();
            if(!info.isFile()||info.isSymLink()||info.isJunction())continue;
            const auto path=it.filePath();
            auto m=info.lastModified().toMSecsSinceEpoch();
            // Don't age out an active writer just because its directory entry
            // still has the timestamp from when the file was opened.
            const auto live=previous.constFind(path);
            if(live!=previous.cend())m=qMax(m,live->row.lastActivity);
            if(m<cutoff)continue;
            files.append(Candidate{path,m});
            if(files.size()==maxRecent*2){
                std::sort(files.begin(),files.end(),newest);
                files.resize(maxRecent);
            }
        }
    }
};
int rankOf(State s){
    if(waiting(s))return 0;
    if(s==State::Running)return 1;
    if(terminal(s))return 2;
    return 3;
}
} // namespace

struct ProgressIndex::Cache {
    QString root;
    Format format=Format::Codex;
    QHash<QString,FileState> files;
    QHash<QString,int> numbers;
    SessionCatalog catalog;
    bool discover=false;
};
ProgressIndex::ProgressIndex(QString dir,Format format):cache_(std::make_unique<Cache>()){
    cache_->format=format;cache_->discover=dir.isEmpty();
    cache_->root=QDir::cleanPath(QDir::fromNativeSeparators(dir));
}
ProgressIndex::~ProgressIndex()=default;
ProgressBatch ProgressIndex::scan(qint64 now){
    ProgressBatch out;
    auto& v=out.view;v.nowMs=now;
    if(cancelled_.load())return out;
    if(cache_->discover&&(cache_->root.isEmpty()||!localDirectory(cache_->root)))
        cache_->root=agentRoot(cache_->format);
    if(!localDirectory(cache_->root)){
        cache_->files.clear();cache_->numbers.clear();cache_->catalog={};return out;
    }
    out.available=true;
    QHash<QString,Row> latest;
    if(cache_->format!=Format::Codex&&cache_->format!=Format::Claude){
        cache_->catalog.collect(cache_->format,cache_->root,now,out,latest,cancelled_);
    }else{
    Discovery recentFiles{cancelled_,now-recent,cache_->files,cache_->format,{}};
    recentFiles.list(cache_->root,0);
    auto& candidates=recentFiles.files;
    std::sort(candidates.begin(),candidates.end(),newest);
    if(candidates.size()>maxRecent)candidates.resize(maxRecent);

    QHash<QString,FileState> next;
    for(const auto& c:std::as_const(candidates)){
        if(cancelled_.load())return {};
        auto f=cache_->files.take(c.path);
        f.format=cache_->format;
        if(!updateFile(c,f,now,out,cancelled_))continue;
        next.insert(c.path,f);
        auto r=f.row;
        if(f.excluded||r.key.chat.isEmpty()||r.lastActivity<=0||now-r.lastActivity>=recent||
           r.lastActivity>now+60000)continue;
        if(r.project.isEmpty())r.project=QStringLiteral("本地项目");
        if(now-r.limitsAt>=recent||(r.primaryReset>0&&r.primaryReset<=now/1000))r.primaryLeft=-1;
        if(now-r.limitsAt>=recent||(r.secondaryReset>0&&r.secondaryReset<=now/1000))r.secondaryLeft=-1;
        if(!terminal(r.state)&&now-r.lastActivity>=quietLimit){
            r.state=State::Unknown;r.activity=Activity::None;r.since.reset();
        }
        auto pos=latest.constFind(r.key.chat);
        if(pos==latest.cend()||r.lastActivity>pos->lastActivity)latest.insert(r.key.chat,r);
    }
    cache_->files.swap(next);
    if(cache_->format==Format::Codex)cache_->catalog.titles(cache_->root,latest);
    }
    for(const auto& row:std::as_const(latest))v.rows.append(row);
    std::sort(v.rows.begin(),v.rows.end(),[](const Row& a,const Row& b){
        if(rankOf(a.state)!=rankOf(b.state))return rankOf(a.state)<rankOf(b.state);
        if(a.lastActivity!=b.lastActivity)return a.lastActivity>b.lastActivity;
        return a.key.chat<b.key.chat;
    });

    // Stable disambiguation follows the actual title, not the project folder.
    const auto bucket=[](const Row& r){return r.title.isEmpty()?QStringLiteral("_untitled_"):r.title;};
    QHash<QString,QSet<int>> reserved;
    QHash<QString,int> counts;
    for(auto& r:v.rows){
        ++counts[bucket(r)];
        const int n=cache_->numbers.value(r.key.chat);
        if(n>0&&!reserved[bucket(r)].contains(n)){r.number=n;reserved[bucket(r)].insert(n);}
    }
    cache_->numbers.clear();
    for(auto& r:v.rows){
        if(!r.number){
            r.number=1;while(reserved[bucket(r)].contains(r.number))++r.number;
            reserved[bucket(r)].insert(r.number);
        }
        cache_->numbers.insert(r.key.chat,r.number);
        r.numbered=counts.value(bucket(r))>1;
        if(!v.primary)v.primary=r.key;
        v.running+=int(r.state==State::Running);
        v.waiting+=int(waiting(r.state));
        v.done+=int(r.state==State::Done);
    }
    return out;
}

ProgressPoller::ProgressPoller(std::function<void(ProgressBatch)> deliver,Format format)
    :index_(std::make_shared<ProgressIndex>(QString{},format)),deliver_(std::move(deliver)){
    timer_.setInterval(5000);
    connect(&timer_,&QTimer::timeout,this,[this]{request();});
    timer_.start();
    QTimer::singleShot(0,this,[this]{request();});
}
ProgressPoller::~ProgressPoller(){index_->cancel();}
void ProgressPoller::request(){
    if(pending_)return;
    pending_=true;
    auto* watcher=new QFutureWatcher<ProgressBatch>(this);
    connect(watcher,&QFutureWatcher<ProgressBatch>::finished,this,[this,watcher]{
        pending_=false;watcher->deleteLater();
        if(!watcher->isCanceled()){
            const auto deliver=deliver_;
            if(deliver)deliver(watcher->result());
        }
    });
    QPromise<ProgressBatch> promise;
    watcher->setFuture(promise.future());
    // No UI pointers on the worker. Destroying the watcher drops late results.
    QThreadPool::globalInstance()->start([index=index_,p=std::move(promise)]()mutable{
        p.start();
        p.addResult(index->scan(QDateTime::currentMSecsSinceEpoch()));
        p.finish();
    });
}
} // namespace studio::rail
