#include "rail/StatusTemplates.hpp"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSet>
#include <QQueue>
#include <cstdio>

using namespace studio::rail;
namespace {
using setup::kinds;
using setup::toolName;
int printPreview(const QStringList& args){
    QByteArray bytes;
    if(args.size()==2&&args.at(1)=="--preview-server")
        bytes=setup::server(QCoreApplication::applicationFilePath());
    else if(args.size()==3&&args.at(1)=="--preview-hooks")
        bytes=setup::hooks(args.at(2));
    if(bytes.isEmpty())return 2;
    return std::fwrite(bytes.constData(),1,size_t(bytes.size()),stdout)==size_t(bytes.size())?0:3;
}

QJsonObject describe(){
    const QJsonObject token{{"type","string"},{"pattern","^[A-Za-z0-9_-]{1,128}$"}};
    QJsonObject properties{
        {"event",QJsonObject{{"type","string"},{"enum",QJsonArray::fromStringList(kinds.keys())}}},
        {"chat",token},{"turn",token},
        {"project",QJsonObject{{"type","string"},{"minLength",1},{"maxLength",80}}}};
    return {{"name",toolName},{"description","Local status hint for configured main-turn hooks only; never send content."},
        {"inputSchema",QJsonObject{{"type","object"},{"properties",properties},
        {"required",QJsonArray{"event","chat","turn","project"}},{"additionalProperties",false}}}};
}

// Stateless with respect to the filesystem. Never wait for an acknowledgement, replay
// an event, print a task, make an approval decision, or accept a caller-supplied URL.
class Relay {
    QString channel_;
    QLocalSocket socket_;
    QHash<QString,QPair<QString,QString>> submitted_;
    // Bounded, process-local history; a late Submit must not steal the current turn.
    using Turn=QPair<QString,QString>;
    QSet<Turn> retired_;
    QQueue<Turn> recent_;
    void retire(const QString& chat,const QString& turn){
        constexpr qsizetype limit=4096;
        const Turn key{chat,turn};
        if(retired_.contains(key))return;
        if(recent_.size()>=limit)retired_.remove(recent_.dequeue());
        recent_.enqueue(key);retired_.insert(key);
    }
    qint64 serial_=0;
    bool initialized_=false, ready_=false;
    void forward(const QJsonObject& a){
        if(a.size()!=4)return;
        const QString kind=kinds.value(a.value("event").toString());
        if(kind.isEmpty())return;
        const QJsonObject out{{"chat",a.value("chat")},{"turn",a.value("turn")},
            {"project",a.value("project")},{"seq",++serial_},{"kind",kind}};
        auto bytes=QJsonDocument(out).toJson(QJsonDocument::Compact);
        const auto e=decode(bytes,Source::Hook);
        if(!e)return;
        const auto pair=qMakePair(e->turn,e->project);
        // A model attempt or a tool request alone is not evidence of a main turn.
        if(e->kind==Kind::Submit){
            const auto identity=qMakePair(e->chat,e->turn);
            const auto current=submitted_.constFind(e->chat);
            if(current!=submitted_.cend()&&current->first==e->turn){
                // A duplicate may recover from an initial failed connection, not relabel a turn.
                if(*current!=pair)return;
            }else{
                if((current==submitted_.cend()&&submitted_.size()>=256)||retired_.contains(identity))return;
                if(current!=submitted_.cend())retire(e->chat,current->first);
                submitted_.insert(e->chat,pair);
            }
        }else if(submitted_.value(e->chat)!=pair)return;
        if(e->kind==Kind::Interrupted){
            retire(e->chat,e->turn);submitted_.remove(e->chat);
        }

        if(socket_.state()!=QLocalSocket::ConnectedState){
            socket_.abort();
            socket_.connectToServer(channel_,QIODevice::ReadWrite);
            if(socket_.state()!=QLocalSocket::ConnectedState && !socket_.waitForConnected(12)){socket_.abort();return;}
        }
        bytes+='\n';
        if(socket_.bytesToWrite()>2*maxFrame || socket_.write(bytes)!=bytes.size()){
            socket_.abort();return;
        }
        socket_.flush();
        // The OS may need a scheduler tick to complete the first pipe write.
        // Leave it in flight: never block the hook or tear down a healthy connection.
    }
public:
    explicit Relay(QString channel): channel_(std::move(channel)){
        socket_.setReadBufferSize(1);
    }
    void handle(const QByteArray& message){
        const auto o=QJsonDocument::fromJson(message).object();
        if(o.value("jsonrpc")!="2.0")return;
        const auto method=o.value("method").toString();
        const auto id=o.value("id");
        if(id.isUndefined()){
            if(method=="notifications/initialized" && initialized_)ready_=true;
            return;
        }
        if(!id.isDouble() && !(id.isString() && validId(id.toString())))return;
        QJsonObject result;
        QJsonObject reply{{"jsonrpc","2.0"},{"id",id}};
        if(method=="initialize" && !initialized_){
            initialized_=true;
            result={{"protocolVersion","2025-11-25"},
                {"capabilities",QJsonObject{{"tools",QJsonObject{}}}},
                {"serverInfo",QJsonObject{{"name","aeronest-status"},{"version","1.0.0"}}}};
        }else if(method=="ping"){
            result={};
        }else if(ready_ && method=="tools/list"){
            result={{"tools",QJsonArray{describe()}}};
        }else if(ready_ && method=="tools/call" && o["params"].toObject()["name"]==toolName){
            forward(o["params"].toObject()["arguments"].toObject());
            result={{"content",QJsonArray{QJsonObject{{"type","text"},{"text","{}"}}}}};
        }else{
            reply["error"]=QJsonObject{{"code",-32601},{"message","Method not available"}};
        }
        if(!reply.contains("error"))reply["result"]=result;
        const auto bytes=QJsonDocument(reply).toJson(QJsonDocument::Compact);
        std::fwrite(bytes.constData(),1,size_t(bytes.size()),stdout);
        std::putchar('\n');std::fflush(stdout);
    }
};
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()>1&&args.at(1).startsWith("--preview-"))return printPreview(args);
    auto name=QString::fromLatin1(defaultPipe);
    if(argc==3 && QByteArray(argv[1])=="--channel"){
        name=QString::fromUtf8(argv[2]);
        if(name.size()>128 || !validId(QString(name).replace('.', '_')))return 2;
    }else if(argc!=1)return 2;
    Relay relay(name);
    QByteArray line;
    bool overflow=false;
    for(int c;(c=std::getchar())!=EOF;){
        if(c!='\n'){
            if(line.size()>=16384)overflow=true;
            else if(!overflow)line+=char(c);
            continue;
        }
        QCoreApplication::processEvents();
        if(!overflow && line.isValidUtf8())relay.handle(line);
        line.clear();overflow=false;
    }
    return 0;
}
