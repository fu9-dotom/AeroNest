#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "SessionCatalog.hpp"
#include <windows.h>
#include <shobjidl.h>
#include <winsqlite/winsqlite3.h>
#include <wrl/client.h>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <utility>

namespace studio::rail {
QString sessionTitle(QString s){
    if(s.size()>4096)return {};
    QString out;
    for(auto c:std::as_const(s)){
        if(out.size()>=120)break;
        if(c.isSpace())out+=u' ';
        else if(c.category()!=QChar::Other_Control&&c.category()!=QChar::Other_Format)out+=c;
    }
    if(!out.isEmpty()&&out.back().isHighSurrogate())out.chop(1);
    out=out.simplified();
    if(out.contains("<environment_context",Qt::CaseInsensitive)||out.contains("<user_request",Qt::CaseInsensitive)||
       out.startsWith("# AGENTS.md",Qt::CaseInsensitive)||out.startsWith("<")||out.startsWith("```")||out.startsWith("file:",Qt::CaseInsensitive)||out.startsWith("https://",Qt::CaseInsensitive)||
       out.startsWith("http://",Qt::CaseInsensitive)||out.startsWith("\\\\")||
       (out.size()>2&&out[1]==':'&&(out[2]=='\\'||out[2]=='/')))return {};
    return out;
}

namespace {
constexpr qint64 recent=30*60*1000, quiet=10*60*1000;
bool regular(const QString& path){
    if(!QDir::isAbsolutePath(path)||!localDirectory(QFileInfo(path).absolutePath()))return false;
    const auto bits=GetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str());
    return bits!=INVALID_FILE_ATTRIBUTES&&!(bits&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE));
}
QString marker(const QString& f){
    if(!regular(f))return QStringLiteral("-");
    const QFileInfo info(f);
    return QString::number(info.size())+":"+QString::number(info.lastModified().toMSecsSinceEpoch());
}
QString dbMarker(const QString& f){return marker(f)+"/"+marker(f+"-wal");}
QString portableHermes(){
    // Query only the canonical desktop shortcut in read-only mode. Never resolve or run it.
    const auto f=QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)+"/Hermes Agent.lnk";
    if(!regular(f))return {};
    const auto init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)return {};
    QString result;
    {
        Microsoft::WRL::ComPtr<IShellLinkW> link;
        Microsoft::WRL::ComPtr<IPersistFile> storage;
        wchar_t target[2048]={};
        if(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))&&
           SUCCEEDED(link.As(&storage))&&SUCCEEDED(storage->Load(QDir::toNativeSeparators(f).toStdWString().c_str(),STGM_READ))&&
           link->GetPath(target,2048,nullptr,SLGP_RAWPATH)==S_OK){
            const auto exe=QDir::cleanPath(QDir::fromNativeSeparators(QString::fromWCharArray(target)));
            if(exe.endsWith("/Hermes Agent CN Desktop.exe",Qt::CaseInsensitive)&&regular(exe)){
                auto root=QFileInfo(exe).absolutePath()+"/data/hermes-home";
                if(regular(root+"/state.db"))result=root;
            }
        }
    }
    if(SUCCEEDED(init))CoUninitialize();
    return result;
}
QString configured(const char* name){
    auto v=QDir::fromNativeSeparators(qEnvironmentVariable(name));
    if(v.isEmpty())return {};
    return QDir::isAbsolutePath(v)?QDir::cleanPath(v):QStringLiteral("-"); // Never relative to the app.
}
struct Database {
    sqlite3* handle=nullptr;
    QElapsedTimer time;
    const std::atomic_bool* cancel=nullptr;
    explicit Database(const QString& path,const std::atomic_bool* background=nullptr):cancel(background){
        if(!regular(path))return;
        // Read a live WAL only when the producer has already opened both sidecars.
        // In other cases immutable reads never create a journal, WAL or SHM file.
        const bool wal=regular(path+"-wal")&&regular(path+"-shm");
        const auto url=QUrl::fromLocalFile(path).toEncoded()+(wal?"?mode=ro":"?mode=ro&immutable=1");
        sqlite3* temp=nullptr;
        if(sqlite3_open_v2(url.constData(),&temp,SQLITE_OPEN_URI|SQLITE_OPEN_READONLY|SQLITE_OPEN_NOMUTEX,nullptr)!=SQLITE_OK){
            if(temp)sqlite3_close(temp);
            return;
        }
        handle=temp;
        sqlite3_limit(handle,SQLITE_LIMIT_LENGTH,2*1024*1024);
        sqlite3_exec(handle,"PRAGMA temp_store=MEMORY; PRAGMA query_only=ON; PRAGMA trusted_schema=OFF;",nullptr,nullptr,nullptr);
        time.start();
        sqlite3_progress_handler(handle,1024,[](void* p)->int{
            auto& db=*static_cast<Database*>(p);
            // A cold multi-megabyte index needs more time than a single live
            // lookup. Only background reads get the larger, cancellable budget.
            if(db.cancel)return db.cancel->load()||db.time.elapsed()>2500;
            return db.time.elapsed()>120;
        },this);
    }
    ~Database(){if(handle)sqlite3_close(handle);}
    Database(const Database&)=delete;
    Database& operator=(const Database&)=delete;
};
struct Query {
    sqlite3_stmt* stmt=nullptr;
    Query(Database& db,const char* sql){
        if(db.handle&&sqlite3_prepare_v2(db.handle,sql,-1,&stmt,nullptr)!=SQLITE_OK)stmt=nullptr;
    }
    Query(Database& db,const QByteArray& sql):Query(db,sql.constData()){}
    ~Query(){if(stmt)sqlite3_finalize(stmt);}
    Query(const Query&)=delete;
    bool bind(const QString& id){
        if(!stmt)return false;
        sqlite3_reset(stmt);
        auto bytes=id.toUtf8();
        return sqlite3_bind_text(stmt,1,bytes.constData(),int(bytes.size()),SQLITE_TRANSIENT)==SQLITE_OK;
    }
    int status=SQLITE_OK;
    bool next(){return stmt&&(status=sqlite3_step(stmt))==SQLITE_ROW;}
    QString text(int i)const{
        const auto* p=sqlite3_column_text(stmt,i);
        const auto n=sqlite3_column_bytes(stmt,i);
        return p&&n>0&&n<=4096?QString::fromUtf8(reinterpret_cast<const char*>(p),n):QString{};
    }
    qint64 num(int i)const{
        return sqlite3_column_type(stmt,i)==SQLITE_NULL?-1:sqlite3_column_int64(stmt,i);
    }
    qint64 millis(int i)const{
        const auto v=sqlite3_column_double(stmt,i);
        if(v<1||v>1.e13)return 0;
        return qint64(v<1.e11?v*1000.:v);
    }
};
QString chooseDB(const QString& home){
    // A specific major-version mismatch is not a reason to touch other DBs.
    for(int i=8;i>=1;--i){
        const auto f=home+"/state_"+QString::number(i)+".sqlite";
        if(regular(f))return f;
    }
    return {};
}
void setFolder(Row& r,QString folder){
    folder=QDir::fromNativeSeparators(folder);
    if(folder.startsWith("file:///"))folder=QUrl(folder).toLocalFile();
    if(folder.size()<4||folder.size()>1024||!folder.front().isLetter()||
       folder[1]!=':'||folder[2]!='/'||folder.indexOf(':',2)>=0||folder.contains(QChar::Null))return;
    folder=QDir::cleanPath(folder);
    const auto leaf=folder.section('/',-1);
    if(!validProjectAlias(leaf))return;
    r.folder=folder;r.project=leaf;
}
qint64 safeTokens(qint64 x){return x>=0&&x<=10000000000000LL?x:-1;}
bool recentTime(qint64 stamp,qint64 now,qint64 span=recent){
    return stamp>0&&stamp<=now+60000&&now-stamp<span;
}
void append(QHash<QString,Row>& rows,Row r,QString id,QChar kind,qint64 now,qint64 span){
    if(!recentTime(r.lastActivity,now,span)||!validId(id))return;
    r.key={Source::Local,QString(kind)+"-"+id,QString::number(r.lastActivity)};
    if(r.project.isEmpty())r.project=QStringLiteral("未关联项目");
    r.title=sessionTitle(r.title);
    if(!terminal(r.state)&&now-r.lastActivity>=quiet)r.state=State::Unknown;
    if(r.state==State::Running)r.activity=Activity::Thinking;
    const auto key=r.key.chat;
    if(rows.size()<(span>recent?maxHistory:64)||rows.contains(key)){
        if(!rows.contains(key)||rows.value(key).lastActivity<=r.lastActivity)rows.insert(key,std::move(r));
    }
}
void antigravity(const QString& folder,qint64 now,QHash<QString,Row>& rows,qint64 span=recent){
    Database db(folder+"/conversation_summaries.db");
    Query q(db,"SELECT conversation_id, title, last_modified_time, status, workspace_uris, killed "
        "FROM conversation_summaries WHERE coalesce(parent_conversation_id,'')='' AND coalesce(nesting_depth,0)=0 "
        "ORDER BY last_modified_time DESC LIMIT 512");
    while(q.next()){
        auto stamp=q.text(2);if(stamp.size()>10&&stamp[10]==' ')stamp[10]='T';
        Row r;
        r.lastActivity=QDateTime::fromString(stamp,Qt::ISODateWithMs).toMSecsSinceEpoch();
        if(!recentTime(r.lastActivity,now,span))continue;
        r.title=q.text(1);
        const auto flag=q.text(3).toUpper();
        if(q.num(5)>0||flag.endsWith("_CANCELED")||flag.endsWith("_CANCELLED"))r.state=State::Interrupted;
        else if(flag.endsWith("_ERROR")||flag.endsWith("_FAILED"))r.state=State::Failed;
        else if(flag.contains("APPROVAL"))r.state=State::Approval;
        else if(flag.contains("WAITING")||flag.contains("USER_INPUT"))r.state=State::Input;
        else if(flag.endsWith("_RUNNING")||flag.endsWith("_STREAMING"))r.state=State::Running;
        else if(flag.endsWith("_IDLE")||flag.endsWith("_COMPLETED"))r.state=State::Done;
        else r.state=State::Unknown;
        auto uri=q.text(4);
        if(uri.startsWith("["))uri=QJsonDocument::fromJson(uri.toUtf8()).array().at(0).toString();
        setFolder(r,uri.section('\n',0,0).trimmed());
        append(rows,r,q.text(0),'i',now,span);
    }
}
void hermes(const QString& folder,qint64 now,QHash<QString,Row>& rows,qint64 span=recent){
    Database db(folder+"/state.db");
    Database ui(folder+"/desktop-ui.sqlite");
    Query names(ui,"SELECT title_override,workspace_path,archived FROM session_ui_state WHERE session_id=? LIMIT 1");
    Query lease(db,"SELECT expires_at FROM session_turn_leases WHERE conversation_id=? LIMIT 1");
    // Deliberately do not select message bodies, summaries, prompts or account details.
    Query modern(db,"SELECT id,title,cwd,model,started_at,last_activity_at,ended_at,end_reason,input_tokens,output_tokens "
       "FROM sessions WHERE coalesce(parent_session_id,'')='' AND NOT coalesce(archived,0) AND NOT coalesce(hidden,0) "
       "ORDER BY max(coalesce(last_activity_at,0),coalesce(ended_at,0),started_at) DESC LIMIT 512");
    Query older(db,"SELECT id,title,cwd,model,started_at,NULL,ended_at,end_reason,input_tokens,output_tokens "
       "FROM sessions WHERE coalesce(parent_session_id,'')='' ORDER BY started_at DESC LIMIT 512");
    auto& q=modern.stmt?modern:older;
    while(q.next()){
        Row r;
        const auto id=q.text(0);
        const auto ended=q.millis(6);
        r.lastActivity=std::max({q.millis(4),q.millis(5),ended});
        if(!recentTime(r.lastActivity,now,span))continue;
        r.title=q.text(1);setFolder(r,q.text(2));r.model=sessionTitle(q.text(3)).left(64);
        if(names.bind(id)&&names.next()){
            if(names.num(2)>0)continue;
            if(!names.text(0).trimmed().isEmpty())r.title=names.text(0);
            if(r.folder.isEmpty())setFolder(r,names.text(1));
        }
        const auto reason=q.text(7).toLower();
        if(lease.bind(id)&&lease.next()&&lease.millis(0)>now)r.state=State::Running;
        else if(ended>0&&reason.contains("error"))r.state=State::Failed;
        else if(ended>0&&(reason.contains("cancel")||reason.contains("interrupt")))r.state=State::Interrupted;
        else if(ended>0)r.state=State::Done;
        else r.state=State::Unknown; // A session left open isn't proof of a live turn.
        const qint64 in=safeTokens(q.num(8)),out=safeTokens(q.num(9));
        if(in>=0&&out>=0){
            r.sessionTokens=in+out;r.sessionInput=in;r.sessionOutput=out;
        }
        append(rows,r,id,'h',now,span);
    }
}
struct CachedSession {QString path; qint64 modified;};
QVector<CachedSession> projections(const QString& root,qint64 now,qint64 span=recent){
    QVector<CachedSession> files;
    const auto pc=root+"/storages/session_projcache";
    if(!localDirectory(pc))return {};
    QDirIterator versions(pc,QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks);
    int buckets=0,n=0;
    while(versions.hasNext()&&++buckets<=24){
        const auto dir=versions.next();
        if(!localDirectory(dir))continue;
        QDirIterator it(dir,{"*.json"},QDir::Files|QDir::NoSymLinks);
        while(it.hasNext()&&++n<=4096){
            const auto f=it.nextFileInfo();
            const auto when=f.lastModified().toMSecsSinceEpoch();
            if(recentTime(when,now,span)&&validId(f.completeBaseName())&&f.size()>0&&f.size()<=512*1024)
                files.push_back({f.absoluteFilePath(),when});
        }
    }
    std::sort(files.begin(),files.end(),[](auto& a,auto& b){return a.modified>b.modified;});
    if(files.size()>64)files.resize(64);
    return files;
}
void deepseek(const QVector<CachedSession>& files,qint64 now,QHash<QString,Row>& rows,
        ProgressBatch& batch,const std::atomic_bool& cancelled,qint64 span=recent){
    // DSH v4 projects structured fields into a cache. Don't decompress or replay its event log.
    for(const auto& item:files){
        if(cancelled.load()||batch.bytes>=4*1024*1024)break;
        QFile f(item.path);
        if(!regular(item.path)||!f.open(QIODevice::ReadOnly))continue;
        const auto bytes=f.read(512*1024);
        batch.bytes+=bytes.size();++batch.reads;
        if(!f.atEnd())continue;
        const auto record=QJsonDocument::fromJson(bytes).object()["record"].toObject();
        auto meta=record["identity"].toObject();
        auto obj=record["rows"].toObject();
        auto val=[&](const char* key)->QJsonValue{return obj.value(key).toObject().value("val");};
        if(obj.isEmpty()||val("sessionListMetadata").toObject()["blank"].toBool()||
           !val("subagent").toObject()["identity"].toObject().isEmpty())continue;
        Row r;
        r.lastActivity=val("timeContext").toObject()["lastMessageTime"].toInteger();
        if(!r.lastActivity)r.lastActivity=val("sessionListMetadata").toObject()["lastPromptAt"].toInteger();
        auto turn=val("turnBoundary").toObject();
        auto step=turn["lastStepBoundary"].toObject()["kind"].toString();
        if(turn["openTurnStartSeq"].isDouble())r.lastActivity=qMax(item.modified,r.lastActivity);
        if(!recentTime(r.lastActivity,now,span))continue;
        r.title=val("title").toString();
        setFolder(r,val("workingDirectory").toString(meta["cwd"].toString()));
        r.model=sessionTitle(val("modelSelection").toObject()["lastUsed"].toObject()["model"].toString()).left(64);
        auto active=val("userQuestions").toObject()["questions"].toObject()["active"];
        if(!active.toArray().isEmpty()||!active.toObject().isEmpty())r.state=State::Input;
        else if(turn["openTurnStartSeq"].isDouble())r.state=State::Running;
        else if(step=="error")r.state=State::Failed;
        else if(step=="cancel"||step=="abort")r.state=State::Interrupted;
        else if(step=="end")r.state=State::Done;
        else r.state=State::Unknown;
        const auto pressure=val("contextPressure").toObject();
        const qint64 used=pressure["pressureTokens"].toInteger(-1),window=pressure["contextWindow"].toInteger(-1);
        if(window>0&&used>=0)r.contextPercent=qRound(qMin(100.,100.*used/window));
        const auto total=val("tokenUsage").toObject()["totals"].toObject();
        if(!total.isEmpty()){
            qint64 sum=0;bool measured=false;
            for(auto field:{"uncachedInputTokens","outputTokens","cacheReadTokens","cacheWriteTokens"}){
                const auto n=safeTokens(total[field].toInteger(-1));
                if(n>=0){measured=true;sum+=n;}
            }
            if(measured){
                r.sessionTokens=sum;
                const auto output=safeTokens(total["outputTokens"].toInteger(-1));
                if(output>=0){r.sessionInput=sum-output;r.sessionOutput=output;}
                r.sessionCached=safeTokens(total["cacheReadTokens"].toInteger(-1));
            }
        }
        append(rows,r,QFileInfo(item.path).completeBaseName(),'d',now,span);
    }
}
} // namespace

