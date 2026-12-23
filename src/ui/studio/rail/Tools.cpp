#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include "Tools.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QtMath>
#include <cmath>
#include <algorithm>
#include <QSet>

namespace studio::rail {
namespace {
quint64 ticks(FILETIME t){return (quint64(t.dwHighDateTime)<<32)|t.dwLowDateTime;}
bool local(const QString& path,bool folder){
    if(path.size()<4||path.size()>1024||path[1]!=u':'||path[2]!=u'/'||
       !path[0].isLetter()||path.indexOf(':',2)>=0||path.contains(QChar::Null))return false;
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    auto type=GetDriveTypeW(native.substr(0,3).c_str());
    if(type!=DRIVE_FIXED&&type!=DRIVE_REMOVABLE&&type!=DRIVE_RAMDISK)return false;
    for(auto n=native.find(L'\\',3);;n=native.find(L'\\',n+1)){
        auto a=GetFileAttributesW(native.substr(0,n).c_str());
        if(a==INVALID_FILE_ATTRIBUTES||a&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE))return false;
        if(n==std::wstring::npos)return ((a&FILE_ATTRIBUTE_DIRECTORY)!=0)==folder;
        if(!(a&FILE_ATTRIBUTE_DIRECTORY))return false;
    }
}
QString readLine(const QString& path){
    if(!local(path,false))return {};
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>2048)return {};
    return QString::fromUtf8(file.readLine(2049)).trimmed();
}
QString gitPath(){
    // Never look for executables in the project/current working directory.
    for(const auto* prefix:{"ProgramW6432","ProgramFiles","LOCALAPPDATA"}){
        auto dir=QDir::fromNativeSeparators(qEnvironmentVariable(prefix));
        if(dir.isEmpty())continue;
        for(const auto* rel:{"/Git/cmd/git.exe","/Programs/Git/cmd/git.exe"}){
            auto name=QDir::cleanPath(dir+rel);
            if(local(name,false))return name;
        }
    }
    return {};
}
}

qint64 Focus::elapsed(qint64 now) const{
    return held_+(running?qMax<qint64>(0,now-since_):0);
}
QString Focus::display(qint64 now) const{
    const qint64 n=duration()?qMax<qint64>(0,duration()-elapsed(now)+999)/1000:elapsed(now)/1000;
    auto digits=[](qint64 n){return QString::number(n).rightJustified(2,'0');};
    return (n>=3600?digits(n/3600)+":":QString{})+digits(n/60%60)+":"+digits(n%60);
}
void Focus::reset(Mode m){mode=m;running=done=false;held_=since_=0;}
void Focus::toggle(qint64 now){
    if(done)reset(mode);
    if(running)held_=elapsed(now);
    else since_=now;
    running=!running;
}
bool Focus::tick(qint64 now){
    if(!running||!duration()||elapsed(now)<duration())return false;
    held_=duration();running=false;done=true;return true;
}

bool DevPorts::development(const QString& executable,quint16 port){
    // Exclude system, database and ephemeral listeners. Require both a known
    // development runtime and a user port; a port number alone is not a service.
    if(port<1024||port>=49152)return false;
    switch(port){
    case 1433:case 1521:case 2375:case 2376:case 3306:case 5432:case 6379:
    case 11211:case 27017:return false;
    }
    static const QStringList runtimes={"node","bun","deno","python","python3","pythonw",
        "uvicorn","gunicorn","flask","java","javaw","dotnet","iisexpress","php",
        "ruby","go","vite","next","ng","webpack","tsx","hugo","astro","caddy",
        "nginx","httpd","esbuild","quarkus","local-web-server","gradle","mix"};
    auto name=executable.toLower();
    if(name.endsWith(".exe"))name.chop(4);
    return runtimes.contains(name);
}

