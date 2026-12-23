#pragma once
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QStringList>
#include <functional>
#include <memory>

class QTemporaryDir;
namespace studio::translation {
enum class Engine { Machine, MyMemory, LmStudio, Ollama, DeepSeek, OpenAI,
    DeepL, Libre, OpenRouter, Anthropic, Gemini, Compatible, ClaudeCli, CodexCli, GeminiCli };
inline bool traditional(Engine e){return e==Engine::Machine||e==Engine::MyMemory||e==Engine::DeepL||e==Engine::Libre;}
inline bool instant(Engine e){return e==Engine::Machine||e==Engine::MyMemory;}
inline bool local(Engine e){return e==Engine::LmStudio||e==Engine::Ollama;}
inline bool cli(Engine e){return e==Engine::ClaudeCli||e==Engine::CodexCli||e==Engine::GeminiCli;}
inline bool cloud(Engine e){return !local(e)&&!cli(e)&&!instant(e)&&e!=Engine::Libre&&e!=Engine::Compatible;}
inline bool credential(Engine e){return cloud(e)||e==Engine::Libre||e==Engine::Compatible;}
inline constexpr int aiLimit=12000;
inline constexpr int responseLimit=256*1024;
struct Input {
    Engine engine=Engine::Machine;
    QString source;
    bool toChinese=true;  // Default for the two-button island shortcut.
    QString model;
    QString from,to,base;
    bool stream=false;
    QString program;
};
struct Language {QString id,title,english;};
const QList<Language>& languages();
QString languageName(QString code,bool english=false);
QString detect(QStringView text);
QString sourceLanguage(const Input&);
QString targetLanguage(const Input&);
QString name(Engine);
QString defaultModel(Engine);
QString defaultBase(Engine);
QString safeBase(Engine,QString);
bool valid(const Input&);
QUrl endpoint(Engine,bool discovery);
QUrl endpointFor(const Input&,bool discovery=false);
QUrl machineUrl(const Input&);
QByteArray payload(const Input&,QByteArray key={});
QString instruction(const Input&);
QString response(Engine,QByteArrayView);
QString detectedResponse(Engine,QByteArrayView);
QStringList models(Engine,QByteArrayView);
QString discover(Engine,QByteArrayView);
QString cleanOutput(QString);
QStringList chunks(const QString& text,int bytes);
struct Stream {
    QByteArray pending;
    QString content;
    bool complete=false,bad=false;
    void append(Engine,QByteArrayView,bool atEnd=false);
};
QStringList commandLine(const Input&);
bool validProgram(Engine,const QString&);
class TranslationJob final: public QObject {
public:
    using Done=std::function<void(QString text,QString error)>;
    using Partial=std::function<void(QString text)>;
    explicit TranslationJob(QObject* owner,QNetworkAccessManager* transport=nullptr);
    ~TranslationJob() override;
    void start(Input in,QByteArray key,Done callback,Partial progress={});
    void listModels(Input in,std::function<void(QStringList,QString)> callback);
    void cancel();
    bool busy()const{return active_;}
    QString detected()const{return detected_;}
private:
    void submit(bool discoverModel,QByteArray key={});
    void receive(QNetworkReply*,bool final);
    void localCommand();
    void complete(QString text,QString error);
    void detach();
    QPointer<QNetworkAccessManager> net_;
    QPointer<QNetworkReply> reply_;
    QPointer<QProcess> process_;
    std::unique_ptr<QTemporaryDir> session_;
    Input input_;
    Done done_;
    Partial progress_;
    QString detected_,assembled_;
    QStringList pieces_;
    QByteArray buffer_;
    Stream stream_;
    qsizetype received_=0;
    bool active_=false,streaming_=false,listing_=false;
    QTimer timeout_;
};
} // namespace studio::translation