QString agentRoot(Format format){
    const auto home=QDir::homePath();
    const auto var=[](const char* key,const QString& fallback){
        const auto s=configured(key);return s.isEmpty()?fallback:s;
    };
    if(format==Format::Claude)return var("CLAUDE_CONFIG_DIR",home+"/.claude")+"/projects";
    if(format==Format::Codex)return var("CODEX_HOME",home+"/.codex")+"/sessions";
    if(format==Format::Antigravity)return var("ANTIGRAVITY_HOME",var("GEMINI_CLI_HOME",home)+"/.gemini/antigravity");
    if(format==Format::DeepSeek)return var("DSH_HOME",home+"/.dsh");
    auto root=configured("HERMES_HOME");
    if(!root.isEmpty())return root;
    root=portableHermes();
    if(!root.isEmpty())return root;
    root=home+"/.hermes";
    if(regular(root+"/state.db"))return root;
    return configured("LOCALAPPDATA")+"/hermes";
}

void SessionCatalog::titles(const QString& sessions,QHash<QString,Row>& rows){
    if(rows.isEmpty()){signature.clear();completeIndex.clear();names.clear();return;}
    const auto home=QFileInfo(sessions).absolutePath(),index=home+"/session_index.jsonl";
    QStringList ids=rows.keys();ids.sort();
    const auto indexVersion=ids.join('|')+"@"+marker(index);
    // A changing activity database must not reparse an unchanged complete title index.
    const auto database=completeIndex==indexVersion?QString{}:chooseDB(home);
    const auto sig=database.isEmpty()?indexVersion:indexVersion+"@"+database+dbMarker(database);
    if(sig!=signature){
        names.clear();signature=sig;completeIndex.clear();
        QFile f(index);
        if(regular(index)&&f.open(QIODevice::ReadOnly)){
            constexpr qint64 bound=2*1024*1024;
            if(f.size()>bound&&f.seek(f.size()-bound))f.readLine(8192);
            const auto data=f.read(bound);
            // The index is append-only. Keep metadata only for visible, recent IDs.
            for(const auto& line:data.split('\n')){
                if(line.size()>8192||!line.contains("\"thread_name\""))continue;
                const auto o=QJsonDocument::fromJson(QByteArray::fromRawData(line.data(),line.size())).object();
                auto id=o["id"].toString();
                if(rows.contains(id)&&o["thread_name"].isString()){
                    const auto title=sessionTitle(o["thread_name"].toString());
                    if(title.isEmpty())names.remove(id);
                    else names.insert(id,title);
                }
            }
        }
        if(names.size()==rows.size()){completeIndex=indexVersion;signature=indexVersion;}
        else if(!database.isEmpty()){
            Database db(database);
            Query both(db,"SELECT coalesce(nullif(name,''),title) FROM threads WHERE id=? AND archived=0 LIMIT 1");
            Query older(db,"SELECT title FROM threads WHERE id=? AND archived=0 LIMIT 1");
            auto& q=both.stmt?both:older;
            for(const auto& id:std::as_const(ids)){
                if(names.contains(id)||!q.bind(id))continue;
                if(q.next()){
                    const auto title=sessionTitle(q.text(0));
                    if(!title.isEmpty())names.insert(id,title);
                }else signature.clear(); // retry a missing, busy or just-created thread on the next tick
            }
        }
    }
    for(auto it=rows.begin();it!=rows.end();++it)
        if(names.contains(it.key()))it->title=names.value(it.key());
}