namespace {
QString devOwner(DWORD pid,DWORD session){
    DWORD ownerSession=0;
    if(!pid||!ProcessIdToSessionId(pid,&ownerSession)||ownerSession!=session)return {};
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!h)return {};
    wchar_t file[2048]{};
    DWORD size=DWORD(std::size(file));
    const auto ok=QueryFullProcessImageNameW(h,0,file,&size);
    CloseHandle(h);
    if(!ok)return {};
    auto name=QString::fromWCharArray(file,int(size)).section('\\',-1);
    if(name.endsWith(".exe",Qt::CaseInsensitive))name.chop(4);
    return name;
}
template<class Table,class Visit>
bool listeners(ULONG af,Visit visit){
    DWORD bytes=0;
    auto query=[&](void* dst){
        return GetExtendedTcpTable(dst,&bytes,FALSE,af,TCP_TABLE_OWNER_PID_LISTENER,0);
    };
    if(query(nullptr)!=ERROR_INSUFFICIENT_BUFFER)return false;
    for(int attempt=0;attempt<3&&bytes>=sizeof(DWORD)&&bytes<=4*1024*1024;++attempt){
        QByteArray buffer(int(bytes),Qt::Uninitialized);
        auto status=query(buffer.data());
        if(status==ERROR_INSUFFICIENT_BUFFER)continue;
        if(status!=NO_ERROR)return false;
        const auto* table=reinterpret_cast<const Table*>(buffer.constData());
        const auto count=table->dwNumEntries;
        if(count>(size_t(buffer.size())-offsetof(Table,table))/sizeof(table->table[0]))return false;
        for(DWORD n=0;n<count;++n)visit(table->table[n]);
        return true;
    }
    return false;
}
}

DevPorts DevPorts::collect(){
    DevPorts out;
    DWORD session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&session))return out;
    QHash<DWORD,QString> owners;
    QSet<quint64> seen;
    const auto include=[&](DWORD value,DWORD pid,bool v6){
        const auto port=ntohs(u_short(value));
        if(port<1024||port>=49152)return;
        const auto key=quint64(pid)<<16|port;
        if(seen.contains(key))return;
        if(!owners.contains(pid))owners.insert(pid,devOwner(pid,session));
        const auto name=owners.value(pid);
        if(!development(name,port))return;
        seen.insert(key);
        out.rows.push_back({port,quint32(pid),name,v6});
    };
    // Only an exact loopback or wildcard bind can be represented by the
    // copyable local address. Prefer IPv4 for dual-stack processes.
    const bool v4=listeners<MIB_TCPTABLE_OWNER_PID>(AF_INET,[&](const auto& r){
        if(!r.dwLocalAddr||ntohl(r.dwLocalAddr)==INADDR_LOOPBACK)include(r.dwLocalPort,r.dwOwningPid,false);
    });
    const bool v6=listeners<MIB_TCP6TABLE_OWNER_PID>(AF_INET6,[&](const auto& r){
        IN6_ADDR addr{};memcpy(&addr,r.ucLocalAddr,sizeof(addr));
        if(IN6_IS_ADDR_UNSPECIFIED(&addr)||IN6_IS_ADDR_LOOPBACK(&addr))include(r.dwLocalPort,r.dwOwningPid,true);
    });
    out.available=v4||v6;
    std::sort(out.rows.begin(),out.rows.end(),[](const auto& a,const auto& b){
        return a.number!=b.number?a.number<b.number:a.pid<b.pid;
    });
    return out;
}

