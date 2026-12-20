#pragma once
#include "CardIdentity.h"
#include "CardName.h"
#include "TabPosition.h"
#include "DesktopPositionProtocol.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPointF>
#include <QSaveFile>
#include <QSet>
#include <QSizeF>
#include <QStringList>
#include <QThread>
#include <QVector>
#include <cmath>
#include <limits>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace native_layout {
struct CardState {
    QString id, kind, name;
    QPointF anchorDip;
    QSizeF expandedSizeDip;
    bool collapsed = false;
    int scrollOffset = 0;
    QStringList itemIds;
    bool pinned = false;
};
// Groups reference cards, never their contents. Original frames remain available
// for detaching; scroll position, style and membership belong to each page.
struct TabGroup {
    QStringList pages;
    QString active;
    QPointF anchorDip;
    QSizeF expandedSizeDip;
    bool collapsed=false, pinned=false;
    card_tabs::Position position=card_tabs::Position::Top;
};
struct Workspace {
    int version = 1;
    QVector<CardState> cards;
    QVector<TabGroup> groups;
};
inline constexpr int CurrentVersion=5;
inline int versionForWrite(const Workspace& w){
    // Keep older readers working until a side rail has actually been chosen.
    if(w.version>=5)return w.version;
    for(const auto& group:w.groups)if(group.position!=card_tabs::Position::Top)return 5;
    return w.version>=4 || !w.groups.isEmpty()?4:3;
}
inline const TabGroup* groupFor(const Workspace& w,const QString& id) {
    for(const auto& group:w.groups) if(group.pages.contains(id))return &group;
    return nullptr;
}
inline bool pageVisible(const Workspace& w,const QString& id) {
    const auto* group=groupFor(w,id);
    return !group||group->active==id;
}
inline CardState frameFor(const Workspace& w,const CardState& card) {
    auto result=card;
    if(const auto* group=groupFor(w,card.id)){
        result.anchorDip=group->anchorDip;
        result.expandedSizeDip=group->expandedSizeDip;
        result.collapsed=group->collapsed;
        result.pinned=group->pinned;
    }
    return result;
}
enum class LoadStatus { Missing, Loaded, Invalid, IoError };
struct LoadResult {
    LoadStatus status = LoadStatus::Invalid;
    Workspace workspace;
    QString error;
    QByteArray bytes;
};
namespace detail {
inline constexpr qint64 MaxBytes = desktop_position_protocol::WorkspaceBytes;
inline bool fail(QString *error, const QString &message) {
    if (error) *error = message;
    return false;
}
inline bool bounded(double v, double low, double high) {
    return std::isfinite(v) && v >= low && v <= high;
}
inline bool validCardCount(int version,qsizetype count) {
    return (version == 1 && count == 2) ||
           ((version >= 2 && version <= CurrentVersion) && count >= 1 && count <= static_cast<qsizetype>(card_identity::MaxCards));
}
inline bool validWorkspace(const Workspace &w, QString *error) {
    if (!validCardCount(w.version,w.cards.size()))
        return fail(error, w.version == 1 ? QStringLiteral("Expected schema version 1 and exactly two cards") :
                                          QStringLiteral("Expected schema version 2–5 and one to 32 cards"));
    QSet<QString> cards, items;
    for (const auto &c : w.cards) {
        const bool identity = w.version == 1 ?
            ((c.id == u"grid-1" && c.kind == u"grid") || (c.id == u"files-1" && c.kind == u"files")) :
            ((c.kind == u"grid" || c.kind == u"files") && card_identity::validId(c.id.toStdString()));
        if (!identity || cards.contains(c.id))
            return fail(error, QStringLiteral("Invalid or duplicate card identity/kind"));
        cards.insert(c.id);
        // Persistence bounds the raw stored title because it preserves it
        // verbatim. V1 otherwise keeps its historical length-only behavior.
        if (c.name.size() > card_name::MaxUnits)
            return fail(error,QStringLiteral("Invalid name, DIP geometry, or scroll offset"));
        if (w.version >= 2 && !card_name::normalize(c.name,nullptr,error)) return false;
        if (w.version < 3 && c.pinned)
            return fail(error,QStringLiteral("Pinned cards require schema version 3"));
        if (!bounded(c.anchorDip.x(), -1000000, 1000000) ||
            !bounded(c.anchorDip.y(), -1000000, 1000000) ||
            !bounded(c.expandedSizeDip.width(), 1, 20000) ||
            !bounded(c.expandedSizeDip.height(), 1, 20000) ||
            c.scrollOffset < 0)
            return fail(error, QStringLiteral("Invalid name, DIP geometry, or scroll offset"));
        for (const auto &id : c.itemIds) {
            if (id.size() > 32768 || id.contains(QChar::Null) || (w.version >= 2 && !id.isValidUtf16()) ||
                !((id.startsWith(u"file:") && id.size() > 5) ||
                  (id.startsWith(u"shell:") && id.size() > 6)))
                return fail(error, QStringLiteral("Invalid item reference"));
            const QString key = id.toCaseFolded();
            if (items.contains(key)) return fail(error, QStringLiteral("Duplicate item membership"));
            items.insert(key);
        }
    }
    if(w.version<4 && !w.groups.isEmpty())
        return fail(error,QStringLiteral("Tab groups require schema version 4 or newer"));
    QSet<QString> assigned;
    for(const auto& group:w.groups) {
        if(card_tabs::positionName(group.position).isEmpty()||
           (w.version<5&&group.position!=card_tabs::Position::Top))
            return fail(error,QStringLiteral("Invalid tab position for layout version"));
        if(group.pages.size()<2 || !group.pages.contains(group.active) ||
           !bounded(group.anchorDip.x(),-1000000,1000000) ||
           !bounded(group.anchorDip.y(),-1000000,1000000) ||
           !bounded(group.expandedSizeDip.width(),1,20000) ||
           !bounded(group.expandedSizeDip.height(),1,20000))
            return fail(error,QStringLiteral("Invalid tab group or frame"));
        for(const auto& id:group.pages){
            if(!cards.contains(id)||assigned.contains(id))
                return fail(error,QStringLiteral("Unknown or repeated tab page"));
            assigned.insert(id);
        }
    }
    if (error) error->clear();
    return true;
}
inline bool fields(const QJsonObject &object, const QStringList &expected) {
    if (object.size() != expected.size()) return false;
    for (const auto &name : expected) if (!object.contains(name)) return false;
    return true;
}
inline bool integer(const QJsonValue &v, int low, int high, int *out) {
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (!bounded(d, low, high) || std::floor(d) != d) return false;
    *out = int(d);
    return true;
}
inline bool pair(const QJsonValue &v, double low, double high, double *x, double *y) {
    if (!v.isArray()) return false;
    const auto a = v.toArray();
    if (a.size() != 2 || !a[0].isDouble() || !a[1].isDouble()) return false;
    *x = a[0].toDouble(); *y = a[1].toDouble();
    return bounded(*x, low, high) && bounded(*y, low, high);
}
// Inspect every existing component, including junctions which QFileInfo::isSymLink
// does not cover. No parent/target link is followed deliberately by the store.
inline bool checkedPath(const QString &path, QString *absolute, QString *error) {
    if (path.isEmpty() || path.contains(QChar::Null) || !QFileInfo(path).isAbsolute())
        return fail(error, QStringLiteral("Layout path must be an absolute file path"));
    *absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QString at = *absolute;
    bool target = true;
    for (;;) {
        const QFileInfo info(at);
        if (info.isSymLink() || info.isJunction())
            return fail(error, QStringLiteral("Layout path contains a link or reparse point"));
#ifdef Q_OS_WIN
        const auto native = QDir::toNativeSeparators(at).toStdWString();
        const DWORD attr = GetFileAttributesW(native.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            const DWORD e = GetLastError();
            if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND)
                return fail(error, QStringLiteral("Could not inspect layout path (%1)").arg(e));
        } else {
            if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
                return fail(error, QStringLiteral("Layout path contains a reparse point"));
            if ((!target && !(attr & FILE_ATTRIBUTE_DIRECTORY)) ||
                (target && (attr & FILE_ATTRIBUTE_DIRECTORY)))
                return fail(error, QStringLiteral("Layout path has an unexpected component type"));
        }
#else
        if (info.exists() && (target ? !info.isFile() : !info.isDir()))
            return fail(error, QStringLiteral("Layout path has an unexpected component type"));
#endif
        const QString parent = info.absolutePath();
        if (parent == at) break;
        at = parent;
        target = false;
    }
    return true;
}
} // namespace detail

