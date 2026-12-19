#pragma once
// Pure, single owner-thread candidate. The inventory supplies canonical stable IDs.
// No Windows, Qt, explorer, drag/drop, file I/O, timers or background threads.
#include "DesktopPositionProtocol.h"
#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <utility>
#include <type_traits>

namespace card_membership {
using desktop_position_protocol::Point;
using desktop_position_protocol::Positions;
constexpr auto MaxItems=desktop_position_protocol::MaxItems;
constexpr auto MaxIdBytes=desktop_position_protocol::MaxIdBytes;
constexpr auto Coord=desktop_position_protocol::CoordinateLimit;
enum Card:int {Desk=-1,Grid=0,Files=1};
enum Outcome {Changed,NoChange,Stale,Busy,Invalid,SaveFailed,NeedsReconcile,UnchangedFailure};
struct Snapshot {
 std::array<std::vector<std::string>,2> rows; // [grid-1, files-1] -> itemIds
 Positions positions;                        // verified native view coordinates, not screen pixels or DIP
 std::uint64_t revision=0;                    // candidate-local CAS generation; not native_layout::version
};
inline bool operator==(const Snapshot& a,const Snapshot& b){return a.rows==b.rows&&a.positions==b.positions&&a.revision==b.revision;}
struct Ticket {std::uint64_t session,serial;};
inline bool operator==(Ticket a,Ticket b){return a.session==b.session&&a.serial==b.serial;}
inline bool operator!=(Ticket a,Ticket b){return !(a==b);}
struct Readback {
 enum class Kind {Placed,OriginalStateVerified,Uncertain};
 Kind kind;std::string id;Point nativePoint;Point snapSpacing;
 // For movable manual layout, set snapSpacing to zero; pass nonzero spacing only
 // when snap-to-grid is confirmed on the same native view.
 static Readback placed(std::string id,Point position,Point snapSpacing={0,0}) {
  return {Kind::Placed,std::move(id),position,snapSpacing};
 }
 // Original visibility, ownership and position must already be restored and checked.
 static Readback unchanged(std::string id){return {Kind::OriginalStateVerified,std::move(id),{},{}};}
 static Readback unknown(std::string id){return {Kind::Uncertain,std::move(id),{},{}};}
};
class Store {
 struct Pending {Ticket t;std::string item;Card src;Point desired;};
 std::uint64_t session_,serial_=0;
 Snapshot state_;
 std::set<std::string> live_; // canonical IDs from one validated inventory, not names or shortcut targets
 std::optional<Pending> pending_;
 bool publishing_=false;
 static bool card(Card c){return c==Grid||c==Files;}
 static bool point(Point p){return p.x>=-Coord&&p.x<=Coord&&p.y>=-Coord&&p.y<=Coord;}
 static bool idOk(const std::string& id){
  return ((id.rfind("file:",0)==0&&id.size()>5)||(id.rfind("shell:",0)==0&&id.size()>6))
   &&id.size()<=MaxIdBytes&&id.find('\0')==id.npos;
 }
 static bool valid(const Snapshot& s) {
  std::set<std::string> members;
  for(const auto& row:s.rows)for(const auto& id:row)if(!idOk(id)||!members.insert(id).second||members.size()>MaxItems)return false;
  if(s.positions.size()>MaxItems)return false;
  for(const auto& p:s.positions)if(!idOk(p.first)||!point(p.second))return false;
  return true;
 }
 static void remove(std::vector<std::string>& row,const std::string& id){row.erase(std::find(row.begin(),row.end(),id));}
 static bool agrees(Point want,Point actual,Point grid){
  if(grid.x<0||grid.y<0||grid.x>Coord||grid.y>Coord||(grid.x==0)!=(grid.y==0))return false;
  if(actual==want)return true;
  if(!grid.x||!grid.y)return false;
  auto near=[](int a,int b,int spacing){auto d=static_cast<std::int64_t>(a)-b;return d>=-(spacing/2+1)&&d<=spacing/2+1;};
  return near(want.x,actual.x,grid.x)&&near(want.y,actual.y,grid.y);
 }
 template<class Save> Outcome publish(Snapshot next,Save&& durable){
  if(state_.revision==std::numeric_limits<std::uint64_t>::max()||!valid(next))return Invalid;
  next.revision=state_.revision+1;
  struct Guard {bool& ref;~Guard(){ref=false;}} guard{publishing_};
  publishing_=true;
  try{if(!durable(next))return SaveFailed;}catch(...){return SaveFailed;}
  // Moving an STL snapshot with default allocators is noexcept after durable publish.
  static_assert(std::is_nothrow_move_assignable<Snapshot>::value,"commit must not throw");
  state_=std::move(next);return Changed;
 }
public:
 Store(std::uint64_t session,Snapshot w,std::set<std::string> inventory)
  :session_(session),state_(std::move(w)),live_(std::move(inventory)) {
  if(!session_||!valid(state_)||live_.size()>MaxItems||!std::all_of(live_.begin(),live_.end(),idOk))
   throw std::invalid_argument("invalid inventory, membership, placement or session");
 }
 Store(const Store&)=delete;Store& operator=(const Store&)=delete;
 const Snapshot& state()const{return state_;}
 Card owner(const std::string& id)const{
  for(const auto k:{Grid,Files}){const auto& v=state_.rows[k];if(std::find(v.begin(),v.end(),id)!=v.end())return k;}
  return Desk;
 }
 // Mutations use the layout revision the initiating drag observed. Call acceptIn
 // only AFTER the native adapter verified the expected visibility (not on hover).
 template<class Save> Outcome acceptIn(std::uint64_t expected,const std::string& id,Card from,Card to,Save&& durable){
  if(publishing_||pending_)return Busy;
  if(expected!=state_.revision)return Stale;
  if(!card(to)||!(from==Desk||card(from))||!live_.count(id))return Invalid;
  auto old=owner(id);if(old==to)return NoChange;if(old!=from)return Stale;
  auto next=state_;if(card(old))remove(next.rows[old],id);next.rows[to].push_back(id);
  return publish(std::move(next),durable);
 }
 template<class Save> Outcome reorder(std::uint64_t expected,Card c,const std::string& id,int dest,Save&& durable){
  if(publishing_||pending_)return Busy;
  if(expected!=state_.revision)return Stale;
  if(!card(c)||!live_.count(id)||owner(id)!=c)return Invalid;
  auto next=state_;auto& row=next.rows[c];int ix=std::clamp(dest,0,static_cast<int>(row.size())-1);
  if(row[static_cast<std::size_t>(ix)]==id)return NoChange;
  remove(row,id);row.insert(row.begin()+ix,id);return publish(std::move(next),durable);
 }
 std::optional<Ticket> beginDrop(std::uint64_t expected,const std::string& id,Card from,Point requested,bool& dispatch){
  dispatch=false; // only the first notification may initiate native side effects
  if(publishing_||expected!=state_.revision||state_.revision==std::numeric_limits<std::uint64_t>::max()
     ||!point(requested)||!card(from)||!live_.count(id)||owner(id)!=from)return {};
  if(pending_){
   if(pending_->item==id&&pending_->src==from&&pending_->desired==requested)return pending_->t;
   return {};
  }
  if(serial_==std::numeric_limits<std::uint64_t>::max())return {};
  pending_=Pending{{session_,++serial_},id,from,requested};dispatch=true;return pending_->t;
 }
 // The adapter must supply a readback (not merely a setter success) from the
 // correct native view and a durable writer for the combined logical projection.
 // Candidate-only: the native transaction may explicitly choose a non-occupied
 // visible cell. The coordinator must verify the same-view receipt, original
 // requested point, accepted point, actual point and operation token FIRST.
 bool acceptVerifiedNativePoint(Ticket t,Point accepted){
  if(publishing_||!pending_||t!=pending_->t||!point(accepted))return false;
  pending_->desired=accepted;return true;
 }
 template<class Save> Outcome finish(Ticket t,const Readback& r,Save&& durable){
  if(publishing_)return Busy;
  if(!pending_||t!=pending_->t)return Stale;
  if(r.id!=pending_->item)return Invalid;
  if(r.kind==Readback::Kind::OriginalStateVerified){pending_.reset();return UnchangedFailure;}
  if(r.kind!=Readback::Kind::Placed)return NeedsReconcile;
  if(!point(r.nativePoint))return Invalid;
  if(!agrees(pending_->desired,r.nativePoint,r.snapSpacing))return NeedsReconcile;
  auto next=state_;remove(next.rows[pending_->src],r.id);next.positions[r.id]=r.nativePoint;
  if(publish(std::move(next),durable)!=Changed)return NeedsReconcile;
  pending_.reset();return Changed;
 }
};
}
