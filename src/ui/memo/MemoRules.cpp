#include "MemoRules.hpp"
#include "CardName.h"
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <limits>
namespace memo {
static Outcome invalid(QString s){return failure(ErrorCode::Invalid,std::move(s));}
bool validUtc(const QDateTime&t){return t.isValid()&&t.timeSpec()==Qt::UTC&&t.date().year()>=1&&t.date().year()<=9999;}
static bool identifier(const QString&s,const QString&prefix){if(!s.startsWith(prefix))return false;auto v=s.mid(prefix.size());QUuid u(v);return !u.isNull()&&u.toString(QUuid::WithoutBraces)==v;}
static bool validText(const QString&s,int max,bool note){
 if(!s.isValidUtf16()||s.toUcs4().size()>max)return false;
 for(auto c:s)if(c.isNull()||(c.category()==QChar::Other_Control&&!(note&&(c==u'\n'||c==u'\r'||c==u'\t')))||(!note&&(c.category()==QChar::Separator_Line||c.category()==QChar::Separator_Paragraph)))return false;
 return note||!s.trimmed().isEmpty();
}
std::optional<QDateTime> effectiveAt(const Task&t){switch(t.reminder.kind){
 case ReminderKind::Off:return {};case ReminderKind::AtDeadline:return t.dueAtUtc;
 case ReminderKind::BeforeDeadline:if(t.dueAtUtc)return t.dueAtUtc->addSecs(-qint64(t.reminder.leadMinutes)*60);return {};
 case ReminderKind::Absolute:return t.reminder.atUtc;
 }return {};}
Outcome validate(const Snapshot&s){
 if(s.cards.size()>MaxCards||s.tasks.size()>MaxTasks)return failure(ErrorCode::Limit,QStringLiteral("备忘录数量达到上限。"));
 QSet<Id> cards,tasks;
 for(const auto&c:s.cards){QString name,error;
  if(!identifier(c.id,"memo-")||cards.contains(c.id)||!card_name::normalize(c.name,&name,&error)||name!=c.name)return invalid(QStringLiteral("备忘录卡片名称或标识无效。"));
  const auto&p=c.pose;const auto&v=c.style;
  if(!std::isfinite(p.anchorDip.x())||!std::isfinite(p.anchorDip.y())||std::abs(p.anchorDip.x())>1e6||std::abs(p.anchorDip.y())>1e6||!std::isfinite(p.expandedSizeDip.width())||!std::isfinite(p.expandedSizeDip.height())||p.expandedSizeDip.width()<1||p.expandedSizeDip.height()<1||p.expandedSizeDip.width()>16384||p.expandedSizeDip.height()>16384||p.scroll<0||p.scroll>10000000||p.screenName.size()>256)return invalid(QStringLiteral("备忘录位置或尺寸无效。"));
  if(v.transparency<0||v.transparency>90||v.fontSize<12||v.fontSize>24||!v.color.isValid()||v.color.alpha()!=255||v.color.spec()!=QColor::Rgb)return invalid(QStringLiteral("备忘录外观无效。"));cards.insert(c.id);
 }
 for(const auto&t:s.tasks){const auto&r=t.reminder;
  if(!identifier(t.id,"task-")||tasks.contains(t.id)||!cards.contains(t.cardId)||!validText(t.title,MaxTitle,false)||t.title!=t.title.trimmed()||!validText(t.note,MaxNote,true)||t.zoneId.size()>256||!validUtc(t.createdAtUtc)||!validUtc(t.updatedAtUtc)||t.version==0||r.revision==0||r.submittedRevision>r.revision||(t.dueAtUtc&&!validUtc(*t.dueAtUtc))||(t.completedAtUtc&&!validUtc(*t.completedAtUtc))||t.done!=t.completedAtUtc.has_value())return invalid(QStringLiteral("任务内容、时间或标识无效。"));
  if(r.kind==ReminderKind::BeforeDeadline){if(r.leadMinutes<1||r.leadMinutes>525600||r.atUtc||!t.dueAtUtc)return invalid(QStringLiteral("请先设置截止时间与提前分钟数。"));}
  else if(r.leadMinutes!=0)return invalid(QStringLiteral("提醒分钟数与模式不符。"));
  if(r.kind==ReminderKind::Absolute){if(!r.atUtc||!validUtc(*r.atUtc))return invalid(QStringLiteral("提醒日期时间无效。"));}
  else if(r.atUtc)return invalid(QStringLiteral("提醒时间与模式不符。"));
  if(r.kind!=ReminderKind::Off){auto at=effectiveAt(t);if(!at||!validUtc(*at))return invalid(QStringLiteral("提醒时刻无效。"));}
  if(int(r.kind)<0||int(r.kind)>3||(r.unread&&(r.submittedRevision!=r.revision||t.done||r.kind==ReminderKind::Off)))return invalid(QStringLiteral("提醒状态无效。"));
  tasks.insert(t.id);
 }return {};
}
Outcome admitCard(const Snapshot&s,int native,int pending){if(native<0||pending<0||qint64(s.cards.size())+native+pending>=MaxCards)return failure(ErrorCode::Limit,QStringLiteral("最多同时创建32张卡片，请先删除不需要的卡片。"));return {};}
QVector<Id> orderedTasks(const Snapshot&s,const Id&card,bool done){QVector<const Task*> rows;for(const auto&t:s.tasks)if(t.cardId==card&&t.done==done)rows.push_back(&t);
 std::stable_sort(rows.begin(),rows.end(),[done](auto a,auto b){if(done)return a->completedAtUtc>b->completedAtUtc;if(bool(a->dueAtUtc)!=bool(b->dueAtUtc))return bool(a->dueAtUtc);if(a->dueAtUtc!=b->dueAtUtc)return a->dueAtUtc<b->dueAtUtc;return a->createdAtUtc<b->createdAtUtc;});QVector<Id> ids;for(auto t:rows)ids.push_back(t->id);return ids;}
QVector<Ticket> due(const Snapshot&s,QDateTime now){QVector<const Task*> rows;if(!validUtc(now))return {};for(const auto&t:s.tasks){auto at=effectiveAt(t);if(!t.done&&at&&*at<=now&&t.reminder.submittedRevision<t.reminder.revision)rows.push_back(&t);}
 std::stable_sort(rows.begin(),rows.end(),[](auto a,auto b){if(effectiveAt(*a)!=effectiveAt(*b))return effectiveAt(*a)<effectiveAt(*b);if(a->createdAtUtc!=b->createdAtUtc)return a->createdAtUtc<b->createdAtUtc;return a->id<b->id;});QVector<Ticket> out;for(auto t:rows)out.push_back({t->id,t->reminder.revision});return out;}
Outcome applyTaskEdit(Task&n,const std::optional<Task>&old,QDateTime now,bool confirmed){
 if(!validText(n.title.trimmed(),MaxTitle,false)||!n.title.isValidUtf16()||!validText(n.note,MaxNote,true))return invalid(QStringLiteral("请填写有效标题（最多200字）与备注（最多4000字）。"));
 for(auto c:n.title)if(c.category()==QChar::Other_Control||c.category()==QChar::Separator_Line||c.category()==QChar::Separator_Paragraph)return invalid(QStringLiteral("标题请使用单行文字。"));
 n.title=n.title.trimmed();const auto at=effectiveAt(n);const bool active=n.reminder.kind!=ReminderKind::Off;
 const bool changed=!old||active!=(old->reminder.kind!=ReminderKind::Off)||(active&&at!=effectiveAt(*old));
 if(active&&at&&*at<=now&&changed&&!confirmed)return failure(ErrorCode::NeedsPastConfirmation,QStringLiteral("保存后将补提醒一次。"));
 if(old){if(old->version==std::numeric_limits<quint64>::max()||(changed&&old->reminder.revision==std::numeric_limits<quint64>::max()))return invalid(QStringLiteral("任务版本达到上限。"));n.version=old->version+1;n.createdAtUtc=old->createdAtUtc;n.reminder.revision=old->reminder.revision+(changed?1:0);n.reminder.submittedRevision=changed?0:old->reminder.submittedRevision;n.reminder.unread=changed?false:old->reminder.unread;}
 else{n.version=1;n.reminder.revision=1;n.reminder.submittedRevision=0;n.reminder.unread=false;}
 n.updatedAtUtc=now;return {};
}
LocalTimeResult localToUtc(QDate d,QTime t,const QTimeZone&z,LocalChoice choice){
 if(!d.isValid()||!t.isValid()||!z.isValid())return {invalid(QStringLiteral("日期、时间或时区无效。")),{},false};
 QDateTime a(d,t,z,QDateTime::TransitionResolution::RelativeToBefore),b(d,t,z,QDateTime::TransitionResolution::RelativeToAfter);
 if(!a.isValid()||!b.isValid()||a.date()!=d||a.time()!=t||b.date()!=d||b.time()!=t)return {invalid(QStringLiteral("该本地时刻不存在，请调整日期时间。")),{},false};
 const bool ambiguous=a.toUTC()!=b.toUTC();if(ambiguous&&choice==LocalChoice::Reject)return {invalid(QStringLiteral("该时刻存在两个UTC偏移，请选择较早或较晚的时刻。")),{},true};
 const auto result=(choice==LocalChoice::After?b:a).toUTC();return {validUtc(result)?Outcome{}:invalid(QStringLiteral("日期超出支持范围。")),result,ambiguous};
}
}
