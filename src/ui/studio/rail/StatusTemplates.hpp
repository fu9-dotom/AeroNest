#pragma once
#include "Event.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>

namespace studio::rail::setup {
// Pure builders shared by the help panel and command line. They never load
// a user profile, start the helper or grant trust to a hook.
inline const QString toolName=QStringLiteral("aeronest_status");
inline const QMap<QString,QString> kinds{
    {"UserPromptSubmit","submit"},{"PreModelRequest","begin"},
    {"PreToolUse","begin"},{"PostToolUse","begin"},
    {"PreCompact","begin"},{"PostCompact","begin"},
    {"PermissionRequest","askSoon"},{"Stop","stopCandidate"},{"Interrupt","interrupted"}
};

inline QByteArray server(const QString& absoluteExecutable){
    const auto json=QJsonDocument(QJsonArray{absoluteExecutable}).toJson(QJsonDocument::Compact);
    return "[mcp_servers.aeronest]\ncommand = "+json.mid(1,json.size()-2)+"\n";
}
inline QByteArray hooks(const QString& alias){
    if(!validProjectAlias(alias)||alias!=alias.trimmed()||alias.contains('$')||
       alias.contains('{')||alias.contains('}'))return {};
    QJsonObject hooks;
    for(auto it=kinds.cbegin();it!=kinds.cend();++it){
        const QJsonObject input{{"event",it.key()},{"chat","${session_id}"},
                                {"turn","${turn_id}"},{"project",alias}};
        const QJsonObject tool{{"type","mcp_tool"},{"server","aeronest"},
            {"tool",toolName},{"input",input},{"timeout",1}};
        hooks.insert(it.key(),QJsonArray{QJsonObject{{"hooks",QJsonArray{tool}}}});
    }
    return QJsonDocument(QJsonObject{{"hooks",hooks}}).toJson(QJsonDocument::Indented);
}
} // namespace studio::rail::setup
