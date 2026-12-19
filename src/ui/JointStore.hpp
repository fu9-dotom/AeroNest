#pragma once

#include "NativeLayoutStore.h"
#include "DesktopItemPolicy.h"

#ifdef near
#undef near
#endif
#include "Membership.hpp"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QFile>
#include <optional>
#include <set>
namespace native_card_ui {
namespace cm=card_membership;
struct JointSnapshot {native_layout::Workspace layout;cm::Snapshot membership;};
class JointStore {
public:
 static QByteArray encode(const JointSnapshot& value){
  if(value.layout.version!=1)return {}; // never serialize dynamic rows through legacy indices
  auto layout=native_layout::encode(value.layout);if(layout.isEmpty())return {};
  QJsonObject points;for(const auto& v:value.membership.positions)points[QString::fromStdString(v.first)]=QJsonArray{v.second.x,v.second.y};
  return QJsonDocument(QJsonObject{{"version",1},{"revision",QString::number(value.membership.revision)},
   {"workspace",QJsonDocument::fromJson(layout).object()},{"positions",points}}).toJson(QJsonDocument::Compact);
 }
 static bool save(const QString& path,const JointSnapshot& value){
  const auto bytes=encode(value);QString absolute,error;if(bytes.isEmpty()||bytes.size()>desktop_position_protocol::MaxBytes||!native_layout::detail::checkedPath(path,&absolute,&error))return false;
  QSaveFile f(absolute);f.setDirectWriteFallback(false);return f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size()&&f.commit();
 }
 static std::optional<JointSnapshot> load(const QString& path){
  try{QString absolute,error;if(!native_layout::detail::checkedPath(path,&absolute,&error))return {};
   QFile f(absolute);if(!f.open(QIODevice::ReadOnly)||f.size()>desktop_position_protocol::MaxBytes)return {};
   auto bytes=f.readAll();std::string raw=bytes.toStdString();desktop_position_protocol::Parser(raw).validate();
   const auto doc=QJsonDocument::fromJson(bytes);if(!doc.isObject())return {};auto o=doc.object();
   if(o.size()!=4||o["version"]!=1||!o["revision"].isString()||!o["workspace"].isObject()||!o["positions"].isObject())return {};
   bool ok=false;auto text=o["revision"].toString();auto rev=text.toULongLong(&ok);if(!ok||QString::number(rev)!=text)return {};
   auto result=native_layout::decode(QJsonDocument(o["workspace"].toObject()).toJson(QJsonDocument::Compact));if(result.status!=native_layout::LoadStatus::Loaded||result.workspace.version!=1)return {};
   const auto journal=QJsonDocument(QJsonObject{{"version",1},{"positions",o["positions"]}}).toJson(QJsonDocument::Compact).toStdString();
   desktop_position_protocol::Parser parser(journal);parser.expect('{');std::set<std::string> keys;std::optional<desktop_position_protocol::Positions> positions;
   for(;;){auto key=parser.string();if(!keys.insert(key).second)return {};parser.expect(':');if(key=="version"){if(parser.integer()!=1)return {};}else if(key=="positions")positions=parser.positions();else return {};if(parser.take('}'))break;parser.expect(',');}
   parser.ws();if(!positions||keys.size()!=2)return {};
   JointSnapshot out{result.workspace,{}};out.membership.revision=rev;out.membership.positions=*positions;
   for(const auto& c:out.layout.cards){auto ix=c.id==u"grid-1"?0:1;for(const auto& id:c.itemIds)out.membership.rows[ix].push_back(id.toUtf8().toStdString());}
   cm::Store validation(1,out.membership,{});return out;
  }catch(...){return {};}
 }
};
}