void SessionCatalog::collect(Format format,const QString& root,qint64 now,ProgressBatch& out,
                           QHash<QString,Row>& rows,const std::atomic_bool& cancelled){
    const bool ag=format==Format::Antigravity,ds=format==Format::DeepSeek;
    const auto path=root+(ag?"/conversation_summaries.db":"/state.db");
    out.available=ds?localDirectory(root+"/storages/session_projcache"):regular(path);
    if(!out.available){signature.clear();extras.clear();refreshAt=0;return;}
    const auto files=ds?projections(root,now):QVector<CachedSession>{};
    auto sig=ds?QStringLiteral("dsh"):dbMarker(path);
    if(format==Format::Hermes)sig+=dbMarker(root+"/desktop-ui.sqlite");
    for(const auto& f:files)sig+=f.path+QString::number(f.modified);
    // Usually a write changes the file marker. Revisit quiet databases for writers that
    // keep their WAL open. A current Hermes lease must still expire on the next tick.
    if(sig!=signature||(!ds&&(now>=refreshAt||now+15000<refreshAt))){
        extras.clear();signature=sig;
        if(ag)antigravity(root,now,extras);
        else if(ds)deepseek(files,now,extras,out,cancelled);
        else hermes(root,now,extras);
        refreshAt=now+15000;
        if(format==Format::Hermes&&!extras.isEmpty())refreshAt=now+5000;
        if(ds&&!files.isEmpty()&&extras.isEmpty()&&out.reads==0)signature.clear();
    }
    for(auto it=extras.begin();it!=extras.end();){
        if(!recentTime(it->lastActivity,now)){it=extras.erase(it);continue;}
        auto r=it.value();++it;
        if(!terminal(r.state)&&now-r.lastActivity>=quiet){r.state=State::Unknown;r.activity=Activity::None;}
        rows.insert(r.key.chat,r);
    }
}