inline QByteArray encode(const Workspace &w, QString *error = nullptr) {
    if (!detail::validWorkspace(w, error)) return {};
    QJsonArray cards;
    for (const auto &c : w.cards) {
        QJsonArray items;
        for (const auto &id : c.itemIds) items.append(id);
        QJsonObject card{
            {"id", c.id}, {"kind", c.kind}, {"name", c.name},
            {"anchorDip", QJsonArray{c.anchorDip.x(), c.anchorDip.y()}},
            {"expandedSizeDip", QJsonArray{c.expandedSizeDip.width(), c.expandedSizeDip.height()}},
            {"collapsed", c.collapsed}, {"scrollOffset", c.scrollOffset}, {"itemIds", items}
        };
        if (w.version >= 3) card.insert(QStringLiteral("pinned"),c.pinned);
        cards.append(card);
    }
    QJsonObject root{{"version",w.version},{"cards",cards}};
    if(w.version>=4){
        QJsonArray groups;
        for(const auto& group:w.groups){
            QJsonObject entry{
                {"pages",QJsonArray::fromStringList(group.pages)},{"active",group.active},
                {"anchorDip",QJsonArray{group.anchorDip.x(),group.anchorDip.y()}},
                {"expandedSizeDip",QJsonArray{group.expandedSizeDip.width(),group.expandedSizeDip.height()}},
                {"collapsed",group.collapsed},{"pinned",group.pinned}
            };
            if(w.version>=5)entry.insert(QStringLiteral("position"),card_tabs::positionName(group.position));
            groups.append(entry);
        }
        root.insert(QStringLiteral("groups"),groups);
    }
    const QByteArray bytes=QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (bytes.size() > detail::MaxBytes) {
        detail::fail(error, QStringLiteral("Encoded layout exceeds the workspace byte budget"));
        return {};
    }
    if (error) error->clear();
    return bytes;
}

