#include "Options.hpp"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>

namespace studio::rail {
QJsonObject Options::json() const{
    QJsonObject o{{"schema",1},{"consent",consent},{"avoidFps",avoidFps},{"showMeters",showMeters}};
    // Four-field settings round-trip unchanged. The extra key is opt-in.
    if(localProgress)o.insert("localProgress",true);
    if(localClaude)o.insert("localClaude",true);
    if(classic)o.insert("classic",true);
    if(!autoFocus)o.insert("autoFocus",false);
    if(!alwaysOnTop)o.insert("alwaysOnTop",false);
    if(scalePercent!=100)o.insert("islandScale",scalePercent);
    if(tint!=QStringLiteral("#101d33"))o.insert("tint",tint);
    if(transparency!=32)o.insert("transparency",transparency);
    if(widgets!=defaults()){
        o.insert("widgets",widgets);
        // An explicit choice to remove both new tools must survive a restart.
        if(!widgets.contains('r')&&!widgets.contains('p'))o.insert("layoutVersion",2);
    }
    return o;
}
std::optional<Options> Options::withDisplay(const QString& key,const QJsonValue& value) const{
    auto edited=*this;
    if(key==u"alwaysOnTop"&&value.isBool())edited.alwaysOnTop=value.toBool();
    else if(key==u"islandScale"&&validScale(value.toInt(-1)))edited.scalePercent=value.toInt();
    else return {};
    return edited;
}
std::optional<Options> Options::withAppearance(const QJsonObject& value) const{
    const auto colour=value.value("tint").toString();
    const int alpha=value.value("transparency").toInt(-1);
    if(value.size()!=2||!validTint(colour)||alpha<0||alpha>85)return {};
    auto edited=*this;edited.tint=colour.toLower();edited.transparency=alpha;
    return edited;
}

std::optional<Options> Options::decode(const QJsonObject& o){
    int expected=4;
    if(o["schema"].toInt(-1)!=1)return {};
    for(const auto* key:{"localProgress","localClaude","classic","autoFocus","alwaysOnTop"}){
        if(!o.contains(key))continue;
        if(!o[key].isBool())return {};
        ++expected;
    }
    if(o.contains("islandScale")){
        if(!validScale(o["islandScale"].toInt(-1)))return {};
        ++expected;
    }
    if(o.contains("tint")){if(!validTint(o["tint"].toString()))return {};++expected;}
    if(o.contains("transparency")){
        const auto value=o["transparency"].toInt(-1);
        if(value<0||value>85)return {};
        ++expected;
    }
    if(o.contains("layoutVersion")){
        if(!o.contains("widgets")||o["layoutVersion"].toInt(-1)!=2)return {};
        ++expected;
    }
    // Migrate removed items in memory.
    // No file is rewritten on load, and a former launcher-only layout must
    // never start a data reader on its own.
    QString order=o["widgets"].toString(defaults());
    if(o.contains("widgets")){
        if(!o["widgets"].isString()||order.isEmpty()||order.size()>catalog().size()+2)return {};
        for(const QChar c:order)
            if(!(catalog()+QStringLiteral("lq")).contains(c)||order.count(c)!=1)return {};
        order.remove('l');
        if(order.contains('q')&&!order.contains('c')&&o["localProgress"].toBool())
            order.replace('q','c');
        order.remove('q');
        if(order.isEmpty())order=QStringLiteral("s");
        // A full legacy board gets the two new tiles together. Keep the order
        // of the user's tiles, all provider permissions and smaller boards intact.
        const auto previous=tiles(order);
        if(!o.contains("layoutVersion")&&previous.size()==5&&previous.contains('m')&&
           previous.contains('g')&&previous.contains('s')&&previous.contains('t')&&previous.contains('f')){
            auto pos=order.indexOf(agents(order).front())+1;
            while(pos<order.size()&&agent(order.at(pos)))++pos;
            if(pos<order.size()&&order.at(pos)=='g')++pos;
            order.insert(pos,QStringLiteral("rp"));
        }
        if(!validWidgets(order))return {};
    }
    if(o.size()!=expected+int(o.contains("widgets")))return {};
    for(const auto* key:{"consent","avoidFps","showMeters"})if(!o[key].isBool())return {};
    Options opts{o["consent"].toBool(),o["avoidFps"].toBool(),o["showMeters"].toBool(),o["localProgress"].toBool()};
    opts.localClaude=o["localClaude"].toBool();
    opts.classic=o["classic"].toBool();
    opts.autoFocus=o["autoFocus"].toBool(true);
    opts.alwaysOnTop=o["alwaysOnTop"].toBool(true);
    opts.scalePercent=o["islandScale"].toInt(100);
    opts.widgets=order;
    opts.tint=o["tint"].toString(opts.tint).toLower();
    opts.transparency=o["transparency"].toInt(32);
    if(opts.localProgress&&opts.consent)return {};
    return opts;
}
std::optional<Options> Options::change(const QString& name,bool value) const{
    Options next=*this;
    if(name==u"localProgress"){next.localProgress=value;if(value)next.consent=false;}
    else if(name==u"consent"){next.consent=value;if(value)next.localProgress=false;}
    else if(name==u"localClaude")next.localClaude=value;
    else if(name==u"classic")next.classic=value;
    else if(name==u"autoFocus")next.autoFocus=value;
    else if(name==u"avoidFps")next.avoidFps=value;
    else if(name==u"showMeters")next.showMeters=value;
    else return {};
    return next;
}
bool OptionsFile::read(QByteArray& data,bool& exists) const{
    const QFileInfo info(path_);
    if(info.isSymLink()||info.isJunction())return false;
    exists=info.exists();
    if(!exists){data.clear();return true;}
    QFile file(path_);
    if(!info.isFile()||info.size()>4096||!file.open(QIODevice::ReadOnly))return false;
    data=file.read(4097);
    return file.error()==QFileDevice::NoError&&file.atEnd()&&data.size()<=4096;
}
Options OptionsFile::load(const QString& layout){
    valid_=false;
    path_=layout+QStringLiteral(".rail-v1.json");
    if(layout.isEmpty()||!read(original_,present_))return {};
    if(!present_){valid_=true;return {};}
    // This schema is deliberately flat; ordered IDs cannot contain a colon: reject duplicate keys.
    if(!original_.isValidUtf8())return {};
    const auto obj=QJsonDocument::fromJson(original_).object();
    if(original_.count(':')!=obj.size())return {};
    const auto next=Options::decode(obj);
    valid_=next.has_value();return next.value_or(Options{});
}
bool OptionsFile::save(const Options& desired,QString& error){
    error.clear();
    if(!valid_||!Options::validScale(desired.scalePercent)||!Options::validTint(desired.tint)||desired.transparency<0||desired.transparency>85||!Options::validWidgets(desired.widgets)||(desired.localProgress&&desired.consent)){error=QStringLiteral("已保留原文件。请检查灵动岛设置后重启。");return false;}
    QLockFile lock(path_+QStringLiteral(".lock"));
    bool exists=false;QByteArray actual;
    if(!lock.tryLock(0)||!read(actual,exists)||exists!=present_||actual!=original_){
        error=QStringLiteral("灵动岛设置已被占用或更改，请重新打开后再试。");return false;
    }
    const auto out=QJsonDocument(desired.json()).toJson(QJsonDocument::Indented);
    QSaveFile file(path_);file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly)||file.write(out)!=out.size()||!file.commit()){
        error=QStringLiteral("保存失败，灵动岛仍沿用之前的设置。");return false;
    }
    original_=out;present_=true;return true;
}
} // namespace studio::rail