namespace {
qint64 indexedTime(const QJsonValue& value){
    if(value.isString()){
        const auto str=value.toString();
        const auto when=QDateTime::fromString(str,Qt::ISODateWithMs);
        if(when.isValid())return when.toMSecsSinceEpoch();
        bool ok=false;const auto v=str.toLongLong(&ok);
        return ok?indexedTime(QJsonValue(v)):0;
    }
    auto n=value.toInteger();
    if(n<1||n>10000000000000LL)return 0;
    return n<100000000000LL?n*1000:n;
}
void codexHistory(History& out,qint64 now,const std::atomic_bool& stopped,bool* unavailable){
    const auto home=QFileInfo(agentRoot(Format::Codex)).absolutePath();
    if(!localDirectory(home))return;
    // Do not infer titles from initial prompts. The thread table, when
    // present, is authoritative about archived conversations.
    const auto state=chooseDB(home);
    const auto path=home+"/session_index.jsonl";
    QHash<QString,SessionNote> index;
    QFile f(path);
    if(regular(path)&&f.open(QIODevice::ReadOnly)){
        constexpr qint64 cap=2*1024*1024;
        if(f.size()>cap){
            if(!f.seek(f.size()-cap)){if(unavailable)*unavailable=true;return;}
            f.readLine(8192);
        }
        const auto tail=f.read(cap);
        for(const auto& line:tail.split('\n')){
            if(stopped.load())return;
            if(line.size()>8192||!line.contains("\"thread_name\""))continue;
            const auto o=QJsonDocument::fromJson(line).object();
            const auto id=o["id"].toString();
            if(!validId(id))continue;
            auto title=sessionTitle(o["thread_name"].toString());
            index.insert(id,{'c',id,{},title,indexedTime(o["updated_at"])});
        }
    }
    auto fallback=[&]{
        for(const auto& note:std::as_const(index))
            if(recentTime(note.updated,now,monthMs))out.append(note);
    };
    if(state.isEmpty()){fallback();return;}
    Database db(state,&stopped);
    // Project only named metadata columns. Thread schemas span multiple desktop
    // releases. Filter internal records BEFORE the limit, not after the query.
    QSet<QString> columns;
    Query fields(db,"PRAGMA table_info(threads)");
    while(fields.next())columns.insert(fields.text(1));
    if(fields.status!=SQLITE_DONE){
        if(unavailable)*unavailable=true;
        return;
    }
    if(!columns.contains("id")||(!columns.contains("updated_at")&&!columns.contains("updated_at_ms"))){
        fallback();return;
    }
    auto col=[&](const char* key){return columns.contains(QLatin1String(key))?QByteArray(key):QByteArray("NULL");};
    const auto raw="coalesce(nullif("+col("updated_at_ms")+",0),"+col("updated_at")+")";
    // Older databases store seconds; some upgraded databases contain both.
    // Normalize and bound the time range before sorting or limiting the rows.
    const auto stampSql="(CASE WHEN "+raw+"<100000000000 THEN "+raw+"*1000 ELSE "+raw+" END)";
    QByteArray sql="SELECT id,"+col("name")+","+col("title")+","+col("cwd")+","+stampSql+","+
                   col("model")+","+col("tokens_used")+" FROM threads WHERE "+stampSql+">?1 AND "+stampSql+"<=?2";
    if(columns.contains("archived"))sql+=" AND coalesce(archived,0)=0";
    for(const char* field:{"source","thread_source"}){
        if(!columns.contains(QLatin1String(field)))continue;
        for(const char* tag:{"subagent","sub_agent","internal"})
            sql+=" AND coalesce("+QByteArray(field)+",'') NOT LIKE '%"+tag+"%'";
    }
    if(columns.contains("agent_path"))sql+=" AND coalesce(agent_path,'')=''";
    if(columns.contains("parent_thread_id"))sql+=" AND coalesce(parent_thread_id,'')=''";
    sql+=" ORDER BY 5 DESC LIMIT 512";
    Query q(db,sql);
    if(!q.stmt||sqlite3_bind_int64(q.stmt,1,now-monthMs)!=SQLITE_OK||
       sqlite3_bind_int64(q.stmt,2,now+60000)!=SQLITE_OK){
        if(unavailable)*unavailable=true;
        return;
    }
    while(!stopped.load()&&q.next()){
        const auto stamp=q.millis(4);
        if(!recentTime(stamp,now,monthMs))continue;
        const auto id=q.text(0);
        if(!validId(id))continue;
        Row row;setFolder(row,q.text(3));
        auto title=sessionTitle(q.text(1));
        if(title.isEmpty())title=index.value(id).title;
        if(title.isEmpty())title=sessionTitle(q.text(2));
        out.append({'c',id,row.project,title,stamp,sessionTitle(q.text(5)).left(64),safeTokens(q.num(6))});
    }
    if(q.status!=SQLITE_DONE&&!stopped.load()&&unavailable)*unavailable=true;
}
// Some Claude Code installations have no sessions-index.json. In that case
// use only the session envelope and explicit titles, never a message as a name.
void claudeFiles(History& out,const QString& dir,qint64 now,const std::atomic_bool& stop,qint64& budget){
    QDirIterator it(dir,{"*.jsonl"},QDir::Files|QDir::NoSymLinks);
    while(!stop.load()&&budget>0&&it.hasNext()&&out.size()<2*maxHistory){
        const auto info=it.nextFileInfo();
        const auto id=info.completeBaseName();
        const auto when=info.lastModified().toMSecsSinceEpoch();
        if(!validId(id)||id.startsWith("agent-")||!recentTime(when,now,monthMs)||!regular(info.filePath()))continue;
        QFile f(info.filePath());if(!f.open(QIODevice::ReadOnly))continue;
        auto size=qMin<qint64>(budget,16384);
        const auto head=f.read(size);budget-=head.size();
        QByteArray tail;
        if(f.size()>head.size()&&budget>0){
            auto n=std::min<qint64>({budget,16384,f.size()-head.size()});
            if(f.seek(f.size()-n))tail=f.read(n);
            budget-=tail.size();
        }
        Row r;bool skip=false,matched=false;
        for(const auto& line:(head+"\n"+tail).split('\n')){
            if(!line.contains("\"sessionId\""))continue;
            const auto obj=QJsonDocument::fromJson(line).object();
            if(obj["sessionId"].toString()!=id)continue;
            matched=true;
            if(obj["isSidechain"].toBool()||obj["archived"].toBool()){skip=true;break;}
            if(r.project.isEmpty())setFolder(r,obj["cwd"].toString());
            const auto title=sessionTitle(obj["customTitle"].toString(obj["aiTitle"].toString()));
            if(!title.isEmpty())r.title=title;
            if(obj["type"].toString()=="assistant")
                r.model=sessionTitle(obj["message"].toObject()["model"].toString()).left(64);
        }
        if(matched&&!skip)out.append({'a',id,r.project,r.title,when,r.model});
    }
}
void claudeHistory(History& out,qint64 now,const std::atomic_bool& stopped){
    const auto root=agentRoot(Format::Claude);
    if(!localDirectory(root))return;
    QDirIterator dirs(root,QDir::Dirs|QDir::NoSymLinks|QDir::NoDotAndDotDot);
    int scanned=0;
    qint64 remaining=4*1024*1024;
    while(!stopped.load()&&remaining>0&&dirs.hasNext()&&++scanned<=128){
        const auto dir=dirs.next();if(!localDirectory(dir))continue;
        const auto path=dir+"/sessions-index.json";
        if(!QFileInfo::exists(path)){claudeFiles(out,dir,now,stopped,remaining);continue;}
        QFile f(path);
        if(!regular(path)||f.size()>qMin<qint64>(remaining,1024*1024)||!f.open(QIODevice::ReadOnly))continue;
        const auto bytes=f.read(qMin<qint64>(remaining,1024*1024));
        remaining-=bytes.size();if(!f.atEnd())continue;
        const auto o=QJsonDocument::fromJson(bytes).object();
        const auto entries=o["entries"].toArray();
        for(const auto& value:entries){
            if(stopped.load())return;
            const auto it=value.toObject();
            const auto id=it["sessionId"].toString();
            const auto stamp=indexedTime(it["modified"]);
            if(it["isSidechain"].toBool()||it["archived"].toBool()||!validId(id)||!recentTime(stamp,now,monthMs))continue;
            Row r;
            setFolder(r,it["projectPath"].toString(o["originalPath"].toString()));
            auto title=sessionTitle(it["customTitle"].toString());
            if(title.isEmpty())title=sessionTitle(it["aiTitle"].toString(it["title"].toString()));
            out.append({'a',id,r.project,title,stamp});
        }
    }
}
} // namespace

