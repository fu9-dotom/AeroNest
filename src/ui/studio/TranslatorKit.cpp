#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#include "TranslatorKit.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QKeySequence>
#include <QLockFile>
#include <QSaveFile>
#include <algorithm>
#include <utility>

namespace studio::translation {
namespace {
constexpr qsizetype maxConfig=65536;
bool readFile(const QString& path,QByteArray& bytes){
    QFileInfo info(path);bytes.clear();
    if(info.isJunction()||info.isSymLink())return false;
    if(!info.exists())return true;
    if(!info.isFile()||info.size()<=0||info.size()>maxConfig)return false;
    QFile f(path);if(!f.open(QIODevice::ReadOnly))return false;
    bytes=f.read(maxConfig+1);return f.atEnd()&&bytes.size()<=maxConfig&&f.error()==QFile::NoError;
}
QByteArray protect(QByteArray value,QByteArray scope,bool save){
    if(value.isEmpty()||value.size()>8192||scope.isEmpty())return {};
    DATA_BLOB in{DWORD(value.size()),reinterpret_cast<BYTE*>(value.data())};
    DATA_BLOB salt{DWORD(scope.size()),reinterpret_cast<BYTE*>(scope.data())};
    DATA_BLOB out{};
    const BOOL ok=save?CryptProtectData(&in,L"AeroNest translation",&salt,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)
                      :CryptUnprotectData(&in,nullptr,&salt,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out);
    QByteArray result;
    if(ok&&out.pbData){
        result=QByteArray(reinterpret_cast<const char*>(out.pbData),int(out.cbData));
        SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);
    }
    value.fill(0);return result;
}
bool combination(const QString& s,UINT& modifiers,UINT& code){
    const auto seq=QKeySequence::fromString(s,QKeySequence::PortableText);
    if(seq.count()!=1)return false;
    const auto comb=seq[0];const auto m=comb.keyboardModifiers();
    if(!(m&(Qt::ControlModifier|Qt::AltModifier))||m&(Qt::MetaModifier|Qt::KeypadModifier))return false;
    modifiers=MOD_NOREPEAT;
    if(m&Qt::AltModifier)modifiers|=MOD_ALT;
    if(m&Qt::ShiftModifier)modifiers|=MOD_SHIFT;
    if(m&Qt::ControlModifier)modifiers|=MOD_CONTROL;
    const int k=comb.key();
    if((k>=Qt::Key_A&&k<=Qt::Key_Z)||(k>=Qt::Key_0&&k<=Qt::Key_9))code=UINT(k);
    else if(k>=Qt::Key_F1&&k<=Qt::Key_F11)code=UINT(k-Qt::Key_F1+VK_F1);
    else return false;
    return true;
}
}
Hotkeys::~Hotkeys(){clear();}
bool Hotkeys::valid(const QString& s){UINT a=0,b=0;return combination(s,a,b);}
void Hotkeys::clear(){
    if(!registrations_.isEmpty()&&QCoreApplication::instance())QCoreApplication::instance()->removeNativeEventFilter(this);
    for(auto i=registrations_.cbegin();i!=registrations_.cend();++i){
        UnregisterHotKey(nullptr,i.key());GlobalDeleteAtom(ATOM(i.key()));
    }
    registrations_.clear();active_.clear();action_={};
}
QString Hotkeys::apply(const QStringList& shortcuts,std::function<void(Action)> callback){
    if(shortcuts==active_&&!active_.isEmpty()){action_=std::move(callback);return {};}
    clear();if(shortcuts.isEmpty()||!callback)return {};
    if(shortcuts.size()!=3||!QCoreApplication::instance())return QStringLiteral("快捷键设置无效。");
    QSet<quint64> values;
    for(const auto& key:shortcuts){
        UINT mods=0,vk=0;
        if(!combination(key,mods,vk))return QStringLiteral("请使用 Ctrl 或 Alt 搭配字母、数字或 F1–F11。");
        values.insert((quint64(mods)<<32)|vk);
    }
    if(values.size()!=3)return QStringLiteral("三个快捷键不能相同。");
    const Action actions[]={Action::Open,Action::Selection,Action::Snip};
    QStringList conflicts;
    for(int i=0;i<3;i++){
        UINT mods=0,vk=0;combination(shortcuts[i],mods,vk);
        const auto tag=QString("AeroNest.Translate.%1.%2").arg(GetCurrentProcessId()).arg(i).toStdWString();
        const auto id=GlobalAddAtomW(tag.c_str());
        if(!id||!RegisterHotKey(nullptr,id,mods,vk)){
            if(id)GlobalDeleteAtom(id);
            conflicts.append(shortcuts[i]);continue;
        }
        registrations_[id]=actions[i];
    }
    if(!registrations_.isEmpty())QCoreApplication::instance()->installNativeEventFilter(this);
    action_=std::move(callback);
    if(conflicts.isEmpty())active_=shortcuts;
    return conflicts.isEmpty()?QString{}:QStringLiteral("%1 已被占用，请换键。").arg(conflicts.join(" / "));
}
bool Hotkeys::nativeEventFilter(const QByteArray& type,void* message,qintptr* result){
    if(type!="windows_dispatcher_MSG"&&type!="windows_generic_MSG")return false;
    auto* msg=static_cast<MSG*>(message);
    if(!msg||msg->hwnd||msg->message!=WM_HOTKEY||!action_||!registrations_.contains(int(msg->wParam)))return false;
    if(result)*result=0;
    const auto action=action_;action(registrations_.value(int(msg->wParam)));return true;
}
Session::Session(const QString& path,QObject* parent):QObject(parent){
    delayed_.setSingleShot(true);delayed_.setInterval(300);
    connect(&delayed_,&QTimer::timeout,this,[this]{save();});
    if(path.isEmpty())return;
    file_=path+QStringLiteral(".translate-v1.json");load();
    if(!writable_)storageError=QStringLiteral("原翻译配置已保留，本次设置仅临时生效。");
}
void Session::enable(bool on,std::function<void(Action)> action){
    if(action)action_=std::move(action);
    if(enabled_==on)return;
    enabled_=on;registerKeys();
}
QString Session::registerKeys(){
    shortcutError=keys_.apply(enabled_&&hotkeys?shortcuts:QStringList{},action_);return shortcutError;
}
void Session::load(){
    if(!readFile(file_,last_))return;
    if(last_.isEmpty()){writable_=true;return;}
    auto o=QJsonDocument::fromJson(last_).object();
    if(o.value("version").toInt()!=1)return;
    const auto lang=o.value("source").toString(),dest=o.value("target").toString();
    if(!languageName(lang).isEmpty())source=lang;
    if(!languageName(dest).isEmpty()&&dest!="auto")target=dest;
    if(source==target)source="auto";
    auto e=Engine(o.value("machine").toInt(-1));
    if(traditional(e))machine=e;
    e=Engine(o.value("agent").toInt(-1));
    if(!name(e).isEmpty()&&!traditional(e))agent=e;
    ai=o.value("ai").toBool();autoCopy=o.value("copy").toBool();
    backup=o.value("backup").toBool();docked=o.value("dock").toBool();
    const auto list=o.value("keys").toArray();
    if(list.size()==3&&std::all_of(list.begin(),list.end(),[](QJsonValue v){return Hotkeys::valid(v.toString());})){
        for(int i=0;i<3;++i)shortcuts[i]=list[i].toString();
        hotkeys=o.value("hotkeys").toBool();
    }
    const auto services=o.value("services").toObject();
    for(int i=0;i<=int(Engine::GeminiCli);i++){
        const auto entry=services.value(QString::number(i)).toObject();
        if(entry.isEmpty())continue;
        Config c; c.base=entry["base"].toString().left(512);c.model=entry["model"].toString().left(160);
        if(!c.base.isEmpty()&&safeBase(Engine(i),c.base).isEmpty())continue;
        c.sealed=QByteArray::fromBase64(entry["protected"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        c.protectedBase=entry["protectedBase"].toString().left(512);
        options[Engine(i)]=c;
    }
    writable_=true;
}
void Session::deferSave(){if(canSave())delayed_.start();}
bool Session::save(){
    delayed_.stop();
    if(!canSave())return false;
    QJsonObject services;
    for(auto i=options.cbegin();i!=options.cend();++i){
        const auto& entry=i.value();
        if(entry.base.isEmpty()&&entry.model.isEmpty()&&entry.sealed.isEmpty())continue;
        QJsonObject conf{{"base",entry.base},{"model",entry.model}};
        if(!entry.sealed.isEmpty()){conf["protected"]=QString::fromLatin1(entry.sealed.toBase64());conf["protectedBase"]=entry.protectedBase;}
        services[QString::number(int(i.key()))]=conf;
    }
    const QJsonObject obj{{"version",1},{"source",source},{"target",target},{"machine",int(machine)},{"agent",int(agent)},
        {"ai",ai},{"copy",autoCopy},{"backup",backup},{"dock",docked},{"hotkeys",hotkeys},
        {"keys",QJsonArray::fromStringList(shortcuts)},{"services",services}};
    const auto data=QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if(last_==data){storageError.clear();return true;}
    QLockFile lock(file_+".lock");QByteArray bytes;
    if(data.size()>maxConfig||!lock.tryLock(0)||!readFile(file_,bytes)||bytes!=last_){
        storageError=QStringLiteral("翻译设置被占用或变更，已保留原文件。");return false;
    }
    QSaveFile out(file_);out.setDirectWriteFallback(false);
    if(!out.open(QIODevice::WriteOnly)||out.write(data)!=data.size()||!out.commit()){
        storageError=QStringLiteral("保存失败，请检查配置目录。");return false;
    }
    last_=data;storageError.clear();return true;
}
QString Session::base(Engine e)const{return safeBase(e,options.value(e).base);}
bool Session::storeKey(Engine e,const QByteArray& value){
    if(!credential(e)||!canSave()||value.size()>1024||(!value.isEmpty()&&base(e).isEmpty()))return false;
    QByteArray cipher;
    if(!value.isEmpty()){
        cipher=protect(value,name(e).toUtf8()+":"+base(e).toUtf8(),true);
        if(cipher.isEmpty())return false;
    }
    const auto previous=options[e];
    options[e].sealed=cipher;options[e].protectedBase=value.isEmpty()?QString{}:base(e);
    if(save())return true;
    options[e]=previous;return false;
}
QByteArray Session::key(Engine e)const{
    if(!credential(e)||!hasKey(e))return {};
    return protect(options.value(e).sealed,name(e).toUtf8()+":"+base(e).toUtf8(),false);
}
void Session::remember(Record r){
    if(r.original.trimmed().isEmpty()||r.translated.trimmed().isEmpty())return;
    for(auto i=history.size();i>0;--i){
        const auto& row=history.at(i-1);
        if(row.original==r.original&&row.target==r.target&&row.source==r.source)history.removeAt(i-1);
    }
    history.prepend(std::move(r));
    while(history.size()>30)history.removeLast();
}
} // namespace studio::translation