inline LoadResult decode(const QByteArray &bytes) {
    LoadResult result;
    result.bytes = bytes;
    const auto invalid = [&](const QString &message) { result.error = message; return result; };
    if (bytes.size() > detail::MaxBytes) return invalid(QStringLiteral("Layout exceeds the workspace byte budget"));
    // Validate original tokens before Qt can coalesce duplicate fields. Enforce
    // the result for v2 and later, so old v1 JSON keeps the legacy decoder behavior.
    QString strictError;
    try {
        const auto raw = bytes.toStdString();
        desktop_position_protocol::Parser(raw,detail::MaxBytes).validate();
    } catch (const std::runtime_error &failure) {
        strictError = QString::fromUtf8(failure.what());
    }
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject())
        return invalid(QStringLiteral("Invalid layout JSON: %1").arg(parse.errorString()));
    const auto root = doc.object();
    int version = 0;
    if (!detail::integer(root.value("version"),1,CurrentVersion,&version) ||
        !(version>=4 ? (detail::fields(root,{"version","cards","groups"}) && root.value("groups").isArray())
                     : detail::fields(root,{"version","cards"})) ||
        !root.value("cards").isArray())
        return invalid(QStringLiteral("Invalid layout root schema"));
    if (version >= 2 && !strictError.isEmpty())
        return invalid(QStringLiteral("Invalid layout JSON: %1").arg(strictError));
    const auto cards = root.value("cards").toArray();
    if (!detail::validCardCount(version,cards.size()))
        return invalid(version == 1 ? QStringLiteral("Expected exactly two cards") :
                                     QStringLiteral("Expected one to 32 cards"));
    Workspace workspace;
    workspace.version = version;
    for (const auto &value : cards) {
        if (!value.isObject()) return invalid(QStringLiteral("Card must be an object"));
        const auto c = value.toObject();
        QStringList expected{"id", "kind", "name", "anchorDip", "expandedSizeDip",
                             "collapsed", "scrollOffset", "itemIds"};
        if (version >= 3) expected.append(QStringLiteral("pinned"));
        if (!detail::fields(c, expected) ||
            !c.value("id").isString() || !c.value("kind").isString() ||
            !c.value("name").isString() || !c.value("collapsed").isBool() ||
            (version >= 3 && !c.value("pinned").isBool()) ||
            !c.value("itemIds").isArray())
            return invalid(QStringLiteral("Invalid card fields/types"));
        CardState state;
        state.id = c.value("id").toString(); state.kind = c.value("kind").toString();
        state.name = c.value("name").toString(); state.collapsed = c.value("collapsed").toBool();
        state.pinned = version >= 3 ? c.value("pinned").toBool() : false;
        double x = 0, y = 0, width = 0, height = 0;
        if (!detail::pair(c.value("anchorDip"), -1000000, 1000000, &x, &y) ||
            !detail::pair(c.value("expandedSizeDip"), 1, 20000, &width, &height) ||
            !detail::integer(c.value("scrollOffset"), 0, (std::numeric_limits<int>::max)(), &state.scrollOffset))
            return invalid(QStringLiteral("Invalid DIP geometry or scroll offset"));
        state.anchorDip = QPointF(x, y); state.expandedSizeDip = QSizeF(width, height);
        const auto items = c.value("itemIds").toArray();
        for (const auto &id : items) {
            if (!id.isString()) return invalid(QStringLiteral("Item reference must be a string"));
            state.itemIds.append(id.toString());
        }
        workspace.cards.append(state);
    }
    if(version>=4){
        const auto groups=root.value("groups").toArray();
        if(groups.size()>cards.size()/2)return invalid(QStringLiteral("Too many tab groups"));
        for(const auto& raw:groups){
            const auto g=raw.toObject();
            double x=0,y=0,w=0,h=0;
            QStringList expected{"pages","active","anchorDip","expandedSizeDip","collapsed","pinned"};
            if(version>=5)expected.append(QStringLiteral("position"));
            if(!detail::fields(g,expected) ||
               !g.value("pages").isArray() || !g.value("active").isString() ||
               !g.value("collapsed").isBool() || !g.value("pinned").isBool() ||
               !detail::pair(g.value("anchorDip"),-1000000,1000000,&x,&y) ||
               !detail::pair(g.value("expandedSizeDip"),1,20000,&w,&h))
                return invalid(QStringLiteral("Invalid tab group fields"));
            const auto pages=g.value("pages").toArray();
            if(pages.size()>cards.size())return invalid(QStringLiteral("Too many tab references"));
            TabGroup group;
            if(version>=5&&!card_tabs::readPosition(g.value("position").toString(),group.position))
                return invalid(QStringLiteral("Invalid tab position"));
            for(const auto& id:pages){
                if(!id.isString())return invalid(QStringLiteral("Invalid tab reference"));
                group.pages.append(id.toString());
            }
            group.active=g.value("active").toString();group.anchorDip={x,y};group.expandedSizeDip={w,h};
            group.collapsed=g.value("collapsed").toBool();group.pinned=g.value("pinned").toBool();
            workspace.groups.push_back(std::move(group));
        }
    }
    if (!detail::validWorkspace(workspace, &result.error)) return result;
    result.workspace = workspace;
    result.status = LoadStatus::Loaded;
    return result;
}

