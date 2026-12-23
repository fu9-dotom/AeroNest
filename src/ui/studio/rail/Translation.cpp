#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "Translation.hpp"
#include "Tools.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QTemporaryDir>
#include <QTimer>
#include <utility>

namespace studio::translation {
namespace {
QString failure(Engine e,int status){
    if(status==401||status==403)return QStringLiteral("服务拒绝了请求，请检查密钥或模型权限。");
    if(status==429||status==456)return QStringLiteral("当前服务限流或额度已用完。");
    if(status==408||status==504)return QStringLiteral("连接超时，请稍后重试。");
    if(status==404)return QStringLiteral("未找到接口或模型，请检查服务地址。");
    if(status>=300&&status<400)return QStringLiteral("服务地址发生重定向，请手动核对。");
    if(e==Engine::LmStudio)return QStringLiteral("请加载 LM Studio 模型并开启本地服务。");
    if(e==Engine::Ollama)return QStringLiteral("请检查 Ollama 服务和本地模型。");
    return traditional(e)?QStringLiteral("翻译未完成，请检查网络或切换服务。"):
           QStringLiteral("未收到完整译文，请检查网络、模型或服务地址。");
}
bool validKey(const QByteArray& s){
    if(s.isEmpty()||s.size()>1024)return false;
    for(auto ch:s)if(ch<33||ch>126)return false;
    return true;
}
QString localCliName(Engine e){
    if(e==Engine::ClaudeCli)return "claude";
    if(e==Engine::CodexCli)return "codex";
    if(e==Engine::GeminiCli)return "gemini";
    return {};
}
QString entryPoint(Engine e,const QFileInfo& file){
    const QString package=e==Engine::CodexCli?"@openai/codex/bin/codex.js":
        e==Engine::ClaudeCli?"@anthropic-ai/claude-code/cli.js":"@google/gemini-cli/dist/index.js";
    return QDir::toNativeSeparators(file.dir().filePath("node_modules/"+package));
}
QString nodeBinary(const QFileInfo& file){
    auto binary=file.dir().filePath("node.exe");
    if(!QFileInfo(binary).isFile())binary=QDir(qEnvironmentVariable("ProgramFiles")).filePath("nodejs/node.exe");
    return binary;
}
}
bool validProgram(Engine e,const QString& path){
    if(!cli(e)||path.isEmpty()||QDir::isRelativePath(path)||QDir::fromNativeSeparators(path).startsWith("//"))return false;
    const QFileInfo info(path);
    if(!info.isFile()||info.isSymLink()||info.completeBaseName().toLower()!=localCliName(e))return false;
    if(info.suffix().toLower()=="exe")return true;
    // For npm shims use the package's own entry point with node.exe. Never
    // pass the selected .cmd or any user text to a command interpreter.
    return info.suffix().toLower()=="cmd"&&QFileInfo(nodeBinary(info)).isFile()&&QFileInfo(entryPoint(e,info)).isFile();
}
QStringList commandLine(const Input& in){
    QStringList args;
    if(in.program.endsWith(".cmd",Qt::CaseInsensitive))args<<entryPoint(in.engine,QFileInfo(in.program));
    if(in.engine==Engine::ClaudeCli){
        args<<"-p"<<"--no-session-persistence"<<"--max-turns"<<"1"<<"--tools"<<""<<"--strict-mcp-config"
            <<"--setting-sources"<<"project"<<"--output-format"<<"text"<<"--system-prompt"<<instruction(in);
    }else if(in.engine==Engine::CodexCli){
        args<<"exec"<<"--ephemeral"<<"--ignore-user-config"<<"--skip-git-repo-check"<<"--sandbox"<<"read-only"<<"--color"<<"never"
            <<"-c"<<"features.shell_tool=false"<<"-c"<<"mcp_servers={}";
    }else if(in.engine==Engine::GeminiCli){
        args<<"-p"<<instruction(in)<<"--output-format"<<"text"<<"--approval-mode"<<"plan"<<"--extensions"<<"none";
    }else return {};
    if(!in.model.isEmpty())args<<"--model"<<in.model;
    if(in.engine==Engine::CodexCli)args<<"-";
    return args;
}
TranslationJob::TranslationJob(QObject* owner,QNetworkAccessManager* net):QObject(owner),net_(net){
    timeout_.setSingleShot(true);
    connect(&timeout_,&QTimer::timeout,this,[this]{complete({},QStringLiteral("翻译超时，请检查服务后重试。"));});
}
TranslationJob::~TranslationJob(){cancel();}
void TranslationJob::start(Input in,QByteArray key,Done callback,Partial progress){
    cancel();detected_.clear();active_=true;done_=std::move(callback);progress_=std::move(progress);
    const auto e=in.engine;
    if(in.source.toUtf8().size()>aiLimit||in.source.trimmed().isEmpty()||in.source.contains(QChar::Null)){
        complete({},QStringLiteral("请检查原文长度。"));return;
    }
    const QString target=targetLanguage(in);
    if(instant(e)&&in.source.toUtf8().size()>rail::Translate::limit){
        pieces_=chunks(in.source,rail::Translate::limit);
        if(pieces_.isEmpty()){complete({},QStringLiteral("原文过长。"));return;}
        while(!pieces_.isEmpty()&&pieces_.front().trimmed().isEmpty())assembled_+=pieces_.takeFirst();
        if(pieces_.isEmpty()){complete({},QStringLiteral("请输入原文。"));return;}
        in.source=pieces_.takeFirst();
    }
    if(in.from=="auto"&&!pieces_.isEmpty()){
        const auto guess=detect(in.source);
        if(!guess.isEmpty()&&guess!=target)in.from=guess;
    }
    in.to=target;
    input_=std::move(in);
    if(!valid(input_)){complete({},QStringLiteral("请检查语种、服务地址、模型名或本地程序。"));return;}
    if(cli(e)){timeout_.start(90000);localCommand();return;}
    if(!credential(e))key.clear();
    if((cloud(e)||!key.isEmpty())&&!validKey(key)){
        complete({},QStringLiteral("请输入当前服务的有效密钥。"));return;
    }
    if(!net_)net_=new QNetworkAccessManager(this);
    timeout_.start(instant(e)?qMin(90000,10500+int(pieces_.size())*8000):90000);
    submit(local(e)&&input_.model.isEmpty(),std::move(key));
}
void TranslationJob::listModels(Input in,std::function<void(QStringList,QString)> reply){
    cancel();
    if(!local(in.engine)||safeBase(in.engine,in.base).isEmpty()){
        reply({},QStringLiteral("请输入本机服务地址。"));return;
    }
    input_=std::move(in);listing_=true;active_=true;
    done_=[reply](QString list,QString err){reply(list.split('\n',Qt::SkipEmptyParts),err);};
    if(!net_)net_=new QNetworkAccessManager(this);
    timeout_.start(3800);submit(true);
}
void TranslationJob::detach(){
    timeout_.stop();
    if(process_){
        auto* old=process_.data();process_.clear();disconnect(old,nullptr,this,nullptr);
        if(old->state()!=QProcess::NotRunning){
            // On Windows a cancelled process can hold its working directory
            // until the exit notification. Release the scratch folder with
            // that process, not synchronously on the UI thread.
            const std::shared_ptr<QTemporaryDir> files(std::move(session_));
            if(!QCoreApplication::closingDown())old->setParent(QCoreApplication::instance());
            connect(old,&QProcess::finished,old,[old,files](int,QProcess::ExitStatus){old->deleteLater();});
            connect(old,&QProcess::errorOccurred,old,[old](QProcess::ProcessError err){
                if(err==QProcess::FailedToStart)old->deleteLater();
            });
            old->kill();
        }
        if(old->state()==QProcess::NotRunning)old->deleteLater();
    }
    session_.reset();
    if(!reply_)return;
    auto* old=reply_.data();reply_.clear();
    disconnect(old,nullptr,this,nullptr);
    if(!old->isFinished())old->abort();
    old->deleteLater();
}
void TranslationJob::cancel(){
    active_=false;done_={};progress_={};listing_=false;input_={};
    pieces_.clear();buffer_.clear();stream_={};assembled_.clear();detach();
}
void TranslationJob::complete(QString text,QString error){
    if(!active_)return;
    auto done=std::move(done_);cancel();
    if(done)done(std::move(text),std::move(error));
}
void TranslationJob::submit(bool discovery,QByteArray key){
    const auto e=input_.engine;
    const auto url=endpointFor(input_,discovery);
    if(!net_||!url.isValid()||url.isEmpty()){complete({},failure(e,0));return;}
    const bool loop=url.host()=="127.0.0.1"||url.host()=="::1"||url.host()=="localhost";
    if(net_->parent()==this)net_->setProxy(QNetworkProxy(loop?QNetworkProxy::NoProxy:QNetworkProxy::DefaultProxy));
    QNetworkRequest req(url);
    req.setTransferTimeout(discovery?3200:instant(e)?8000:85000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute,false);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    if(instant(e)||discovery)reply_=net_->get(req);
    else{
        const auto bytes=payload(input_,key);
        if(bytes.isEmpty()){complete({},failure(e,0));return;}
        if(e==Engine::Anthropic){req.setRawHeader("x-api-key",key);req.setRawHeader("anthropic-version","2023-06-01");}
        else if(e==Engine::Gemini)req.setRawHeader("x-goog-api-key",key);
        else if(e==Engine::DeepL)req.setRawHeader("Authorization","DeepL-Auth-Key "+key);
        else if(!key.isEmpty()&&e!=Engine::Libre)req.setRawHeader("Authorization",QByteArray("Bearer ")+key);
        req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");reply_=net_->post(req,bytes);
    }
    if(!reply_){complete({},failure(e,0));return;}
    auto* job=reply_.data();buffer_.clear();stream_={};streaming_=false;received_=0;
    connect(job,&QNetworkReply::readyRead,this,[this,job]{receive(job,false);});
    connect(job,&QNetworkReply::finished,this,[this,job,discovery,e]{
        if(!active_||job!=reply_)return;
        const int status=job->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(status!=200||job->error()!=QNetworkReply::NoError){complete({},failure(e,status));return;}
        receive(job,true);
        if(!active_||job!=reply_)return;
        if(discovery){
            const auto list=models(e,buffer_);
            if(list.isEmpty()){complete({},QStringLiteral("没有可用的本地对话模型。"));return;}
            if(listing_){complete(list.join('\n'),{});return;}
            reply_.clear();job->deleteLater();input_.model=list.front();submit(false);return;
        }
        auto text=streaming_?(stream_.bad?QString{}:cleanOutput(stream_.content)):response(e,buffer_);
        if(text.isEmpty()){complete({},failure(e,status));return;}
        if(detected_.isEmpty())detected_=detectedResponse(e,buffer_);
        if(detected_.isEmpty())detected_=input_.from=="auto"?detect(input_.source):sourceLanguage(input_);
        if(instant(e)&&(!pieces_.isEmpty()||!assembled_.isEmpty())){
            const QString& s=input_.source;qsizetype n=0,m=s.size();
            while(n<m&&s[n].isSpace())++n;
            while(m>n&&s[m-1].isSpace())--m;
            assembled_+=s.left(n)+text+s.mid(m);
            while(!pieces_.isEmpty()&&pieces_.front().trimmed().isEmpty())assembled_+=pieces_.takeFirst();
            if(!pieces_.isEmpty()){
                reply_.clear();job->deleteLater();
                input_.source=pieces_.takeFirst();
                submit(false);
                if(active_&&progress_)progress_(assembled_);
                return;
            }
            text=assembled_;
        }
        complete(text,{});
    });
}
void TranslationJob::receive(QNetworkReply* job,bool final){
    if(!active_||job!=reply_)return;
    const auto bytes=job->read(responseLimit+1);
    received_+=bytes.size();
    const auto mime=job->header(QNetworkRequest::ContentTypeHeader).toByteArray().toLower();
    if(input_.stream&&!traditional(input_.engine)&&
       (mime.contains("event-stream")||mime.contains("ndjson")))streaming_=true;
    if(received_>(streaming_?4*1024*1024:responseLimit)||bytes.size()>responseLimit){
        complete({},QStringLiteral("响应过大，已停止。"));return;
    }
    if(!streaming_){buffer_+=bytes;return;}
    const auto before=stream_.content.size();
    stream_.append(input_.engine,bytes,final);
    if(stream_.bad){complete({},QStringLiteral("译文不完整，请重试。"));return;}
    if(!final&&progress_&&before!=stream_.content.size()&&job->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200)
        progress_(cleanOutput(stream_.content));
}
void TranslationJob::localCommand(){
    // Explicitly selected client only. Its account and network stay under
    // the client's control; no configuration, login or chat files are read.
    auto temp=std::make_unique<QTemporaryDir>(QCoreApplication::applicationDirPath()+"/.translate-XXXXXX");
    if(!temp->isValid()){complete({},QStringLiteral("请确认程序目录可写。"));return;}
    const QFileInfo program(input_.program);
    auto* p=new QProcess(this);process_=p;session_=std::move(temp);
    p->setWorkingDirectory(session_->path());
    p->setStandardErrorFile(QProcess::nullDevice());
    auto env=QProcessEnvironment::systemEnvironment();
    env.insert("TEMP",session_->path());env.insert("TMP",session_->path());
    env.insert("NO_COLOR","1");env.insert("CI","true");
    p->setProcessEnvironment(env);
    p->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a){a->flags|=CREATE_NO_WINDOW;});
    p->setProgram(program.suffix().toLower()=="cmd"?nodeBinary(program):program.absoluteFilePath());
    p->setArguments(commandLine(input_));
    connect(p,&QProcess::started,this,[this,p]{
        // Send literal data as a single stdin document, never an argument,
        // shell fragment, slash command, or path substituted into a prompt.
        const auto body=QJsonDocument(QJsonObject{{"source_text",input_.source}}).toJson(QJsonDocument::Compact);
        if(input_.engine==Engine::CodexCli)p->write(instruction(input_).toUtf8()+"\n");
        p->write(body+"\n");p->closeWriteChannel();
    });
    connect(p,&QProcess::readyReadStandardOutput,this,[this,p]{
        if(!active_||p!=process_)return;
        buffer_+=p->readAllStandardOutput();
        if(buffer_.size()>responseLimit){complete({},QStringLiteral("响应过大。"));return;}
        if(progress_&&buffer_.isValidUtf8())progress_(cleanOutput(QString::fromUtf8(buffer_)));
    });
    connect(p,&QProcess::errorOccurred,this,[this,p](QProcess::ProcessError error){
        if(p==process_&&error==QProcess::FailedToStart)complete({},QStringLiteral("启动失败，请重新选择本地 CLI。"));
    });
    connect(p,&QProcess::finished,this,[this,p](int code,QProcess::ExitStatus exitStatus){
        if(!active_||p!=process_)return;
        buffer_+=p->readAllStandardOutput();
        const auto result=buffer_.size()<=responseLimit&&buffer_.isValidUtf8()?cleanOutput(QString::fromUtf8(buffer_)):QString{};
        if(code||exitStatus!=QProcess::NormalExit||result.isEmpty()){
            complete({},QStringLiteral("CLI 翻译失败，请检查登录、客户端版本和模型。"));return;
        }
        detected_=input_.from=="auto"?detect(input_.source):sourceLanguage(input_);
        complete(result,{});
    });
    p->start();
}
} // namespace studio::translation
