#pragma once

#include "CardIdentity.h"
#include <QColor>
#include <QMap>
#include <QString>

// Appearance preferences are independent from native membership and positions.
// Only file cards use fileFontSize; grid glyphs and label sizes remain fixed.
namespace card_appearance {
inline constexpr int MinTransparency=0;
inline constexpr int MaxTransparency=90;
inline constexpr int DefaultFileFontSize=16;
inline constexpr int MinFileFontSize=12;
inline constexpr int MaxFileFontSize=24;
struct Settings {
    int transparency=36;
    QColor color=QColor(QStringLiteral("#C7E5FB"));
    int fileFontSize=DefaultFileFontSize;
};
inline bool operator==(const Settings& a,const Settings& b) {
    return a.transparency==b.transparency&&a.color==b.color&&a.fileFontSize==b.fileFontSize;
}
inline bool operator!=(const Settings& a,const Settings& b) { return !(a==b); }
inline bool valid(const Settings& value) {
    return value.transparency>=MinTransparency&&value.transparency<=MaxTransparency&&
           value.color.isValid()&&value.color.alpha()==255&&value.color.spec()==QColor::Rgb&&
           value.fileFontSize>=MinFileFontSize&&value.fileFontSize<=MaxFileFontSize;
}
using SettingsMap=QMap<QString,Settings>;
inline SettingsMap defaults() {
    return {{QStringLiteral("grid-1"),Settings{}},{QStringLiteral("files-1"),Settings{}}};
}
inline bool valid(const SettingsMap& values) {
    return values.size()==2&&values.contains(QStringLiteral("grid-1"))&&
           values.contains(QStringLiteral("files-1"))&&
           valid(values.value(QStringLiteral("grid-1")))&&
           valid(values.value(QStringLiteral("files-1")))&&
           values.value(QStringLiteral("grid-1")).fileFontSize==DefaultFileFontSize;
}

using Catalog=QMap<QString,QString>; // stable card ID -> presentation kind

inline bool supportsFileFont(const QString& kind) {
    return kind==u"files";
}

inline bool validCatalog(const Catalog& catalog) {
    if (catalog.isEmpty()||catalog.size()>static_cast<qsizetype>(card_identity::MaxCards)) return false;
    for (auto it=catalog.cbegin();it!=catalog.cend();++it)
        if (!(it.value()==u"grid"||supportsFileFont(it.value()))||
            !card_identity::validId(it.key().toStdString())) return false;
    return true;
}

inline SettingsMap defaults(const Catalog& catalog) {
    SettingsMap values;
    for (auto it=catalog.cbegin();it!=catalog.cend();++it)
        values.insert(it.key(),Settings{});
    return values;
}

inline bool validForKind(const Settings& value,const QString& kind) {
    return valid(value)&&(supportsFileFont(kind)||(kind==u"grid"&&value.fileFontSize==DefaultFileFontSize));
}

inline bool valid(const SettingsMap& values,const Catalog& catalog) {
    if (values.size()!=catalog.size()||!validCatalog(catalog)) return false;
    for (auto it=catalog.cbegin();it!=catalog.cend();++it) {
        const auto value=values.constFind(it.key());
        if (value==values.cend()||!validForKind(value.value(),it.value())) return false;
    }
    return true;
}

// Stage an explicit edit in memory. The caller publishes it only after saving.
inline bool apply(SettingsMap& values,const Catalog& catalog,const QString& sourceId,
                  const Settings& update,bool all) {
    const auto source=catalog.constFind(sourceId);
    if (source==catalog.cend()||!validForKind(update,source.value())||!valid(values,catalog)) return false;
    const bool copyFont=supportsFileFont(source.value());
    for (auto it=catalog.cbegin();it!=catalog.cend();++it) {
        if (!all&&it.key()!=sourceId) continue;
        auto& value=values[it.key()];
        value.transparency=update.transparency;
        value.color=update.color;
        if (copyFont&&supportsFileFont(it.value())) value.fileFontSize=update.fileFontSize;
    }
    return true;
}

}