inline LoadResult load(const QString &path) {
    LoadResult result;
    QString absolute;
    if (!detail::checkedPath(path, &absolute, &result.error)) {
        result.status = LoadStatus::IoError;
        return result;
    }
    if (!QFileInfo::exists(absolute)) { result.status = LoadStatus::Missing; return result; }
    QFile file(absolute);
    if (!file.open(QIODevice::ReadOnly)) {
        result.status = LoadStatus::IoError; result.error = file.errorString(); return result;
    }
    const auto bytes = file.read(detail::MaxBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        result.status = LoadStatus::IoError; result.bytes = bytes;
        result.error = file.errorString(); return result;
    }
    return decode(bytes);
}

inline bool save(const QString &path, const Workspace &workspace, QString *error = nullptr) {
    const auto bytes = encode(workspace, error);
    if (bytes.isEmpty()) return false;
    QString absolute;
    if (!detail::checkedPath(path, &absolute, error)) return false;
    const QString parent = QFileInfo(absolute).absolutePath();
    if (!QDir().mkpath(parent)) return detail::fail(error, QStringLiteral("Could not create layout parent folder"));
    if (!detail::checkedPath(absolute, &absolute, error)) return false;
    for (int attempt = 1; attempt <= 3; ++attempt) {
        {
            QSaveFile file(absolute);
            file.setDirectWriteFallback(false);
            if (!file.open(QIODevice::WriteOnly)) return detail::fail(error, file.errorString());
            if (file.write(bytes) != bytes.size()) return detail::fail(error, file.errorString());
            if (file.commit()) { if (error) error->clear(); return true; }
            if (file.error() != QFileDevice::RenameError || attempt == 3)
                return detail::fail(error, file.errorString());
        } // A failed atomic-save object is destroyed before each retry.
        QThread::msleep(attempt == 1 ? 8 : 16);
        if (!detail::checkedPath(absolute, &absolute, error)) return false;
    }
    return detail::fail(error, QStringLiteral("Atomic layout save failed"));
}
} // namespace native_layout
