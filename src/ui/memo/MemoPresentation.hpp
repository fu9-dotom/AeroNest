#pragma once
#include "MemoTypes.hpp"

namespace memo {
// Pure presentation data. Never store formatted times in MemoStore or use
// them as scheduler input. The existing minute/clock-change refresh supplies now.
struct RowView {
    Id id;
    QString title,detail;
    bool done=false,overdue=false,unread=false;
    QString deadline;
    QDateTime whenUtc;
    bool today=false;
};

inline QString localDeadline(const QDateTime& due,const QDate& today) {
    const auto date=due.date();
    const auto delta=today.daysTo(date);
    QString day;
    if(delta==-1)day=QStringLiteral("昨天");
    else if(delta==0)day=QStringLiteral("今天");
    else if(delta==1)day=QStringLiteral("明天");
    else if(delta>1&&delta<7)
        day=QStringLiteral("周")+QStringLiteral("一二三四五六日").at(date.dayOfWeek()-1);
    else day=date.toString(today.year()==date.year()?QStringLiteral("MM-dd"):QStringLiteral("yyyy-MM-dd"));
    return day+QStringLiteral(" ")+due.time().toString(QStringLiteral("HH:mm"));
}

inline RowView presentTask(const Task& task,const QDateTime& nowUtc) {
    RowView row;
    row.id=task.id;row.title=task.title;row.done=task.done;row.unread=task.reminder.unread;
    if(task.dueAtUtc&&task.dueAtUtc->isValid()){
        row.whenUtc=*task.dueAtUtc;
        const auto local=row.whenUtc.toLocalTime();
        const auto day=nowUtc.toLocalTime().date();
        row.today=local.date()==day;
        row.overdue=!row.done&&row.whenUtc<nowUtc;
        row.deadline=localDeadline(local,day);
        row.detail=(row.overdue?QStringLiteral("已逾期 · "):QString())+row.deadline;
    }
    if(row.unread){
        if(!row.detail.isEmpty())row.detail+=QStringLiteral(" · ");
        row.detail+=QStringLiteral("未读提醒");
    }
    return row;
}

struct Summary {
    int open=0,done=0,overdue=0,unread=0;
    QString next;
    bool lateOnly() const {return next.isEmpty()&&overdue>0;}
    QString count() const {return QStringLiteral("%1 项待办").arg(open);}
    QString collapsed() const {
        if(!next.isEmpty())return next;
        if(overdue)return QStringLiteral("%1 项已逾期").arg(overdue);
        return count();
    }
};
inline Summary summarize(const QVector<RowView>& rows) {
    Summary result;QDateTime nearest;
    for(const auto& row:rows){
        if(row.unread)++result.unread;
        if(row.done){++result.done;continue;}
        ++result.open;
        if(row.overdue){++result.overdue;continue;}
        if(row.whenUtc.isValid()&&(!nearest.isValid()||row.whenUtc<nearest)){
            nearest=row.whenUtc;result.next=row.deadline;
        }
    }
    return result;
}
} // namespace memo
