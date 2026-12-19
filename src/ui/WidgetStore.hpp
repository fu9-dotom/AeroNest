#pragma once
#include "CardAppearance.h"
#include "CardIdentity.h"
#include "RailLayout.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QLockFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPoint>
#include <QPointF>
#include <cmath>

namespace glass_widgets {
// Separate from joint-layout: switching to the shelf never replaces the
// original grid position/size, or the native desktop membership journal.
struct City {
    QString name;
    double lat=0.,lon=0.;
    bool configured()const{return !name.isEmpty();}
    bool valid()const{
        return name.size()<=96&&!name.contains(QChar::Null)&&
            std::isfinite(lat)&&std::isfinite(lon)&&qAbs(lat)<=90.&&qAbs(lon)<=180.&&
            (configured()?name==name.simplified():lat==0.&&lon==0.);
    }
    bool operator==(const City& other)const{return name==other.name&&lat==other.lat&&lon==other.lon;}
};
struct Week {
    bool visible=false,pinned=false,collapsed=false;
    QPoint anchor{30,30};
    QString screen;
    card_appearance::Settings style;
    City city;
};
struct Shelf {
    bool enabled=false,placed=false,collapsed=false;
    QPointF anchor;
    double height=aero_dock::defaultHeight;
    int scroll=0;
    int edge=1; // -1 left edge, 0 free, +1 right edge. Y is always user-adjustable.
};
struct Preferences {
    Week week;
    QMap<QString,Shelf> shelves;
};
inline bool sane(double x,double y){return std::isfinite(x)&&std::isfinite(y)&&qAbs(x)<=1000000&&qAbs(y)<=1000000;}
inline bool valid(const Preferences& v){
    const auto& a=v.week;
    if(!a.city.valid()||!sane(a.anchor.x(),a.anchor.y())||a.screen.size()>260||
       !card_appearance::validForKind(a.style,QStringLiteral("grid"))||
       v.shelves.size()>int(card_identity::MaxCards))return false;
    for(auto i=v.shelves.constBegin();i!=v.shelves.constEnd();++i)
        if(!card_identity::validId(i.key().toStdString())||!sane(i->anchor.x(),i->anchor.y())||
           !std::isfinite(i->height)||i->height<=0.||i->height>20000.||i->scroll<0||i->scroll>1000000||
           i->edge< -1||i->edge>1)return false;
    return true;
}
inline QJsonObject encode(const Preferences& v){
    QJsonObject shelves;
    for(auto it=v.shelves.constBegin();it!=v.shelves.constEnd();++it)
        shelves.insert(it.key(),QJsonObject{{"enabled",it->enabled},{"placed",it->placed},{"folded",it->collapsed},
            {"x",it->anchor.x()},{"y",it->anchor.y()},{"height",it->height},{"scroll",it->scroll},
            {"edge",it->edge}});
    const auto& a=v.week;
    QJsonObject week{{"visible",a.visible},{"pinned",a.pinned},{"folded",a.collapsed},{"x",a.anchor.x()},
        {"y",a.anchor.y()},{"screen",a.screen},{"color",a.style.color.name()},{"transparency",a.style.transparency},
        {"city",a.city.name},{"latitude",a.city.lat},{"longitude",a.city.lon}};
    return {{"version",2},{"week",week},{"shelves",shelves}};
}
inline bool decode(const QJsonObject& root,Preferences& out){
    if(root.value("version").toInt()!=2||!root.value("week").isObject()||!root.value("shelves").isObject())return false;
    Preferences v;
    auto& a=v.week;
    const auto w=root.value("week").toObject();
    a.visible=w.value("visible").toBool();a.pinned=w.value("pinned").toBool();
    a.collapsed=w.value("folded").toBool();a.anchor={w.value("x").toInt(),w.value("y").toInt()};
    a.screen=w.value("screen").toString();
    a.style.color=QColor(w.value("color").toString());a.style.transparency=w.value("transparency").toInt(-1);
    a.city={w.value("city").toString(),w.value("latitude").toDouble(),w.value("longitude").toDouble()};
    const auto shelves=root.value("shelves").toObject();
    for(auto i=shelves.constBegin();i!=shelves.constEnd();++i){
        auto b=i.value().toObject();
        v.shelves.insert(i.key(),{b.value("enabled").toBool(),b.value("placed").toBool(),b.value("folded").toBool(),
            {b.value("x").toDouble(),b.value("y").toDouble()},b.value("height").toDouble(),b.value("scroll").toInt(-1),b.value("edge").toInt(2)});
    }
    // Reject noncanonical types and future fields instead of silently dropping data.
    if(!valid(v)||encode(v)!=root)return false;
    out=std::move(v);return true;
}
// Version 1 stored a bottom strip width and X/Y. These are not meaningful
// heights or positions on the side. Check the entire old shape before conversion.
// Preserve the user's grid, fold, offset, clock and opt-in city, not its old width.
inline bool importHorizontal(const QJsonObject& root,Preferences& out){
    if(root.value("version")!=QJsonValue(1)||!root.value("shelves").isObject())return false;
    auto object=root;
    auto shelves=object.value("shelves").toObject();
    for(auto it=shelves.begin();it!=shelves.end();++it){
        auto old=it.value().toObject();
        const auto x=old.value("x"),y=old.value("y"),w=old.value("width");
        if(old.size()!=7||!old.value("placed").isBool()||!x.isDouble()||!y.isDouble()||
           !sane(x.toDouble(),y.toDouble())||!w.isDouble()||!(w.toDouble()>0.&&w.toDouble()<=20000.)||
           !old.value("scroll").isDouble()||!old.value("folded").isBool()||!old.value("enabled").isBool())return false;
        old.remove("width");
        old["height"]=aero_dock::defaultHeight;old["edge"]=1;
        old["x"]=0;old["y"]=0;old["placed"]=false;
        it.value()=old;
    }
    object["version"]=2;object["shelves"]=shelves;
    return decode(object,out);
}
class Store {
    QString file_,legacy_;
    QByteArray original_,legacyBytes_;
    bool writable_=false;
    static bool read(const QString& file,QByteArray& bytes){
        const QFileInfo info(file);
        if(info.isSymLink()||info.isJunction())return false;
        if(!info.exists()){bytes.clear();return true;}
        QFile f(file);
        if(!info.isFile()||info.size()<=0||info.size()>65536||!f.open(QIODevice::ReadOnly))return false;
        bytes=f.read(65537);return f.atEnd()&&bytes.size()==info.size()&&bytes.size()<=65536;
    }
public:
    static QString pathFor(const QString& layout){return layout+QStringLiteral(".widgets-v2.json");}
    static QString legacyPath(const QString& layout){return layout+QStringLiteral(".widgets-v1.json");}
    bool load(const QString& layout,Preferences& v){
        v={};writable_=false;file_=pathFor(layout);legacy_=legacyPath(layout);legacyBytes_.clear();
        if(!QFileInfo(layout).isAbsolute()||!read(file_,original_))return false;
        if(original_.isEmpty()){
            if(!read(legacy_,legacyBytes_))return false;
            if(!legacyBytes_.isEmpty()&&!importHorizontal(QJsonDocument::fromJson(legacyBytes_).object(),v))return false;
        }else if(!decode(QJsonDocument::fromJson(original_).object(),v))return false;
        return writable_=true;
    }
    bool writable()const{return writable_;}
    bool save(const Preferences& v,QString* error){
        auto reject=[error](QString reason){if(error)*error=std::move(reason);return false;};
        if(!writable_||!valid(v))return reject(QStringLiteral("组件设置格式异常，未覆盖原配置。"));
        QLockFile lock(file_+QStringLiteral(".lock"));
        if(!lock.tryLock(0))return reject(QStringLiteral("组件设置正在使用，请稍后重试。"));
        QByteArray now;
        if(!read(file_,now)||now!=original_||
           (original_.isEmpty()&&(!read(legacy_,now)||now!=legacyBytes_)))return reject(QStringLiteral("组件设置已在其他地方更改，请重新启动后再试。"));
        const auto bytes=QJsonDocument(encode(v)).toJson(QJsonDocument::Compact);
        if(bytes==original_)return true;
        QSaveFile out(file_);out.setDirectWriteFallback(false);
        if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())
            return reject(QStringLiteral("无法保存组件设置，请检查配置目录。"));
        original_=bytes;
        return true;
    }
};
} // namespace glass_widgets