History titleHistory(QString providers,qint64 now,const std::atomic_bool& cancelled,bool* unavailable){
    if(unavailable)*unavailable=false;
    History out;
    if(cancelled.load())return {};
    if(providers.contains('c'))codexHistory(out,now,cancelled,unavailable);
    if(!cancelled.load()&&providers.contains('a'))claudeHistory(out,now,cancelled);
    for(auto id:QStringLiteral("ihd")){
        if(cancelled.load())return {};
        if(!providers.contains(id))continue;
        QHash<QString,Row> rows;
        if(id=='i')antigravity(agentRoot(Format::Antigravity),now,rows,monthMs);
        else if(id=='h')hermes(agentRoot(Format::Hermes),now,rows,monthMs);
        else{
            ProgressBatch batch;
            deepseek(projections(agentRoot(Format::DeepSeek),now,monthMs),now,rows,batch,cancelled,monthMs);
        }
        for(const auto& r:std::as_const(rows))
            out.append({id,r.key.chat,r.project,r.title,r.lastActivity,r.model,r.sessionTokens});
    }
    return cancelled.load()?History{}:mergeTitles({},out,now);
}

History mergeTitles(const History& live,const History& titles,qint64 now){
    History result;
    QHash<QString,int> byChat;
    const auto take=[&](SessionNote note,bool current){
        if(note.agent.isNull()||note.chat.isEmpty()||!recentTime(note.updated,now,monthMs))return;
        note.title=sessionTitle(note.title);
        if(!validProjectAlias(note.project))note.project.clear();
        note.model=sessionTitle(note.model).left(64);note.tokens=safeTokens(note.tokens);
        const auto key=QString(note.agent)+":"+note.chat;
        const auto it=byChat.constFind(key);
        if(it==byChat.cend()){
            byChat.insert(key,int(result.size()));
            result.append(std::move(note));
            return;
        }
        auto& previous=result[it.value()];
        if(current||previous.updated<=note.updated){
            if(!note.project.isEmpty())previous.project=note.project;
            if(!note.title.isEmpty())previous.title=note.title;
            if(!note.model.isEmpty())previous.model=note.model;
            if(note.tokens>=0)previous.tokens=note.tokens;
            previous.updated=qMax(previous.updated,note.updated);
        }
    };
    for(const auto& item:titles)take(item,false);
    for(const auto& item:live)take(item,true);
    std::sort(result.begin(),result.end(),[](const SessionNote& a,const SessionNote& b){
        if(a.updated!=b.updated)return a.updated>b.updated;
        return a.agent==b.agent?a.chat<b.chat:a.agent<b.agent;
    });
    if(result.size()>maxHistory)result.resize(maxHistory);
    return result;
}
QString relativeTime(qint64 stamp,qint64 now){
    if(stamp<=0||now<=0)return {};
    const auto n=qMax<qint64>(0,now-stamp)/60000;
    if(!n)return QStringLiteral("刚刚");
    if(n<60)return QStringLiteral("%1 分钟前").arg(n);
    if(n<1440)return QStringLiteral("%1 小时前").arg(n/60);
    return QStringLiteral("%1 天前").arg(n/1440);
}

