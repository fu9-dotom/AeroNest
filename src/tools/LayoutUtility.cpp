#include <QCoreApplication>
#include <QFile>
#include <cstdio>
#include "JointStore.hpp"
#include "DynamicJointStore.hpp"
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);
 try{
  const auto a=app.arguments();
  if(a.size()==3&&a[1]==u"--validate"){
   const auto loaded=native_card_ui::DynamicJointStore::load(a[2]);
   if(!loaded){std::puts("JOINT_LAYOUT=INVALID");return 1;}
   std::puts("JOINT_LAYOUT=VALID");return 0;
  }
  if(a.size()==4&&a[1]==u"--migrate"){
   if(QFile::exists(a[3])){std::puts("DESTINATION_ALREADY_EXISTS");return 1;}
   QFile f(a[2]);if(!f.open(QIODevice::ReadOnly)||f.size()>desktop_position_protocol::MaxBytes)return 1;
   const auto decoded=native_layout::decode(f.readAll());
   if(decoded.status!=native_layout::LoadStatus::Loaded || decoded.workspace.version!=1){std::puts("OLD_LAYOUT=INVALID");return 1;}
   native_card_ui::JointSnapshot joint{decoded.workspace,{}};
   for(const auto& c:joint.layout.cards){const auto index=c.id==u"grid-1"?0:1;for(const auto& id:c.itemIds)joint.membership.rows[index].push_back(id.toUtf8().toStdString());}
   card_membership::Store validate(1,joint.membership,{});
   if(!native_card_ui::JointStore::save(a[3],joint)||!native_card_ui::JointStore::load(a[3]))return 1;
   std::puts("OLD_LAYOUT_PRESERVED=YES\nJOINT_LAYOUT_MIGRATION=PASS");return 0;
  }
  return 2;
 }catch(const std::exception&e){std::printf("LAYOUT_ERROR=%s\n",e.what());return 1;}
}
