#pragma once
#include "MemoTypes.hpp"
#include <QTimeZone>
namespace memo {
enum class LocalChoice {Reject,Before,After};
struct LocalTimeResult {Outcome status;std::optional<QDateTime> utc;bool ambiguous=false;};
Outcome validate(const Snapshot&);
Outcome admitCard(const Snapshot&,int nativeCardCount,int pendingCreates);
QVector<Id> orderedTasks(const Snapshot&,const Id& cardId,bool completed);
std::optional<QDateTime> effectiveAt(const Task&);
QVector<Ticket> due(const Snapshot&,QDateTime nowUtc);
Outcome applyTaskEdit(Task& next,const std::optional<Task>& old,QDateTime nowUtc,bool pastConfirmed);
LocalTimeResult localToUtc(QDate,QTime,const QTimeZone&,LocalChoice);
bool validUtc(const QDateTime&);
}