QVector<ProjectUsage> projectUsage(const View& view){
    QVector<ProjectUsage> result;
    QHash<QString,int> indices;
    QHash<QString,const Row*> newest;
    for(const auto& row:view.rows){
        if(row.key.source!=Source::Local||row.key.chat.isEmpty())continue;
        auto* current=newest.value(row.key.chat,nullptr);
        if(!current||current->lastActivity<row.lastActivity)newest.insert(row.key.chat,&row);
    }
    for(const auto& row:view.rows){
        if(newest.value(row.key.chat,nullptr)!=&row)continue;
        const auto folder=QDir::fromNativeSeparators(row.folder);
        const auto key=(folder.isEmpty()?"?"+row.project:QDir::cleanPath(folder)).toCaseFolded();
        if(!indices.contains(key)){
            indices.insert(key,int(result.size()));
            ProjectUsage group;
            group.id=key;group.name=row.project.isEmpty()?QStringLiteral("未关联项目"):row.project;
            group.folder=folder;result.append(group);
        }
        auto& p=result[indices.value(key)];++p.sessions;
        const auto tokens=safeTokens(row.sessionTokens);
        if(tokens>=0){
            p.tokens+=tokens;++p.measured;
            if(row.sessionInput>=0&&row.sessionOutput>=0&&row.sessionInput<=tokens&&row.sessionOutput<=tokens){
                ++p.splits;p.input+=row.sessionInput;p.output+=row.sessionOutput;
            }
            if(row.sessionCached>=0&&row.sessionCached<=tokens){++p.cacheCounts;p.cached+=row.sessionCached;}
        }
        else if(safeTokens(row.turnTokens)>=0){p.partial=true;p.tokens+=row.turnTokens;++p.measured;}
        else p.partial=true;
    }
    std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.tokens>b.tokens;});
    return result;
}
} // namespace studio::rail
