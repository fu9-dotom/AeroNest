#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <optional>

namespace studio {
// Independent of layout, memo data and icon visibility. Never write on launch.
// Every setting has the same gate for web commands and persisted values.
struct Preferences {
    bool island=false, hover=true, meters=true, motion=true;
    QString material=QStringLiteral("classic");
    int iconScale=100;
    QJsonObject json() const {
        return {{"schema",1},{"island",island},{"hover",hover},{"meters",meters},
                {"motion",motion},{"material",material},{"iconScale",iconScale}};
    }
    static std::optional<Preferences> decode(const QJsonObject& obj) {
        if(obj.size()!=7||obj.value("schema").toInt(-1)!=1)return {};
        for(auto key:{"island","hover","meters","motion"})
            if(!obj.value(key).isBool())return {};
        Preferences p;
        p.island=obj.value("island").toBool();p.hover=obj.value("hover").toBool();
        p.meters=obj.value("meters").toBool();p.motion=obj.value("motion").toBool();
        p.material=obj.value("material").toString();p.iconScale=obj.value("iconScale").toInt(-1);
        if(p.material!=u"classic"&&p.material!=u"mist"&&p.material!=u"crystal")return {};
        if(p.iconScale!=85&&p.iconScale!=100&&p.iconScale!=115)return {};
        return p;
    }
    std::optional<Preferences> change(const QString& key,const QJsonValue& value) const {
        auto obj=json();
        if(!obj.contains(key)||key==u"schema")return {};
        obj.insert(key,value);return decode(obj);
    }
};

class PreferenceFile {
    QString path_;
    QByteArray last_;
    bool valid_=false,present_=false;
    bool read(QByteArray& data,bool& exists)const{
        const QFileInfo info(path_);
        if(info.isSymLink())return false;
        exists=info.exists();
        if(!exists){data.clear();return true;}
        QFile file(path_);
        if(!info.isFile()||!file.open(QIODevice::ReadOnly)||file.size()>8192)return false;
        data=file.read(8193);
        return file.error()==QFileDevice::NoError&&data.size()<=8192&&file.atEnd();
    }
public:
    bool writable()const{return valid_;}
    static QString pathFor(const QString& layout){return layout+QStringLiteral(".studio-v1.json");}
    Preferences load(const QString& layout) {
        path_=pathFor(layout);
        valid_=false;
        if(layout.isEmpty()||!read(last_,present_))return {};
        if(!present_){valid_=true;return {};}
        auto prefs=Preferences::decode(QJsonDocument::fromJson(last_).object());
        valid_=prefs.has_value();return prefs.value_or(Preferences{});
    }
    bool save(const Preferences& next,QString& error) {
        if(!valid_||!Preferences::decode(next.json())){
            error=QStringLiteral("设置文件无法识别，已保留原文件。");return false;
        }
        QLockFile lock(path_+QStringLiteral(".lock"));
        bool exists=false;QByteArray actual;
        if(!lock.tryLock(0)||!read(actual,exists)||exists!=present_||actual!=last_){
            error=QStringLiteral("设置已被占用或更改，请重新打开 AeroNest 后再试。");return false;
        }
        const auto bytes=QJsonDocument(next.json()).toJson(QJsonDocument::Indented);
        QSaveFile file(path_);file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){
            error=QStringLiteral("设置保存失败，已撤销本次更改。");return false;
        }
        last_=bytes;present_=true;return true;
    }
};
} // namespace studio
