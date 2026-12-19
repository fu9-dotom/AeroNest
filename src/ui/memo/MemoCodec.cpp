#include "MemoCodec.hpp"
#include "MemoRules.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <stdexcept>
namespace memo {namespace {
void need(bool b){if(!b)throw std::runtime_error("memo JSON invalid");}
QString string(QJsonValue v){need(v.isString());return v.toString();}
quint64 number(QJsonValue v){auto s=string(v);bool ok=false;auto n=s.toULongLong(&ok);need(ok&&QString::number(n)==s);return n;}
int integer(QJsonValue v){need(v.isDouble()&&v.toDouble()>=-2147483648.&&v.toDouble()<=2147483647.&&v.toDouble()==v.toInt());return v.toInt();}
bool boolean(QJsonValue v){need(v.isBool());return v.toBool();}
void keys(QJsonObject o,std::initializer_list<const char*> list){QSet<QString> expected,actual;for(auto s:list)expected.insert(QString::fromLatin1(s));for(auto it=o.constBegin();it!=o.constEnd();++it)actual.insert(it.key());need(actual==expected);}
QJsonObject object(QJsonValue v){need(v.isObject());return v.toObject();}
QJsonArray array(QJsonValue v){need(v.isArray());return v.toArray();}
QDateTime datetime(QJsonValue v){auto s=string(v);need(s.endsWith('Z'));auto d=QDateTime::fromString(s,Qt::ISODateWithMs);need(validUtc(d));return d;}
std::optional<QDateTime> optionalDate(QJsonValue v){return v.isNull()?std::optional<QDateTime>{}:datetime(v);}
QJsonValue date(const std::optional<QDateTime>&v){return v?QJsonValue(v->toUTC().toString(Qt::ISODateWithMs)):QJsonValue(QJsonValue::Null);}
bool uniqueKeys(const QByteArray&raw){QVector<QSet<QString>> objects;for(qsizetype i=0;i<raw.size();++i){char c=raw[i];if(c=='{')objects.push_back({});else if(c=='}'){if(objects.isEmpty())return false;objects.pop_back();}else if(c=='"'){auto start=i;for(++i;i<raw.size();++i){if(raw[i]=='\\'){++i;continue;}if(raw[i]=='"')break;}auto after=i+1;while(after<raw.size()&&(raw[after]==' '||raw[after]=='\n'||raw[after]=='\r'||raw[after]=='\t'))++after;if(after<raw.size()&&raw[after]==':'){if(objects.isEmpty())return false;auto key=QJsonDocument::fromJson("["+raw.mid(start,i-start+1)+"]").array().first().toString();if(objects.last().contains(key))return false;objects.last().insert(key);}}}return objects.isEmpty();}
}
QByteArray encode(const Snapshot&s){if(!validate(s).ok())return {};QJsonArray cards,tasks;
 for(auto&c:s.cards){auto&p=c.pose;auto&v=c.style;cards.append(QJsonObject{{"id",c.id},{"name",c.name},{"pinned",c.pinned},{"pose",QJsonObject{{"x",p.anchorDip.x()},{"y",p.anchorDip.y()},{"w",p.expandedSizeDip.width()},{"h",p.expandedSizeDip.height()},{"collapsed",p.collapsed},{"scroll",p.scroll},{"screen",p.screenName}}},{"style",QJsonObject{{"transparency",v.transparency},{"color",v.color.name(QColor::HexRgb)},{"fontSize",v.fontSize}}}});}
 for(auto&t:s.tasks){auto&r=t.reminder;tasks.append(QJsonObject{{"id",t.id},{"cardId",t.cardId},{"title",t.title},{"note",t.note},{"zoneId",t.zoneId},{"dueAtUtc",date(t.dueAtUtc)},{"createdAtUtc",date(t.createdAtUtc)},{"updatedAtUtc",date(t.updatedAtUtc)},{"done",t.done},{"completedAtUtc",date(t.completedAtUtc)},{"version",QString::number(t.version)},{"reminder",QJsonObject{{"kind",int(r.kind)},{"leadMinutes",r.leadMinutes},{"atUtc",date(r.atUtc)},{"revision",QString::number(r.revision)},{"submittedRevision",QString::number(r.submittedRevision)},{"unread",r.unread}}}});}
 return QJsonDocument(QJsonObject{{"application","DesktopCardsMemo"},{"version",2},{"revision",QString::number(s.revision)},{"cards",cards},{"tasks",tasks}}).toJson(QJsonDocument::Indented);
}
DecodeResult decode(QByteArray raw){try{
 need(raw.size()<=MaxBytes);QJsonParseError e;auto doc=QJsonDocument::fromJson(raw,&e);need(e.error==QJsonParseError::NoError&&doc.isObject()&&uniqueKeys(raw));auto root=doc.object();keys(root,{"application","version","revision","cards","tasks"});need(string(root["application"])=="DesktopCardsMemo");const int schema=integer(root["version"]);if(schema!=1&&schema!=2)return {failure(ErrorCode::ReadOnly,QStringLiteral("备忘录文件版本暂不支持，原件已保留。")),{}};
 Snapshot s;s.revision=number(root["revision"]);auto cs=array(root["cards"]),ts=array(root["tasks"]);need(cs.size()<=MaxCards&&ts.size()<=MaxTasks);
 for(auto value:cs){auto o=object(value);if(schema==1)keys(o,{"id","name","pose","style"});else keys(o,{"id","name","pose","style","pinned"});Card c;c.pinned=schema==2?boolean(o["pinned"]):false;c.id=string(o["id"]);c.name=string(o["name"]);auto p=object(o["pose"]);keys(p,{"x","y","w","h","collapsed","scroll","screen"});for(auto k:{"x","y","w","h"})need(p[k].isDouble());c.pose={{p["x"].toDouble(),p["y"].toDouble()},{p["w"].toDouble(),p["h"].toDouble()},boolean(p["collapsed"]),integer(p["scroll"]),string(p["screen"])};auto v=object(o["style"]);keys(v,{"transparency","color","fontSize"});auto color=string(v["color"]);need(color.size()==7&&color.startsWith('#'));c.style={integer(v["transparency"]),QColor(color),integer(v["fontSize"])};s.cards.push_back(c);}
 for(auto value:ts){auto o=object(value);keys(o,{"id","cardId","title","note","zoneId","dueAtUtc","createdAtUtc","updatedAtUtc","done","completedAtUtc","version","reminder"});Task t;t.id=string(o["id"]);t.cardId=string(o["cardId"]);t.title=string(o["title"]);t.note=string(o["note"]);t.zoneId=string(o["zoneId"]);t.dueAtUtc=optionalDate(o["dueAtUtc"]);t.createdAtUtc=datetime(o["createdAtUtc"]);t.updatedAtUtc=datetime(o["updatedAtUtc"]);t.done=boolean(o["done"]);t.completedAtUtc=optionalDate(o["completedAtUtc"]);t.version=number(o["version"]);auto r=object(o["reminder"]);keys(r,{"kind","leadMinutes","atUtc","revision","submittedRevision","unread"});t.reminder={ReminderKind(integer(r["kind"])),integer(r["leadMinutes"]),optionalDate(r["atUtc"]),number(r["revision"]),number(r["submittedRevision"]),boolean(r["unread"])};s.tasks.push_back(t);}
 auto result=validate(s);return {result,result.ok()?std::move(s):Snapshot{}};
 }catch(...){return {failure(ErrorCode::Invalid,QStringLiteral("备忘录文件内容无效，原件已保留。")),{}};}}
}
