#pragma once
#include <QByteArrayView>
#include <QString>
#include <optional>

namespace studio::rail {
enum class Source { Hook, Owner, Local };
enum class Kind {
    Submit, Begin, AskSoon, StopCandidate, Interrupted,
    WaitApproval, WaitInput, Resolved, Done, Failed,
    ActiveSnapshot, Finalizing, Unavailable // in-process only; never accepted by decode()
};
struct Event {
    Source source=Source::Hook;
    QString chat, turn, project, request;
    Kind kind=Kind::Submit;
    quint64 seq=0;
    bool approvalFlag=false, inputFlag=false;
};
inline constexpr char defaultPipe[]="AeroNest.Codex.Status.v1";
inline constexpr qsizetype maxFrame=4096;
bool validId(QStringView value);
bool validProjectAlias(const QString& text);
std::optional<Event> decode(QByteArrayView line, Source origin);
} // namespace studio::rail
