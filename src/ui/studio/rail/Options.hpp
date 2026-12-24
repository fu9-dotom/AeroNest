#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <optional>

namespace studio::rail {
struct Options {
    bool consent=false,avoidFps=false,showMeters=false;
    // Permission for Hook events never implies permission to read local status.
    bool localProgress=false;
    bool active() const {return localProgress||consent;}
    // Order doubles as the allowlist. Omitted items have no background work.
    bool localClaude=false,classic=false;
    // Colours apply to the island only, not desktop cards or the translator.
    QString tint=QStringLiteral("#101d33");
    int transparency=32;
    // Default values keep old, flat v1 settings byte-for-byte compatible.
    bool alwaysOnTop=true;
    int scalePercent=100;
    static constexpr int minScale=75,maxScale=150;
    static bool validScale(int value){return value>=minScale&&value<=maxScale;}
    std::optional<Options> withDisplay(const QString& key,const QJsonValue& value) const;
    static bool validTint(const QString& s) {
        if(s.size()!=7||s.front()!=u'#')return false;
        for(auto c:s.mid(1))if(!QStringLiteral("0123456789abcdefABCDEF").contains(c))return false;
        return true;
    }
    QJsonObject appearance() const{return {{"tint",tint},{"transparency",transparency}};}
    std::optional<Options> withAppearance(const QJsonObject& value) const;
    static QString catalog(){return QStringLiteral("caihdgrbpstf");}
    static QString defaults(){return QStringLiteral("cagrpstf");}
    QString widgets=defaults();
    bool autoFocus=true; // Follow activity inside the pill, never activate a client.
    static bool validWidgets(const QString& order){
        if(order.isEmpty()||order.size()>catalog().size())return false;
        for(const QChar c:order)if(!catalog().contains(c)||order.count(c)!=1)return false;
        return true;
    }
    // Each agent is independently selectable.
    // They take one tile, in the position of the first selected agent.
    static bool agent(QChar k){return QStringLiteral("caihd").contains(k);}
    static QString agents(const QString& order){
        QString result;
        for(const auto id:order)if(agent(id))result+=id;
        return result;
    }
    static QString tiles(const QString& order){
        QString result;
        for(const auto id:order){
            if(!agent(id))result+=id;
            else if(!result.contains('m'))result+='m';
        }
        return result;
    }
    static QString unfold(QString layout,const QString& original){
        return layout.replace(QStringLiteral("m"),agents(original));
    }
    bool wantsCodex()const{return active()&&(classic||widgets.contains('c'));}
    bool wantsClaude()const{return localClaude&&!classic&&widgets.contains('a');}
    bool reads(QChar k)const{
        if(k=='c')return wantsCodex();
        if(k=='a')return wantsClaude();
        // New readers require their own explicit selection; older settings never grant it.
        return !classic&&agent(k)&&widgets.contains(k);
    }
    QJsonObject json() const;
    static std::optional<Options> decode(const QJsonObject& obj);
    std::optional<Options> change(const QString& name,bool value) const;
};
class OptionsFile {
    QString path_;
    QByteArray original_;
    bool valid_=false,present_=false;
    bool read(QByteArray&,bool&) const;
public:
    bool writable() const {return valid_;}
    static QString pathFor(const QString& layout){return layout+QStringLiteral(".rail-v1.json");}
    Options load(const QString& layout);
    bool save(const Options& desired,QString& error);
};
} // namespace studio::rail
