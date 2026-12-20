#pragma once

#include "NativeLayoutStore.h"
#include "DynamicMembership.hpp"

namespace native_card_ui {
struct DynamicJointSnapshot {
    native_layout::Workspace layout;
    card_membership::dynamic::Snapshot membership;
    int sourceVersion = 1;
};

class DynamicJointStore {
    using Snapshot = DynamicJointSnapshot;
    static constexpr qint64 MaxBytes = desktop_position_protocol::WorkspaceBytes;

public:
    static QByteArray encode(const Snapshot& value,QString* error=nullptr) {
        const auto invalid = [&](const QString& message) {
            if (error) *error = message;
            return QByteArray{};
        };
        if ((value.sourceVersion < 1 || value.sourceVersion > native_layout::CurrentVersion) || value.layout.version != value.sourceVersion)
            return invalid(QStringLiteral("Joint and workspace versions must match"));
        const auto layout = native_layout::encode(value.layout,error);
        if (layout.isEmpty()) return {};
        if (!card_membership::dynamic::validSnapshot(value.membership) ||
            value.membership.rows.size() != static_cast<std::size_t>(value.layout.cards.size()))
            return invalid(QStringLiteral("Invalid joint membership or positions"));

        // A workspace owns card order. Require an exact corresponding row for
        // each card, so inconsistent projections never silently lose items.
        for (const auto& card : value.layout.cards) {
            const auto row = value.membership.rows.find(card.id.toStdString());
            if (row == value.membership.rows.end() || row->second.size() != static_cast<std::size_t>(card.itemIds.size()))
                return invalid(QStringLiteral("Workspace and membership rows must match"));
            for (qsizetype i = 0; i < card.itemIds.size(); ++i)
                if (row->second[static_cast<std::size_t>(i)] != card.itemIds[i].toStdString())
                    return invalid(QStringLiteral("Workspace and membership item order must match"));
        }
        QJsonObject points;
        for (const auto& entry : value.membership.positions) {
            const auto id = QString::fromStdString(entry.first);
            if (id.toStdString() != entry.first) return invalid(QStringLiteral("Invalid UTF-8 position identity"));
            points[id] = QJsonArray{entry.second.x,entry.second.y};
        }
        auto bytes = QJsonDocument(QJsonObject{
            {"version",value.sourceVersion},{"revision",QString::number(value.membership.revision)},
            {"workspace",QJsonDocument::fromJson(layout).object()},{"positions",points}
        }).toJson(QJsonDocument::Compact);
        if (bytes.size() > MaxBytes) return invalid(QStringLiteral("工作区配置文件过大，请检查是否有异常路径或位置记录。"));
        try {
            // In particular, do not write legacy in-memory text if it cannot
            // round-trip through the existing strict joint decoder.
            const auto raw = bytes.toStdString();
            desktop_position_protocol::Parser(raw,MaxBytes).validate();
        } catch (const std::runtime_error& failure) {
            return invalid(QStringLiteral("Invalid joint JSON: %1").arg(QString::fromUtf8(failure.what())));
        }
        if (error) error->clear();
        return bytes;
    }

    static bool save(const QString& path,const Snapshot& value,QString* error=nullptr) {
        const auto bytes = encode(value,error);
        if (bytes.isEmpty()) return false;
        QString absolute;
        if (!native_layout::detail::checkedPath(path,&absolute,error)) return false;
        QSaveFile file(absolute);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            return native_layout::detail::fail(error,QStringLiteral("Could not atomically save joint state: %1").arg(file.errorString()));
        if (error) error->clear();
        return true;
    }

    static std::optional<Snapshot> load(const QString& path) {
        try {
            QString absolute;
            if (!native_layout::detail::checkedPath(path,&absolute,nullptr)) return {};
            QFile file(absolute);
            if (!file.open(QIODevice::ReadOnly)) return {};
            if (file.size()<0 || file.size()>MaxBytes) return {};
            const auto bytes = file.read(MaxBytes+1);
            if (file.error() != QFileDevice::NoError || bytes.size() > MaxBytes) return {};
            // Qt would collapse duplicate object keys, including escaped aliases.
            const auto raw = bytes.toStdString();
            desktop_position_protocol::Parser(raw,MaxBytes).validate();
            const auto document = QJsonDocument::fromJson(bytes);
            if (!document.isObject()) return {};
            const auto root = document.object();
            int version = 0;
            if (!native_layout::detail::fields(root,{"version","revision","workspace","positions"}) ||
                !native_layout::detail::integer(root.value("version"),1,native_layout::CurrentVersion,&version) ||
                !root.value("revision").isString() || !root.value("workspace").isObject() ||
                !root.value("positions").isObject()) return {};

            const auto revision = root.value("revision").toString();
            bool ok = false;
            const auto rev = revision.toULongLong(&ok);
            if (!ok || QString::number(rev) != revision) return {};
            const auto layoutBytes = QJsonDocument(root.value("workspace").toObject()).toJson(QJsonDocument::Compact);
            auto layout = native_layout::decode(layoutBytes);
            if (layout.status != native_layout::LoadStatus::Loaded || layout.workspace.version != version) return {};
            const auto journal = QJsonDocument(QJsonObject{{"version",1},{"positions",root.value("positions")}})
                .toJson(QJsonDocument::Compact).toStdString();

            Snapshot out{std::move(layout.workspace),{},version};
            out.membership.revision = rev;
            out.membership.positions = desktop_position_protocol::Parser(journal,MaxBytes).document(true);
            for (const auto& card : out.layout.cards) {
                auto& row = out.membership.rows[card.id.toStdString()];
                row.reserve(static_cast<std::size_t>(card.itemIds.size()));
                for (const auto& item : card.itemIds) row.push_back(item.toStdString());
            }
            if (!card_membership::dynamic::validSnapshot(out.membership)) return {};
            return out;
        } catch (...) {
            return {};
        }
    }
};
} // namespace native_card_ui
