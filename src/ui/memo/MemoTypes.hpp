#pragma once
#include <QColor>
#include <QDateTime>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <functional>
#include <optional>
namespace memo {
using Id=QString;
inline constexpr int MaxCards=32,MaxTasks=512,MaxTitle=200,MaxNote=4000;
inline constexpr qint64 MaxBytes=16*1024*1024;
struct Style {int transparency=2;QColor color=QColor("#FFF3BF");int fontSize=19;};
// anchorDip is the preferred local origin of the strip, not a temporary
// top-left forced by expanding into the available work area (schema v2).
struct Pose {QPointF anchorDip{30,240};QSizeF expandedSizeDip{360,234};bool collapsed=false;int scroll=0;QString screenName;};
enum class ReminderKind {Off,AtDeadline,BeforeDeadline,Absolute};
struct Reminder {ReminderKind kind=ReminderKind::Off;int leadMinutes=0;std::optional<QDateTime> atUtc;quint64 revision=1,submittedRevision=0;bool unread=false;};
struct Task {Id id,cardId;QString title,note,zoneId;std::optional<QDateTime> dueAtUtc,completedAtUtc;QDateTime createdAtUtc,updatedAtUtc;bool done=false;quint64 version=1;Reminder reminder;};
struct Card {Id id;QString name;Pose pose;Style style;bool pinned=false;};
struct Snapshot {quint64 revision=0;QVector<Card> cards;QVector<Task> tasks;};
struct Ticket {Id taskId;quint64 reminderRevision=0;};
enum class ErrorCode {None,Invalid,Limit,Stale,Busy,ReadOnly,Io,NeedsPastConfirmation,Closing,Presentation};
struct Outcome {ErrorCode code=ErrorCode::None;QString message;bool ok()const{return code==ErrorCode::None;}};
using Done=std::function<void(Outcome)>;
inline Outcome failure(ErrorCode c,QString message){return {c,std::move(message)};}
struct Draft {QString title,note,zoneId;std::optional<QDateTime> dueAtUtc;ReminderKind kind=ReminderKind::Off;int leadMinutes=0;std::optional<QDateTime> atUtc;};
struct Notice {QVector<Ticket> tickets;QString title,body;};
}