Counters Counters::system(){
    Counters c;
    FILETIME a{},b{},d{};
    if(GetSystemTimes(&a,&b,&d)){c.idle=ticks(a);c.total=ticks(b)+ticks(d);}
    MEMORYSTATUSEX mem{};mem.dwLength=sizeof mem;
    if(GlobalMemoryStatusEx(&mem)){c.ram=mem.ullTotalPhys;c.available=mem.ullAvailPhys;}
    PMIB_IF_TABLE2 tbl=nullptr;
    if(GetIfTable2(&tbl)==NO_ERROR&&tbl){
        for(ULONG i=0;i<tbl->NumEntries;++i){
            const auto& link=tbl->Table[i];
            if(link.OperStatus!=IfOperStatusUp||link.Type==IF_TYPE_SOFTWARE_LOOPBACK||
               !link.InterfaceAndOperStatusFlags.HardwareInterface)continue;
            c.links.insert(link.InterfaceLuid.Value,{link.InOctets,link.OutOctets});
        }
        FreeMibTable(tbl);
    }
    return c;
}
Metrics Metrics::delta(const Counters& a,const Counters& b,qint64 ms){
    Metrics m;
    if(b.ram&&b.available<=b.ram)
        m.memory=QStringLiteral("%1 / %2 G").arg((b.ram-b.available)/1073741824.,0,'f',1)
                                          .arg(b.ram/1073741824.,0,'f',1);
    if(ms<200||ms>15000)return m;
    if(a.total&&b.total>a.total&&b.idle>=a.idle&&b.idle-a.idle<=b.total-a.total)
        m.cpu=qBound(0,qRound(100.*(1.-double(b.idle-a.idle)/double(b.total-a.total))),100);
    double in=0,out=0;bool ok=false;
    for(auto it=b.links.cbegin();it!=b.links.cend();++it){
        auto old=a.links.constFind(it.key());
        if(old==a.links.cend()||it->in<old->in||it->out<old->out)continue;
        in+=double(it->in-old->in);out+=double(it->out-old->out);ok=true;
    }
    if(ok&&in<1e16&&out<1e16){m.upload=qRound64(out*1000./ms);m.download=qRound64(in*1000./ms);}
    return m;
}
QString Metrics::speed(qint64 n){
    if(n<0)return QStringLiteral("—");
    double v=double(n);
    for(const char* unit:{"B/s","KB/s","MB/s","GB/s"}){
        if(v<1024.)return QString::number(v,'f',v<10.&&v!=double(n)?1:0)+" "+unit;
        v/=1024.;
    }
    return QStringLiteral("> 1 TB/s");
}

Repo Repo::head(const QString& folder){
    Repo r;
    auto path=QDir::cleanPath(QDir::fromNativeSeparators(folder));
    if(folder.isEmpty()||!local(path,true)){r.reason=QStringLiteral("选择本地仓库");return r;}
    for(int i=0;i<32&&path.size()>3;++i){
        QString git=path+"/.git";
        auto head=readLine(git+"/HEAD");
        if(head.isEmpty()){
            auto marker=readLine(git);
            if(marker.startsWith("gitdir: ")){
                auto dir=QDir::fromNativeSeparators(marker.mid(8));
                if(QDir::isRelativePath(dir))dir=path+"/"+dir;
                head=readLine(QDir::cleanPath(dir)+"/HEAD");
            }
        }
        if(!head.isEmpty()){
            if(head.startsWith("ref: refs/heads/"))r.branch=head.mid(16);
            else if(QRegularExpression("^(?:[0-9A-Fa-f]{40}|[0-9A-Fa-f]{64})$").match(head).hasMatch())
                r.branch="HEAD · "+head.left(8);
            if(!r.branch.isEmpty()){r.root=path;return r;}
            break;
        }
        if(QFileInfo::exists(git))break;
        path=path.left(path.lastIndexOf('/'));
    }
    r.reason=QStringLiteral("当前项目不是仓库");
    return r;
}

