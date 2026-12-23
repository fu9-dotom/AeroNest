#include "Event.hpp"
#include <QJsonDocument>
#include <QJsonObject>

namespace studio::rail {
bool validId(QStringView value) {
    if (value.isEmpty() || value.size()>128) return false;
    for (auto ch:value) {
        ushort c=ch.unicode();
        if (!(c>='0'&&c<='9') && !(c>='A'&&c<='Z') && !(c>='a'&&c<='z') && c!='-' && c!='_') return false;
    }
    return true;
}

bool validProjectAlias(const QString& text) {
    if (text.trimmed().isEmpty() || text.size()>80 || text==u"." || text==u"..") return false;
    for (QChar c:text) {
        if (c==u'/' || c==u'\\' || c==u':' || c==u'\u2028' || c==u'\u2029' ||
            c.category()==QChar::Other_Control || c.category()==QChar::Other_Format) return false;
    }
    return QString::fromUtf8(text.toUtf8())==text;
}
namespace {
// QJsonObject retains only the last value of a duplicate key. Our schema is flat.
qsizetype fields(QByteArrayView bytes) {
    bool inside=false, escaped=false;
    qsizetype count=0;
    for (char c:bytes) {
        if (escaped) { escaped=false; continue; }
        if (inside && c=='\\') { escaped=true; continue; }
        if (c=='"') inside=!inside;
        else if (!inside && c==':') ++count;
    }
    return count;
}
struct Mapping {QStringView name; Kind kind; bool ownerOnly=false; bool request=false;};
constexpr Mapping entries[]{
    {u"submit",Kind::Submit},{u"begin",Kind::Begin},{u"askSoon",Kind::AskSoon},
    {u"stopCandidate",Kind::StopCandidate},{u"interrupted",Kind::Interrupted},
    {u"waitApproval",Kind::WaitApproval,true,true},{u"waitInput",Kind::WaitInput,true,true},
    {u"resolved",Kind::Resolved,true,true},{u"done",Kind::Done,true},{u"failed",Kind::Failed,true}
};
}
std::optional<Event> decode(QByteArrayView line,Source origin) {
    if (origin==Source::Local) return {}; // Local summaries are not pipe messages.
    if (line.isEmpty() || line.size()>maxFrame || !line.isValidUtf8() ||
        line.contains('\n') || line.contains('\r')) return {};
    const auto doc=QJsonDocument::fromJson(line.toByteArray());
    if (!doc.isObject()) return {};
    const auto o=doc.object();
    if (o.size()!=fields(line)) return {};
    Event e;
    e.source=origin;
    e.chat=o.value("chat").toString(); e.turn=o.value("turn").toString();
    e.project=o.value("project").toString();
    const auto n=o.value("seq").toInteger(-1);
    if (!validId(e.chat) || !validId(e.turn) || !validProjectAlias(e.project) || n<=0) return {};
    e.seq=quint64(n);
    const auto k=o.value("kind").toString();
    for (const auto& mapping:entries) {
        if (mapping.name!=k) continue;
        if (mapping.ownerOnly && origin!=Source::Owner) return {};
        if (o.size()!=(mapping.request?6:5)) return {};
        if (mapping.request) {
            e.request=o.value("request").toString();
            if (!validId(e.request)) return {};
        }
        e.kind=mapping.kind;
        return e;
    }
    return {};
}
} // namespace studio::rail
