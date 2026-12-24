#pragma once
#include "Protocol.h"
#include "DynamicJointStore.hpp"
#include "CardName.h"
#include "TabGroups.h"
#include <optional>
#include <memory>
#include <vector>
namespace v3ui {
namespace cm=card_membership;
namespace dm=card_membership::dynamic;
using card_identity::Id;
using card_identity::Owner;
using Joint=native_card_ui::DynamicJointSnapshot;
struct EditContext { std::uint64_t session,revision,editEpoch; };
inline bool operator==(EditContext a,EditContext b){return a.session==b.session&&a.revision==b.revision&&a.editEpoch==b.editEpoch;}
using Point=desktop_position_protocol::Point;
inline bool newGeneration(const native_v3::Identity& previous,const native_v3::Identity& next){
 return previous.window&&previous.processCreation&&previous.generation&&next.generation&&
        previous.window==next.window&&previous.processCreation==next.processCreation&&
        previous.generation!=next.generation;
}
inline bool identityEqual(const native_v3::Identity&a,const native_v3::Identity&b){return a.window==b.window&&a.processCreation==b.processCreation&&a.generation==b.generation;}
enum class ActionKind {Enter,Leave,Rollback,LocalMove};
struct Action {
 ActionKind kind;std::uint64_t serial=0,token=0;std::string id;Id card;Point native{};
 std::vector<std::string> batch;
};
enum class Completion {Committed,KeptOriginal,NeedRollback,Blocked,Stale};
class Model {
 native_v3::Identity view_;std::unique_ptr<dm::Store> membership_;std::uint64_t session_;native_layout::Workspace geometry_;
 QString file_;Point grid_;std::uint64_t serial_=0;bool blocked_=false,closing_=false;
 struct Pending{Action action;Owner from;std::optional<cm::Ticket> ticket;std::unique_ptr<dm::Store> staged;};
 std::optional<Pending> pending_;
 std::set<std::string> live_;
 std::uint64_t epoch_=0;
 bool dirty_=false;
 static Joint project(native_layout::Workspace layout,const dm::Snapshot& next){
  for(auto& c:layout.cards){c.itemIds.clear();for(const auto& item:next.rows.at(c.id.toStdString()))c.itemIds.push_back(QString::fromStdString(item));}
  const int version=layout.version;
  return {std::move(layout),next,version};
 }
 bool write(native_layout::Workspace layout,const dm::Snapshot& next,QString* error=nullptr){
  layout.version=native_layout::versionForWrite(layout);
  auto projected=project(std::move(layout),next);
  if(!native_card_ui::DynamicJointStore::save(file_,projected,error))return false;
  geometry_.cards.swap(projected.layout.cards);
  geometry_.groups.swap(projected.layout.groups);
  geometry_.version=projected.layout.version;dirty_=false;++epoch_;return true;
 }
 bool save(const dm::Snapshot& next){return write(geometry_,next);}
 bool commitBatchLeave(const Action& a,const native_v3::Reply& r){
  if(r.placements.size()!=a.batch.size())return false;
  auto next=state();
  std::set<std::pair<LONG,LONG>> used;
  const std::set<std::string> chosen(a.batch.begin(),a.batch.end());
  auto& row=next.rows.at(a.card);
  const auto oldSize=row.size();
  row.erase(std::remove_if(row.begin(),row.end(),[&](const auto& k){return chosen.count(k)!=0;}),row.end());
  if(oldSize-row.size()!=a.batch.size())return false;
  for(std::size_t i=0;i<a.batch.size();++i){
   const auto& p=r.placements[i];
   const Point accepted{p.accepted.x,p.accepted.y},actual{p.actual.x,p.actual.y};
   if(!dm::detail::validPoint(accepted)||!dm::detail::validPoint(actual)||
      !dm::detail::agrees(accepted,actual,grid_)||!used.emplace(actual.x,actual.y).second)return false;
   next.positions[a.batch[i]]=actual;
  }
  ++next.revision;
  auto staged=std::make_unique<dm::Store>(session_,std::move(next),live_);
  if(!save(staged->state()))return false;
  membership_.swap(staged);
  return true;
 }
 static bool fail(QString* error,const QString& reason){if(error)*error=reason;return false;}
 bool exact(const native_v3::Reply&r,std::uint64_t seq,const native_v3::Identity&view)const{
  return pending_&&pending_->action.serial==seq&&identityEqual(view_,view)&&r.complete;
 }
public:
 Model(std::uint64_t session,native_v3::Identity view,Joint loaded,std::set<std::string> live,QString path,Point spacing={})
  :view_(view),membership_(std::make_unique<dm::Store>(session,std::move(loaded.membership),live)),session_(session),geometry_(std::move(loaded.layout)),file_(std::move(path)),grid_(spacing),live_(std::move(live)){
  if(!view.window||!view.processCreation||!view.generation)throw std::invalid_argument("invalid native view identity");
 }
 bool renewView(native_v3::Identity previous,native_v3::Identity next){
  if(busy()||blocked_||!identityEqual(view_,previous)||!newGeneration(previous,next))return false;
  view_=next;invalidateEdits();return true;
 }
 bool inventory(std::set<std::string> live){if(busy()||blocked_||closing_)return false;auto next=std::make_unique<dm::Store>(session_+1,membership_->state(),live);membership_.swap(next);live_.swap(live);++session_;return true;}
 bool busy()const{return pending_.has_value();}
 bool blocked()const{return blocked_;}
 bool closing()const{return closing_;}
 void startClosing(){closing_=true;}
 bool canMutate()const{return !busy()&&!blocked_&&!closing_;}
 Owner owner(const std::string&id)const{return membership_->owner(id);}
 const dm::Snapshot& state()const{return membership_->state();}
 Joint projection()const{return project(geometry_,membership_->state());}
 const native_layout::Workspace& layout()const noexcept{return geometry_;}
 EditContext editContext()const{return {session_,state().revision,epoch_};}
 void invalidateEdits(){++epoch_;}
 bool editAllowed(EditContext expected)const{return canMutate()&&expected==editContext();}
 bool geometryDirty()const{return dirty_;}
 void userGeometry(const Id& id,const native_layout::CardState& actual){
  for(auto& c:geometry_.cards)if(c.id.toStdString()==id){
   auto apply=[&](auto& frame){
    if(frame.anchorDip==actual.anchorDip&&frame.expandedSizeDip==actual.expandedSizeDip&&
       frame.collapsed==actual.collapsed&&c.scrollOffset==actual.scrollOffset)return;
    frame.anchorDip=actual.anchorDip;frame.expandedSizeDip=actual.expandedSizeDip;
    frame.collapsed=actual.collapsed;c.scrollOffset=actual.scrollOffset;
    dirty_=true;++epoch_;
   };
   for(auto& g:geometry_.groups)if(g.pages.contains(c.id)){
    if(g.active==c.id)apply(g);
    return; // a stale hidden page can never overwrite the shared frame
   }
   apply(c);return;
  }
 }
 bool persistGeometry(QString* error=nullptr){return !dirty_||(!busy()&&!blocked_&&write(geometry_,state(),error));}
 // Structural tab edits are committed atomically with the existing membership.
 // Switching is coalesced by the normal geometry timer and flushed on exit.
 bool setGroups(const QVector<native_layout::TabGroup>& groups,EditContext expected,QString* error){
  if(!editAllowed(expected))return fail(error,QStringLiteral("卡片状态已改变，请重试。"));
  auto next=geometry_;next.groups=groups;
  return write(std::move(next),state(),error);
 }
 bool selectPage(const QString& current,const QString& page,EditContext expected){
  if(!editAllowed(expected)||!card_tabs::activate(geometry_,current,page))return false;
  dirty_=true;++epoch_;return true;
 }
 bool createCard(native_layout::CardState desired,EditContext expected,QString* error,const QString& tabOf={},
                 card_tabs::Position initialPosition=card_tabs::Position::Top){
  if(!editAllowed(expected))return fail(error,QStringLiteral("卡片状态已改变，请重新打开。"));
  const Id id=desired.id.toStdString();
  if(!card_identity::validNewId(id)||state().rows.count(id)||state().rows.size()>=card_identity::MaxCards||
     (desired.kind!=u"grid"&&desired.kind!=u"files")||!desired.itemIds.isEmpty())return fail(error,QStringLiteral("卡片类型、标识或数量无效。"));
  if(!card_name::normalize(desired.name,&desired.name,error))return false;
  auto next=geometry_;next.cards.push_back(std::move(desired));
  if(!tabOf.isEmpty()){
   const auto created=QString::fromStdString(id);
   if(!card_tabs::join(next,tabOf,created,initialPosition)||!card_tabs::activate(next,tabOf,created))
    return fail(error,QStringLiteral("原标签页已改变，请重新打开。"));
  }
  return membership_->addEmptyCard(expected.revision,id,[&](const auto& rows){return write(std::move(next),rows,error);})==cm::Changed;
 }
 bool removeEmptyCard(const Id& id,EditContext expected,QString* error){
  if(!editAllowed(expected))return fail(error,QStringLiteral("卡片状态已改变，请重试。"));
  auto next=geometry_;
  auto it=std::find_if(next.cards.begin(),next.cards.end(),[&](const auto& c){return c.id.toStdString()==id;});
  if(it==next.cards.end())return fail(error,QStringLiteral("卡片不存在。"));
  card_tabs::detach(next,it->id);
  next.cards.erase(it);
  return membership_->removeEmptyCard(expected.revision,id,[&](const auto& rows){return write(std::move(next),rows,error);})==cm::Changed;
 }
 bool renameCard(const Id& id,QString rawName,EditContext expected,QString* error){
  if(!editAllowed(expected))return fail(error,QStringLiteral("卡片状态已改变，请重新打开。"));
  QString normalized;if(!card_name::normalize(rawName,&normalized,error))return false;
  auto next=geometry_;
  for(auto& c:next.cards)if(c.id.toStdString()==id){
   if(c.name==normalized)return true;
   if(state().revision==std::numeric_limits<std::uint64_t>::max())return fail(error,QStringLiteral("版本号已达上限。"));
   c.name=normalized;
   auto rows=state();++rows.revision;
   auto staged=std::make_unique<dm::Store>(session_,std::move(rows),live_);
   if(!write(std::move(next),staged->state(),error))return false;
   membership_.swap(staged);return true;
  }
  return fail(error,QStringLiteral("卡片不存在。"));
 }
 bool setPinned(const Id& id,bool value,EditContext expected,QString* error){
  if(!editAllowed(expected))return fail(error,QStringLiteral("卡片状态已改变，请重试。"));
  auto next=geometry_;
  for(auto& g:next.groups)if(g.active.toStdString()==id){
   if(g.pinned==value)return true;
   g.pinned=value;
   return write(std::move(next),state(),error);
  }
  for(auto& c:next.cards)if(c.id.toStdString()==id){
   if(groupFor(next,c.id))return false;
   if(c.pinned==value)return true;
   if(state().revision==std::numeric_limits<std::uint64_t>::max())return fail(error,QStringLiteral("版本号已达上限。"));
   c.pinned=value;
   auto rows=state();++rows.revision;
   auto staged=std::make_unique<dm::Store>(session_,std::move(rows),live_);
   if(!write(std::move(next),staged->state(),error))return false;
   membership_.swap(staged);return true;
  }
  return fail(error,QStringLiteral("卡片不存在。"));
 }
 std::optional<Action> beginEnter(const std::string&id,const Id& card,QString* error=nullptr){
  if(!canMutate()||!state().rows.count(card)||owner(id)==card)return {};
  const auto from=owner(id);
  if(error)error->clear();
  Action a{!from?ActionKind::Enter:ActionKind::LocalMove,++serial_,0,id,card,{}};
  ++epoch_;pending_=Pending{a,from,{}};return a;
 }
 // A card-to-card drop changes ownership only. Keep native visibility and
 // saved positions intact. Never route this through a reveal + another hide.
 bool transferSelection(const Id& source,const Id& dest,const std::vector<std::string>& keys,
                        EditContext expected,QString* error=nullptr){
  if(!editAllowed(expected)||source==dest||keys.size()<2||
     !state().rows.count(source)||!state().rows.count(dest)||
     state().revision==std::numeric_limits<std::uint64_t>::max())return false;
  std::set<std::string> chosen;
  for(const auto& key:keys)
   if(!live_.count(key)||owner(key)!=source||!chosen.insert(key).second)return false;
  auto next=state();
  auto& from=next.rows.at(source);auto& to=next.rows.at(dest);
  // The cursor item is first in the drag payload, not necessarily in the list.
  // Append in source order regardless of which selected item started the drag.
  for(const auto& key:from)if(chosen.count(key))to.push_back(key);
  from.erase(std::remove_if(from.begin(),from.end(),[&](const auto& key){return chosen.count(key)!=0;}),from.end());
  ++next.revision;
  if(!dm::validSnapshot(next))return false;
  auto staged=std::make_unique<dm::Store>(session_,std::move(next),live_);
  if(!write(geometry_,staged->state(),error))return false;
  membership_.swap(staged);return true;
 }
 // A selection is a single transaction. Stage the final row order before
 // touching Explorer; publish it only after a verified ACK and one atomic save.
 std::optional<Action> beginBatchEnter(std::vector<std::string> keys,const Id& card,QString* error=nullptr){
  if(!canMutate()||keys.empty()||!state().rows.count(card))return {};
  if(state().revision==std::numeric_limits<std::uint64_t>::max())return {};
  if(error)error->clear();
  for(const auto& key:keys)if(!live_.count(key))return {};
  auto next=state();
  auto& row=next.rows.at(card);row.insert(row.end(),keys.begin(),keys.end());
  ++next.revision;
  // This also rejects repeated or already-owned keys across all cards.
  if(!dm::validSnapshot(next))return {};
  auto staged=std::make_unique<dm::Store>(session_,std::move(next),live_);
  Action a{ActionKind::Enter,++serial_,0,{},card,{},std::move(keys)};
  ++epoch_;pending_=Pending{a,{},{},std::move(staged)};return a;
 }
 // Reserve the whole selection, or none. The persisted membership and
 // original positions remain authoritative until all native points read back.
 std::optional<Action> beginBatchLeave(std::vector<std::string> keys,const Id& card,Point desired){
  if(!canMutate()||keys.size()<2||!state().rows.count(card)||
     state().revision==std::numeric_limits<std::uint64_t>::max()||!dm::detail::validPoint(desired))return {};
  std::set<std::string> seen;
  for(const auto& key:keys){
   if(!seen.insert(key).second||!live_.count(key)||owner(key)!=card)return {};
  }
  Action a{ActionKind::Leave,++serial_,0,{},card,desired,std::move(keys)};
  ++epoch_;pending_=Pending{a,card,{}};return a;
 }
 std::optional<Action> beginLeave(const std::string&id,const Id& card,Point desired){
  if(!canMutate()||!state().rows.count(card)||owner(id)!=card)return {};
  bool dispatch=false;auto t=membership_->beginDrop(membership_->state().revision,id,card,desired,dispatch);
  if(!t||!dispatch)return {};
  Action a{ActionKind::Leave,++serial_,0,id,card,desired};++epoch_;pending_=Pending{a,card,t};return a;
 }
 Completion local(std::uint64_t serial){
  if(!pending_||pending_->action.serial!=serial||pending_->action.kind!=ActionKind::LocalMove)return Completion::Stale;
  const auto& p=*pending_;auto done=membership_->acceptIn(membership_->state().revision,p.action.id,p.from,p.action.card,[this](const auto&s){return save(s);});
  pending_.reset();return done==cm::Changed?Completion::Committed:Completion::KeptOriginal;
 }
 Completion finish(const native_v3::Identity&view,std::uint64_t serial,const native_v3::Reply&r){
  if(!pending_||pending_->action.serial!=serial)return Completion::Stale;
  if(!exact(r,serial,view)){blocked_=true;pending_.reset();return Completion::Blocked;}
  const auto& p=*pending_;
  if(p.action.kind==ActionKind::Rollback){
   if(r.success&&r.othersUnchanged&&(r.rolledBack||r.originalStateVerified)){
    if(p.ticket)membership_->finish(*p.ticket,cm::Readback::unchanged(p.action.id),[](const auto&){return false;});
    pending_.reset();return Completion::KeptOriginal;
   }
   blocked_=true;pending_.reset();return Completion::Blocked;
  }
  if(!r.success){
   if(r.othersUnchanged&&(r.rolledBack||r.originalStateVerified)){
    if(p.ticket)membership_->finish(*p.ticket,cm::Readback::unchanged(p.action.id),[](const auto&){return false;});
    pending_.reset();return Completion::KeptOriginal;
   }
   blocked_=true;pending_.reset();return Completion::Blocked;
  }
  if(!r.token||!r.othersUnchanged||(p.action.kind==ActionKind::Enter&&!r.targetHidden)||
     (p.action.kind==ActionKind::Leave&&(r.targetHidden||r.nativeRequested.x!=p.action.native.x||r.nativeRequested.y!=p.action.native.y))){
   blocked_=true;pending_.reset();return Completion::Blocked;
  }
  bool committed=false;
  if(p.action.kind==ActionKind::Leave&&!p.action.batch.empty()){
   try{committed=commitBatchLeave(p.action,r);}catch(...){committed=false;}
  }else if(p.action.kind==ActionKind::Enter&&p.staged){
   try{
    if(save(p.staged->state())){membership_.swap(pending_->staged);committed=true;}
   }catch(...){committed=false;}
  }else if(p.action.kind==ActionKind::Enter)
   committed=membership_->acceptIn(membership_->state().revision,p.action.id,p.from,p.action.card,[this](const auto&s){return save(s);})==cm::Changed;
  else if(p.ticket){
   const Point accepted{r.nativeAccepted.x,r.nativeAccepted.y};
   // nativeRequested still has to match the original pointer conversion above.
   // Rebase only this matching pending ticket to the engine's explicit accepted
   // visible/free point; finish still checks actual against that point and grid.
   if(membership_->acceptVerifiedNativePoint(*p.ticket,accepted))
    committed=membership_->finish(*p.ticket,cm::Readback::placed(p.action.id,{r.actual.x,r.actual.y},grid_),[this](const auto&s){return save(s);})==cm::Changed;
  }
  if(committed){pending_.reset();return Completion::Committed;}
  pending_->action.kind=ActionKind::Rollback;pending_->action.token=r.token;return Completion::NeedRollback;
 }
 std::optional<Action> rollbackAction()const{return pending_&&pending_->action.kind==ActionKind::Rollback?std::optional<Action>(pending_->action):std::nullopt;}
 cm::Outcome orderOnce(const Id& card,const std::vector<std::string>& ids,EditContext expected){
  if(!canMutate())return cm::Busy;
  if(!(expected==editContext()))return cm::Stale;
  return membership_->orderOnce(expected.revision,card,ids,[this](const auto&s){return save(s);});
 }
 bool reorder(const Id& card,const std::string&id,int destination){
  if(!canMutate())return false;
  return membership_->reorder(membership_->state().revision,card,id,destination,[this](const auto&s){return save(s);})==cm::Changed;
 }
};
}


