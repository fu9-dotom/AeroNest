#pragma once
#include "rail/Translation.hpp"
#include <QAbstractNativeEventFilter>
#include <QDialog>
#include <QImage>
#include <QMap>
#include <QPoint>
#include <QSet>

namespace studio::translation {
enum class Action { Open, Paste, Selection, Snip };
struct Record {
    QString original,translated,source,target,detected;
    Engine engine=Engine::Machine;
};
struct Config {
    QString model,base,program,protectedBase;
    // Encrypted data can only be reopened for the service it was saved for.
    QByteArray sealed;
};
class Hotkeys final:public QAbstractNativeEventFilter {
public:
    ~Hotkeys()override;
    bool nativeEventFilter(const QByteArray&,void*,qintptr*)override;
    QString apply(const QStringList&,std::function<void(Action)>);
    void clear();
    static bool valid(const QString&);
private:
    std::function<void(Action)> action_;
    QMap<int,Action> registrations_;
    QStringList active_;
};
class Session final: public QObject {
public:
    explicit Session(const QString& layout={},QObject* parent=nullptr);
    ~Session()override{if(delayed_.isActive())save();}
    void enable(bool on,std::function<void(Action)> action={});
    bool save();
    bool storeKey(Engine,const QByteArray&);
    QByteArray key(Engine)const;
    bool hasKey(Engine e)const{return !options.value(e).sealed.isEmpty()&&options.value(e).protectedBase==base(e);}
    QString base(Engine e)const;
    void remember(Record r);
    QString shortcutError,storageError;
    bool docked=false,autoCopy=false,backup=false,hotkeys=false,ai=false;
    QStringList shortcuts={"Alt+A","Alt+D","Alt+S"};
    QString source="auto",target="zh-CN";
    Engine machine=Engine::Machine,agent=Engine::LmStudio;
    QMap<Engine,Config> options;
    QList<Record> history;
    bool canSave()const{return writable_&&!file_.isEmpty();}
    QString registerKeys();
    void deferSave();
    bool enabled()const{return enabled_;}
private:
    Hotkeys keys_;
    QTimer delayed_;
    std::function<void(Action)> action_;
    QString file_;
    QByteArray last_;
    bool writable_=false,enabled_=false;
    void load();
};
QString recognize(const QImage&,const QString& language,QString& error);
QString selectedText();
void readSelection(QObject* context,std::function<void(QString)>);
void selectRegion(QObject* context,std::function<void(QImage)>);
void runOcr(QObject* context,QImage,QString language,std::function<void(QString,QString)>);
class Voice final {
public:
    ~Voice();
    bool speak(const QString&,const QString&);
    void stop();
    bool playing()const;
private:
    void* voice_=nullptr;
};
// All actions originate in an explicit button or registered shortcut.
void invoke(QDialog*,Action,QString selection={});
} // namespace studio::translation