bool Repo::parse(QByteArrayView data,Repo& result){
    if(data.isEmpty()||data.size()>1024*1024)return false;
    Repo r;r.root=result.root;
    QByteArray raw=QByteArray::fromRawData(data.data(),data.size());
    QString oid;
    for(const auto& line:raw.split('\n')){
        if(line.isEmpty()||line.startsWith("! "))continue;
        if(line.startsWith("# branch.head "))r.branch=QString::fromUtf8(line.mid(14)).trimmed();
        else if(line.startsWith("# branch.oid "))oid=QString::fromLatin1(line.mid(13,8));
        else if(line.startsWith("# branch.ab ")){
            const auto fields=line.split(' ');
            if(fields.size()!=4)return false;
            bool ok=false;r.ahead=fields[2].toInt(&ok);if(!ok||r.ahead<0)return false;
            const int n=fields[3].toInt(&ok);if(!ok||n>0||n< -1000000000)return false;
            r.behind=-n;
        }else if(line.startsWith("# "))continue;
        else if(line.startsWith("? "))++r.untracked;
        else if(line.startsWith("u "))++r.conflicts;
        else if((line.startsWith("1 ")||line.startsWith("2 "))&&line.size()>4){
            r.staged+=line[2]!='.';r.changed+=line[3]!='.';
        }else return false;
    }
    if(r.branch.isEmpty())return false;
    if(r.branch==u"(detached)")r.branch=QStringLiteral("HEAD · ")+oid;
    r.detailed=true;result=r;return true;
}
Repo Repo::status(const QString& path){
    auto r=head(path);
    if(r.root.isEmpty())return r;
    const auto exe=gitPath();
    if(exe.isEmpty()){r.reason=QStringLiteral("未找到 Git for Windows");return r;}
    // The explicit, trusted-repository action runs on a worker, never blocks painting.
    QProcess p;
    QProcessEnvironment env;
    for(const char* key:{"SystemRoot","WINDIR","TEMP","TMP","USERPROFILE","LOCALAPPDATA","HOME","ProgramFiles"})
        if(qEnvironmentVariableIsSet(key))env.insert(key,qEnvironmentVariable(key));
    env.insert("PATH",QFileInfo(exe).absolutePath()+";"+qEnvironmentVariable("SystemRoot")+"/System32");
    env.insert("GIT_OPTIONAL_LOCKS","0");env.insert("GIT_TERMINAL_PROMPT","0");
    env.insert("GIT_CONFIG_NOSYSTEM","1");env.insert("GIT_CONFIG_GLOBAL","NUL");
    env.insert("GIT_ALLOW_PROTOCOL","");env.insert("GIT_NO_LAZY_FETCH","1");
    p.setProcessEnvironment(env);p.setWorkingDirectory(r.root);
    p.setStandardErrorFile(QProcess::nullDevice());p.setStandardInputFile(QProcess::nullDevice());
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a){a->flags|=CREATE_NO_WINDOW;});
    p.start(exe,{"--no-optional-locks","--no-pager","-c","core.fsmonitor=false","-c","core.untrackedCache=false",
                 "-c","core.hooksPath=NUL","status","--porcelain=v2","--branch","--ignore-submodules=all","--untracked-files=normal"});
    if(!p.waitForStarted(1000)||!p.waitForFinished(3000)){
        if(p.state()!=QProcess::NotRunning){p.kill();p.waitForFinished(300);}
        r.reason=QStringLiteral("读取超时");return r;
    }
    if(p.exitStatus()!=QProcess::NormalExit||p.exitCode()!=0||p.bytesAvailable()>1024*1024||
       !parse(p.read(1024*1024),r))r.reason=QStringLiteral("状态不可用");
    return r;
}
std::optional<QUrl> Translate::request(const QString& plain,bool toChinese){
    const auto q=plain.trimmed();
    if(q.isEmpty()||q.contains(QChar::Null)||q.toUtf8().size()>limit)return {};
    return QUrl::fromEncoded("https://api.mymemory.translated.net/get?q="+QUrl::toPercentEncoding(q)
                            +"&langpair="+(toChinese?"en%7Czh-CN":"zh-CN%7Cen"));
}
QString Translate::reply(QByteArrayView bytes){
    if(bytes.isEmpty()||bytes.size()>65536)return {};
    const auto doc=QJsonDocument::fromJson(QByteArray::fromRawData(bytes.data(),bytes.size())).object();
    if(doc.value("responseStatus").toVariant().toInt()!=200||doc["quotaFinished"].toBool())return {};
    return doc["responseData"].toObject()["translatedText"].toString().trimmed().left(4000);
}
} // namespace studio::rail
