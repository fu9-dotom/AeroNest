#pragma once
// All methods are owner-STA only. Files are opened for identity reads, never
// moved/modified. A successful result is native-model/layout readback.
#include "Protocol.h"
#include "GroupPlacement.hpp"
#include "Selection.hpp"
#include <atlbase.h>
#include <commctrl.h>
#include <map>
#include <set>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <limits>
#include <cmath>
#include <functional>
namespace native_v3 {
struct FreeCo {void operator()(void*p)const{CoTaskMemFree(p);}};
using Pidl=std::unique_ptr<ITEMIDLIST,FreeCo>;
inline void check(bool value,const char*what){if(!value)throw std::runtime_error(what);}
inline std::vector<BYTE> childCopy(PCUITEMID_CHILD child){auto n=ILGetSize(child);check(n>=4&&n<=PidlMax,"CHILD_LIMIT");return {reinterpret_cast<const BYTE*>(child),reinterpret_cast<const BYTE*>(child)+n};}
inline bool canonical(IShellFolder*f,PCUIDLIST_RELATIVE a,PCUIDLIST_RELATIVE b){auto hr=f->CompareIDs(SHCIDS_CANONICALONLY,a,b);return SUCCEEDED(hr)&&short(HRESULT_CODE(hr))==0;}
struct OrdinalLess{bool operator()(const std::wstring&a,const std::wstring&b)const{return CompareStringOrdinal(a.c_str(),int(a.size()),b.c_str(),int(b.size()),TRUE)==CSTR_LESS_THAN;}};
struct NativeRow{std::wstring key,path;std::vector<BYTE> child;POINT point{};};
using NativeRows=std::map<std::wstring,NativeRow,OrdinalLess>;
struct NativeSnapshot{NativeRows rows;Selection selection;DWORD flags=0;FOLDERVIEWMODE mode=FVM_AUTO;int icon=0;POINT spacing{};};
struct Managed {
 Item item;
 NativeRow original;
 // A zero stamp leaves us on the full-refresh path. Never persist the stamp.
 LONGLONG changeAtHide=0;
};
using ManagedSet=std::map<std::wstring,Managed,OrdinalLess>;
class Engine;
class Filter final:public IShellFolderViewCB,public IFolderFilter {
 LONG refs_=1;Engine*engine_;const DWORD ownerTid_=GetCurrentThreadId();volatile LONG offOwner_=0;
 bool ownerCallback()noexcept{if(GetCurrentThreadId()==ownerTid_)return true;InterlockedIncrement(&offOwner_);return false;}
public:CComPtr<IShellFolderViewCB> previous;CComPtr<IFolderFilter> priorFilter;
 explicit Filter(Engine*e):engine_(e){}
 void disarm()noexcept{engine_=nullptr;}
 LONG offOwnerCallbacks()noexcept{return InterlockedCompareExchange(&offOwner_,0,0);}
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void**out)override{if(!out)return E_POINTER;*out=nullptr;if(iid==IID_IUnknown||iid==__uuidof(IShellFolderViewCB))*out=static_cast<IShellFolderViewCB*>(this);else if(iid==IID_IFolderFilter)*out=static_cast<IFolderFilter*>(this);else return E_NOINTERFACE;AddRef();return S_OK;}
 ULONG STDMETHODCALLTYPE AddRef()override{return ULONG(InterlockedIncrement(&refs_));}
 ULONG STDMETHODCALLTYPE Release()override{auto n=InterlockedDecrement(&refs_);if(!n)delete this;return ULONG(n);}
 HRESULT STDMETHODCALLTYPE MessageSFVCB(UINT,WPARAM,LPARAM)override;
 HRESULT STDMETHODCALLTYPE ShouldShow(IShellFolder*,PCIDLIST_ABSOLUTE,PCUITEMID_CHILD)override;
 HRESULT STDMETHODCALLTYPE GetEnumFlags(IShellFolder*f,PCIDLIST_ABSOLUTE p,HWND*w,DWORD*x)override{if(!ownerCallback())return E_NOTIMPL;return priorFilter?priorFilter->GetEnumFlags(f,p,w,x):(x?S_OK:E_POINTER);}
};
class Engine {
 CComPtr<IShellView> view_;CComPtr<IFolderView2> fv_;CComPtr<IShellFolder> folder_;CComPtr<IShellFolderView> old_;
 Pidl root_;HWND def_=nullptr,list_=nullptr;DWORD pid_=0,tid_=0;Filter*filter_=nullptr;bool attached_=false,active_=true,busy_=false,redraw_=true,compromised_=false;
 // This cache only stores owned keys. A stale key cannot authorize a
 // different row: every hit still resolves against the current managed set.
 std::unique_ptr<CanonicalLookup<std::wstring>> lookup_;
 ManagedSet managed_;NativeSnapshot lastStable_,recoveryFull_;ULONGLONG generation_=1;bool notificationPending_=false;std::function<void()> scheduleNotification_;
 struct SelectionRetention {bool valid=false;Selection full,projected;};SelectionRetention selectionRetention_;
 struct Undo {ULONGLONG token=0;DWORD input=0;NativeSnapshot before;ManagedSet managed;SelectionRetention retention;};Undo undo_;
 public:LONG commands=0,refreshes=0,externalRefreshes=0,positionBatches=0,redrawOff=0,redrawOn=0,badPaints=0,filterCalls=0,filterExcludes=0;bool stopped=false;std::string lastError;NativeSnapshot notificationBefore;int notifications=0;
 Engine(IShellView*view,HWND def,HWND list):view_(view),def_(def),list_(list){
  tid_=GetWindowThreadProcessId(def,&pid_);check(tid_==GetCurrentThreadId()&&pid_==GetCurrentProcessId(),"ENGINE_OWNER");
  check(view&&view->QueryInterface(IID_PPV_ARGS(&fv_))==S_OK&&fv_->GetFolder(IID_PPV_ARGS(&folder_))==S_OK&&view->QueryInterface(IID_PPV_ARGS(&old_))==S_OK,"ENGINE_INTERFACES");
  CComQIPtr<IPersistFolder2> persist(folder_);PIDLIST_ABSOLUTE raw=nullptr;check(persist&&persist->GetCurFolder(&raw)==S_OK&&raw,"ENGINE_ROOT");root_.reset(raw);filter_=new Filter(this);lastStable_=captureStable();
 }
 ~Engine(){if(filter_)filter_->disarm();/* A tiny fail-open callback stub remains resident for native cached references. */}
 bool owner()const{DWORD p=0;HWND actual=nullptr;return GetCurrentThreadId()==tid_&&GetCurrentProcessId()==pid_&&GetWindowThreadProcessId(def_,&p)==tid_&&p==pid_&&IsChild(def_,list_)&&view_->GetWindow(&actual)==S_OK&&actual==def_;}
 static DWORD inputStamp(){LASTINPUTINFO i{sizeof(i),0};check(GetLastInputInfo(&i)!=FALSE,"INPUT");return i.dwTime;}
 NativeSnapshot capture(bool closing=false){
  check(owner(),"VIEW_OWNER_CHANGED");NativeSnapshot out;check(fv_->GetCurrentFolderFlags(&out.flags)==S_OK&&fv_->GetViewModeAndIconSize(&out.mode,&out.icon)==S_OK&&fv_->GetSpacing(&out.spacing)==S_OK,"VIEW_SETTINGS");
  int n=0;check(fv_->ItemCount(SVGIO_ALLVIEW,&n)==S_OK&&n>=0,"ITEM_COUNT");
  // During terminal restore Item(i) already returns the very PIDL needed
  // for selection. Avoid a second enumeration, preserving focus and mark.
  int focus=-1,mark=-1;
  const auto selectionIndices=[&](int& f,int& m){
   check(SUCCEEDED(selection_detail::readIndex(fv_->GetFocusedItem(&f),f,n))&&
         SUCCEEDED(selection_detail::readIndex(fv_->GetSelectionMarkedItem(&m),m,n)),"SELECTION_INDICES");
  };
  if(closing)selectionIndices(focus,mark);
  for(int i=0;i<n;i++){PITEMID_CHILD raw=nullptr;check(fv_->Item(i,&raw)==S_OK&&raw,"ITEM");Pidl child(raw),full(ILCombine(root_.get(),raw));check(bool(full),"FULL_ITEM");
   PWSTR name=nullptr,path=nullptr;check(SHGetNameFromIDList(full.get(),SIGDN_DESKTOPABSOLUTEPARSING,&name)==S_OK&&name,"ITEM_NAME");
   NativeRow r;r.key=name;CoTaskMemFree(name);if(SUCCEEDED(SHGetNameFromIDList(full.get(),SIGDN_FILESYSPATH,&path))&&path)r.path=path;CoTaskMemFree(path);
   r.child=childCopy(raw);
   if(closing){
    DWORD bits=0;
    check(selection_detail::valid(r.child)&&SUCCEEDED(fv_->GetSelectionState(raw,&bits)),"SELECTION_CAPTURE");
    if(bits&SVSI_SELECT)out.selection.selected.push_back(r.child);
    if(i==focus)out.selection.focused=r.child;
    if(i==mark)out.selection.marked=r.child;
   }
   check(fv_->GetItemPosition(raw,&r.point)==S_OK,"ITEM_POINT");check(out.rows.emplace(r.key,std::move(r)).second,"DUPLICATE_ITEM");}
  if(closing){
   int f=-1,m=-1;selectionIndices(f,m);
   check(f==focus&&m==mark,"SELECTION_RACE");
  }else check(SUCCEEDED(Capture(fv_,out.selection)),"SELECTION_CAPTURE");
  int after=-1;check(fv_->ItemCount(SVGIO_ALLVIEW,&after)==S_OK&&after==n,"ENUM_RACE");return out;
 }
 static bool sameConfig(const NativeSnapshot&a,const NativeSnapshot&b){return a.flags==b.flags&&a.mode==b.mode&&a.icon==b.icon&&a.spacing.x==b.spacing.x&&a.spacing.y==b.spacing.y;}
 bool sameLayout(const NativeSnapshot&a,const NativeSnapshot&b,bool selection=true){if(!sameConfig(a,b)||a.rows.size()!=b.rows.size())return false;for(auto&x:a.rows){auto y=b.rows.find(x.first);if(y==b.rows.end()||x.second.point.x!=y->second.point.x||x.second.point.y!=y->second.point.y)return false;}return !selection||SelectionEqual(folder_,a.selection,b.selection);}
 // Pump only posted, non-input messages. Real input remains queued until the
 // native layout is once again internally consistent and drawing is enabled.
 void pump(){MSG m{};const UINT ranges[][2]={{0,WM_CLOSE-1},{WM_CLOSE+1,WM_QUIT-1},{WM_QUIT+1,WM_KEYFIRST-1},{WM_KEYLAST+1,WM_COMMAND-1},{WM_TIMER,WM_TIMER},{WM_HSCROLL,WM_MOUSEFIRST-1},{WM_MOUSELAST+1,0xFFFF}};
  for(auto&range:ranges){int limit=0;while(limit++<80&&PeekMessageW(&m,nullptr,range[0],range[1],PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}}
 NativeSnapshot captureStable(ULONGLONG deadline=0,bool closing=false){if(!deadline)deadline=GetTickCount64()+1200;NativeSnapshot previous;bool have=false;
  for(;;){try{auto now=capture(closing);if(have&&sameLayout(previous,now))return now;previous=std::move(now);have=true;}catch(...){have=false;}
   check(GetTickCount64()<deadline,"MODEL_STABILITY_TIMEOUT");pump();Sleep(12);}
 }
 NativeSnapshot waitModel(const NativeSnapshot&goal,LONG evaluationBefore=-1,bool closing=false){
  // On exit Explorer can spend more than 1.5 s re-enumerating the public
  // and personal desktop. Do not roll back just as its first full snapshot
  // appears. The grace period is a limit, not a delay on the normal path.
  const auto deadline=GetTickCount64()+(closing?4200:1500);
  NativeSnapshot previous;bool have=false;
  for(;;){
   pump();
   try{
    int count=-1;
    // During a refresh the view may be temporarily empty or half populated.
    // Skip expensive name/position reads until a complete view is possible.
    // The two snapshots below still validate the entire identity set.
    if(closing&&(fv_->ItemCount(SVGIO_ALLVIEW,&count)!=S_OK||count<0||
                 static_cast<size_t>(count)!=goal.rows.size())){
     have=false;
    }else{
     auto now=capture(closing);
     bool keys=sameConfig(goal,now)&&goal.rows.size()==now.rows.size();
     for(const auto& x:goal.rows)if(!keys||!now.rows.count(x.first)){keys=false;break;}
     if(evaluationBefore>=0)keys=keys&&filterCalls>evaluationBefore;
     if(keys&&have&&sameLayout(previous,now))return now;
     previous=std::move(now);have=keys;
    }
   }catch(...){have=false;}
   check(GetTickCount64()<deadline,"EXPECTED_MODEL_TIMEOUT");Sleep(12);
  }
 }
 bool matches(PCUITEMID_CHILD a,const Managed&m){return canonical(folder_,a,reinterpret_cast<PCUIDLIST_RELATIVE>(m.item.child.data()));}
 static bool fileIdentity(const Item&i,LONGLONG* change=nullptr){
  if(change)*change=0;
  if(!i.hasFileId)return true;if(i.path.empty())return false;Handle f(CreateFileW(i.path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr));
  FILE_ID_INFO id{};FILE_ATTRIBUTE_TAG_INFO tag{};
  if(f.h==INVALID_HANDLE_VALUE||!GetFileInformationByHandleEx(f.h,FileIdInfo,&id,sizeof(id))||
     id.VolumeSerialNumber!=i.volume||memcmp(id.FileId.Identifier,i.fileId.data(),16)||
     !GetFileInformationByHandleEx(f.h,FileAttributeTagInfo,&tag,sizeof(tag))||
     (tag.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
  if(change&&!(tag.FileAttributes&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_OFFLINE))){
   FILE_BASIC_INFO info{};
   if(GetFileInformationByHandleEx(f.h,FileBasicInfo,&info,sizeof info))*change=info.ChangeTime.QuadPart;
  }
  return true;
 }
 const Managed* indexedMember(PCUITEMID_CHILD p){
  if(lookup_)if(auto key=lookup_->hint(p)){
   const auto found=managed_.find(*key);
   if(found!=managed_.end()&&matches(p,found->second))return &found->second;
  }
  return nullptr;
 }
 bool allow(IShellFolder*f,PCUITEMID_CHILD p){++filterCalls;if(!active_||!f||!p)return true;CComPtr<IUnknown>a,b;if(FAILED(f->QueryInterface(IID_PPV_ARGS(&a)))||FAILED(folder_->QueryInterface(IID_PPV_ARGS(&b)))||a!=b)return true;
  if(const auto* hit=indexedMember(p);hit&&fileIdentity(hit->item)){++filterExcludes;return false;}
  for(auto&x:managed_)if(matches(p,x.second)&&fileIdentity(x.second.item)){++filterExcludes;return false;}return true;
 }
 void attach(){if(attached_)return;CComPtr<IShellFolderViewCB> prior;check(old_->SetCallback(filter_,&prior)==S_OK,"ATTACH_CALLBACK");filter_->previous=prior;filter_->priorFilter.Release();if(prior)prior->QueryInterface(IID_PPV_ARGS(&filter_->priorFilter));attached_=true;}
 void detach(){if(!attached_)return;CComPtr<IShellFolderViewCB> replaced;check(old_->SetCallback(filter_->previous,&replaced)==S_OK,"DETACH_CALLBACK");
  CComPtr<IUnknown>a,b;if(replaced)replaced->QueryInterface(IID_PPV_ARGS(&a));filter_->QueryInterface(IID_PPV_ARGS(&b));
  if(a!=b){CComPtr<IShellFolderViewCB> ignored;old_->SetCallback(replaced,&ignored);attached_=false;throw std::runtime_error("CALLBACK_CONFLICT");}attached_=false;}
 NativeSnapshot project(NativeSnapshot full){
  auto remove=[&](const std::vector<BYTE>&p){
   if(p.empty())return false;
   const auto child=reinterpret_cast<PCUITEMID_CHILD>(p.data());
   if(indexedMember(child))return true;
   for(auto&x:managed_)if(matches(child,x.second))return true;
   return false;
  };
  for(auto it=full.rows.begin();it!=full.rows.end();){
   if(remove(it->second.child))it=full.rows.erase(it);else ++it;
  }
  full.selection.selected.erase(std::remove_if(full.selection.selected.begin(),full.selection.selected.end(),remove),full.selection.selected.end());if(remove(full.selection.focused))full.selection.focused.clear();if(remove(full.selection.marked))full.selection.marked.clear();return full;}
 NativeSnapshot rebuildGoal(const NativeSnapshot&before){auto goal=before;for(auto&x:managed_)goal.rows.erase(x.second.original.key);return project(std::move(goal));}
 RECT visibleArea(POINT requested)const{
  RECT client{};check(GetClientRect(list_,&client)&&client.right>client.left&&client.bottom>client.top,"DROP_VIEW_BOUNDS");POINT screen=requested;check(ClientToScreen(list_,&screen),"DROP_SCREEN");MONITORINFO monitor{sizeof(monitor)};
  auto mon=MonitorFromPoint(screen,MONITOR_DEFAULTTONEAREST);check(mon&&GetMonitorInfoW(mon,&monitor),"DROP_MONITOR");POINT corners[2]={{monitor.rcWork.left,monitor.rcWork.top},{monitor.rcWork.right,monitor.rcWork.bottom}};MapWindowPoints(nullptr,list_,corners,2);RECT work{corners[0].x,corners[0].y,corners[1].x,corners[1].y},area{};check(IntersectRect(&area,&client,&work),"DROP_VISIBLE_WORKAREA");
  return area;
 }
 POINT freePoint(const NativeSnapshot&goal,const std::wstring&target,POINT requested){
  RECT area=visibleArea(requested);
  const int sx=std::max(int(goal.spacing.x),goal.icon),sy=std::max(int(goal.spacing.y),goal.icon);check(sx>0&&sy>0,"DROP_SPACING");area.right-=sx;area.bottom-=sy;check(area.right>=area.left&&area.bottom>=area.top,"DROP_WORKAREA_SMALL");
  POINT preferred{std::clamp(requested.x,area.left,area.right),std::clamp(requested.y,area.top,area.bottom)};
  auto free=[&](POINT p){for(auto&r:goal.rows)if(r.first!=target&&std::abs(std::int64_t(r.second.point.x)-p.x)<sx&&std::abs(std::int64_t(r.second.point.y)-p.y)<sy)return false;return true;};
  const bool grid=(goal.flags&FWF_SNAPTOGRID)!=0;check(!(goal.flags&FWF_AUTOARRANGE),"DROP_AUTOARRANGE_ENABLED");if(!grid&&free(preferred))return preferred;
  auto original=goal.rows.find(target);check(original!=goal.rows.end(),"DROP_TARGET_MISSING");const POINT anchor=original->second.point;
  auto first=[](LONG edge,LONG origin,int step){const auto n=std::ceil((double(edge)-origin)/step);return LONG(origin+n*step);};
  POINT best{};bool found=false;std::int64_t distance=std::numeric_limits<std::int64_t>::max();
  for(LONG y=first(area.top,anchor.y,sy);y<=area.bottom;y+=sy)for(LONG x=first(area.left,anchor.x,sx);x<=area.right;x+=sx){POINT p{x,y};if(!free(p))continue;const auto dx=std::int64_t(x)-requested.x,dy=std::int64_t(y)-requested.y,d=dx*dx+dy*dy;if(d<distance){distance=d;best=p;found=true;}}
  check(found,"DROP_NO_FREE_VISIBLE_CELL");return best;
 }
 Selection retainedSelection(const Selection&saved,const NativeSnapshot&goal,const ManagedSet&managed){
  Selection result=saved;
  auto missing=[&](const std::vector<BYTE>&id){if(id.empty())return false;
   for(const auto&m:managed)if(canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(id.data()),reinterpret_cast<PCUIDLIST_RELATIVE>(m.second.item.child.data()))&&!fileIdentity(m.second.item))return true;
   for(const auto&r:goal.rows)if(canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(id.data()),reinterpret_cast<PCUIDLIST_RELATIVE>(r.second.child.data())))return false;
   return true;};
  result.selected.erase(std::remove_if(result.selected.begin(),result.selected.end(),missing),result.selected.end());if(missing(result.focused))result.focused.clear();if(missing(result.marked))result.marked.clear();return result;
 }
 static std::vector<std::wstring> planReveal(NativeSnapshot& goal,const ManagedSet& managed,
        const std::vector<Item>& items,RECT work,POINT drop,std::vector<PlacedPoint>& places){
  check(items.size()>=2,"GROUP_SIZE");
  std::vector<std::wstring> keys;keys.reserve(items.size());
  std::vector<POINT> occupied;occupied.reserve(goal.rows.size());
  for(const auto& x:goal.rows)occupied.push_back(x.second.point);
  std::set<std::wstring,OrdinalLess> unique;
  for(const auto& i:items){
   const auto found=managed.find(i.key);
   check(found!=managed.end(),"GROUP_NOT_OWNED");
   const auto& m=found->second;const auto& original=m.item;
   check(original.key==i.key&&original.child==i.child&&original.path==i.path&&
         original.hasFileId==i.hasFileId&&original.volume==i.volume&&original.fileId==i.fileId&&
         fileIdentity(original),"GROUP_SOURCE_CHANGED");
   check(!goal.rows.count(m.original.key)&&unique.insert(m.original.key).second,"GROUP_DUPLICATE");
   keys.push_back(m.original.key);
  }
  std::vector<POINT> planned;
  const POINT anchor=managed.at(items.front().key).original.point;
  check(group_drop::plan(work,goal.spacing,goal.icon,goal.flags,anchor,drop,occupied,keys.size(),planned),
        "GROUP_NO_ROOM");
  places.resize(keys.size());
  for(std::size_t i=0;i<keys.size();++i){
   auto row=managed.at(items[i].key).original;row.point=planned[i];
   goal.rows.emplace(keys[i],std::move(row));places[i].accepted=planned[i];
  }
  return keys;
 }
 void batch(NativeSnapshot&goal,const std::wstring&snapTarget=L"",const std::vector<std::wstring>&group={},
            const NativeSnapshot* settledExit=nullptr){
  // waitModel has just supplied two matching observations. On the owner
  // thread nothing is dispatched between that read and this call.
  NativeSnapshot snapshot;
  if(!settledExit)snapshot=capture();
  const auto& now=settledExit?*settledExit:snapshot;
  check(sameConfig(goal,now)&&now.rows.size()==goal.rows.size(),"BATCH_VIEW_CHANGED");
  std::vector<PCUITEMID_CHILD> children;std::vector<POINT> points;
  for(auto& x:goal.rows){
   auto f=now.rows.find(x.first);
   check(f!=now.rows.end()&&canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(x.second.child.data()),
        reinterpret_cast<PCUIDLIST_RELATIVE>(f->second.child.data())),"BATCH_ID_CHANGED");
   if(settledExit&&!(goal.flags&FWF_AUTOARRANGE)&&x.second.point.x==f->second.point.x&&x.second.point.y==f->second.point.y)continue;
   children.push_back(reinterpret_cast<PCUITEMID_CHILD>(f->second.child.data()));
   points.push_back(x.second.point);
  }
  if(!children.empty()){check(fv_->SelectAndPositionItems(UINT(children.size()),children.data(),points.data(),SVSI_POSITIONITEM|SVSI_NOSTATECHANGE)==S_OK,"POSITION_BATCH");++positionBatches;}
  if(!snapTarget.empty()||!group.empty()){
   const auto after=capture();
   const auto align=[&](const std::wstring& key){
    const auto expected=goal.rows.find(key);const auto actual=after.rows.find(key);
    check(expected!=goal.rows.end()&&actual!=after.rows.end(),"PLACED_ITEM_MISSING");
    const auto dx=std::int64_t(actual->second.point.x)-expected->second.point.x;
    const auto dy=std::int64_t(actual->second.point.y)-expected->second.point.y;
    if(dx||dy){
     check((goal.flags&FWF_SNAPTOGRID)&&!(goal.flags&FWF_AUTOARRANGE)&&goal.spacing.x>0&&goal.spacing.y>0&&
           std::abs(dx)<=std::int64_t(goal.spacing.x)/2+1&&std::abs(dy)<=std::int64_t(goal.spacing.y)/2+1,
           "TARGET_GRID_READBACK");
     expected->second.point=actual->second.point;
    }
   };
   if(!snapTarget.empty())align(snapTarget);
   for(const auto& key:group){
    align(key);
    const auto p=after.rows.at(key).point;
    for(const auto& other:after.rows)if(other.first!=key){
     const auto q=other.second.point;
     check(std::abs(std::int64_t(q.x)-p.x)>=std::max(1L,goal.spacing.x/2)||
           std::abs(std::int64_t(q.y)-p.y)>=std::max(1L,goal.spacing.y/2),"GROUP_CELL_COLLISION");
    }
   }
  }
  // No list-view write if neither the selection nor any coordinates changed.
  // A position batch can disturb focus: recheck it after an actual write.
  if(!settledExit||!(children.empty()?SelectionEqual(folder_,now.selection,goal.selection):Equal(fv_,folder_,goal.selection)))
   check(SUCCEEDED(Restore(fv_,list_,folder_,goal.selection)),"SELECTION_RESTORE");
  // A settled exit goes straight to show(), whose pre-paint readback
  // performs this same full verification before permitting any redraw.
  if(!settledExit)check(sameLayout(goal,capture()),"BATCH_READBACK");
 }
 void setRedraw(bool value){check(fv_->SetRedraw(value?TRUE:FALSE)==S_OK,"REDRAW");redraw_=value;if(value)++redrawOn;else++redrawOff;}
 void show(const NativeSnapshot&goal,bool closing=false){
  check(sameLayout(goal,capture(closing)),"PREPAINT_LAYOUT");
  lastStable_=goal;setRedraw(true);
  RedrawWindow(def_,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
  check(sameLayout(goal,capture(closing)),"POSTPAINT_LAYOUT");
 }
 void refreshModel(){check(view_->Refresh()==S_OK,"REFRESH");++refreshes;}
 const NativeRow& find(const NativeSnapshot&snap,const Item&i,const CanonicalLookup<const NativeRow*>* lookup=nullptr,LONGLONG* change=nullptr){
  check(pidlValid(i.child.data(),ULONG(i.child.size())),"REQUEST_PIDL");
  const auto child=reinterpret_cast<PCUIDLIST_RELATIVE>(i.child.data());
  const auto same=[&](const NativeRow& row){return canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(row.child.data()),child);};
  const NativeRow*found=nullptr;
  if(lookup)if(auto hint=lookup->hint(child);hint&&same(**hint))found=*hint;
  if(!found)for(auto&x:snap.rows)if(same(x.second)){check(!found,"AMBIGUOUS_TARGET");found=&x.second;}
  check(found,"TARGET_NOT_VISIBLE");
  if(!i.path.empty())check(CompareStringOrdinal(found->path.c_str(),-1,i.path.c_str(),-1,TRUE)==CSTR_EQUAL,"TARGET_PATH");check(fileIdentity(i,change),"TARGET_FILE_ID");return *found;}
 // Only attempt to repopulate rows the active view itself supplied. This is
 // a bounded optimisation, not a limit on how many items a card can hold.
 // Any refusal, partial insertion, identity or position discrepancy falls
 // back to the ordinary authoritative refresh with redraw still suspended.
 bool refillForStop(const ManagedSet& prior,const NativeSnapshot& before,NativeSnapshot& goal){
  if(!old_||attached_||!owner()||notificationPending_||!filter_||filter_->priorFilter||
     (before.flags&FWF_AUTOARRANGE)||prior.empty()||prior.size()>256||
     goal.rows.size()!=before.rows.size()+prior.size())return false;
  const auto deadline=GetTickCount64()+200;
  wchar_t lastFixed=0;
  try{
   for(const auto& entry:prior){
    const auto& m=entry.second;
    const auto& path=m.original.path;
    LONGLONG change=0;
    if(!m.item.hasFileId||!m.changeAtHide||path.size()<4||path[1]!=L':'||path[2]!=L'\\'||
       !pidlValid(m.original.child.data(),ULONG(m.original.child.size()))||
       !fileIdentity(m.item,&change)||change!=m.changeAtHide)return false;
    const wchar_t drive[]={path[0],L':',L'\\',0};
    if((path[0]!=lastFixed&&GetDriveTypeW(drive)!=DRIVE_FIXED)||GetTickCount64()>=deadline)return false;
    lastFixed=path[0];
   }
   // A live selection can make the Shell recalculate details for every
   // insertion. Temporarily clear only the selection under the redraw gate.
   // The saved goal (or the unchanged rollback snapshot) restores it.
   if(!before.selection.selected.empty()&&FAILED(Restore(fv_,list_,folder_,Selection{})))return false;
   for(const auto& entry:prior){
    if(GetTickCount64()>=deadline)return false;
    // Do not pass a pointer into the rollback snapshot to the mutable COM API.
    const auto& child=entry.second.original.child;
    Pidl copy(ILCloneChild(reinterpret_cast<PCUITEMID_CHILD>(child.data())));
    UINT index=UINT(-1);
    if(!copy||old_->AddObject(reinterpret_cast<PUITEMID_CHILD>(copy.get()),&index)!=S_OK||
       index==UINT(-1))return false;
   }
   // No index is trusted. Check all keys/identities, positions and selection
   // on the same owner thread, including two stable observations before batch.
   pump();
   int count=0;
   if(fv_->ItemCount(SVGIO_ALLVIEW,&count)!=S_OK||count<0||
      size_t(count)!=goal.rows.size())return false;
   auto stable=captureStable(GetTickCount64()+120,true);
   if(!sameConfig(goal,stable)||stable.rows.size()!=goal.rows.size())return false;
   batch(goal,{}, {},&stable);
   // If anything changed on disk while the view was accepting rows, let
   // Explorer re-enumerate instead of retaining an out-of-date shell item.
   for(const auto& entry:prior){
    LONGLONG now=0;
    if(!fileIdentity(entry.second.item,&now)||now!=entry.second.changeAtHide)return false;
   }
   return sameLayout(goal,capture(true));
  }catch(...){return false;}
 }
 // Terminal cleanup is retryable. A failed rollback never marks the session
 // stopped while a callback can still filter; the lease timer retries the same
 // known-good full native layout under the same redraw guard.
 Reply recoverTerminal(){
  Reply r;r.complete=true;r.hr=E_FAIL;if(!owner()||busy_){r.hr=E_PENDING;return r;}busy_=true;struct Guard{bool&v;~Guard(){v=false;}}guard{busy_};
  try{if(redraw_)setRedraw(false);active_=false;detach();refreshModel();waitModel(recoveryFull_);batch(recoveryFull_);show(recoveryFull_);managed_.clear();selectionRetention_={};compromised_=false;stopped=true;r.success=true;r.originalStateVerified=true;r.othersUnchanged=true;r.rolledBack=true;r.hr=S_OK;r.visibleCount=int(recoveryFull_.rows.size());}
  catch(const std::exception&e){lastError=e.what();if(!redraw_)try{setRedraw(true);}catch(...){};}
  return r;
 }
 Reply invoke(Command command,const Item&item={},POINT point={},ULONGLONG rollback=0,const std::vector<Item>&items={}){
  Reply reply;reply.complete=true;reply.nativeRequested=point;reply.hr=E_FAIL;
  if(notificationPending_&&!busy_)finishNotification();
  if(busy_){reply.hr=E_PENDING;return reply;}if(!owner()||stopped){reply.hr=E_HANDLE;return reply;}
  if(compromised_){if(command==Command::Stop||command==Command::RestoreAll)return recoverTerminal();reply.hr=E_PENDING;return reply;}
  if(command==Command::Ping){reply.success=true;reply.hr=S_OK;reply.othersUnchanged=true;reply.visibleCount=int(capture().rows.size());return reply;}
  if((command==Command::Stop||command==Command::RestoreAll)&&managed_.empty()&&!attached_){try{auto before=captureStable();check(sameLayout(before,capture()),"EMPTY_STOP_READBACK");reply.visibleCount=int(before.rows.size());reply.success=true;reply.othersUnchanged=true;reply.originalStateVerified=true;reply.hr=S_OK;if(command==Command::Stop)stopped=true;}catch(...){reply.hr=E_FAIL;}return reply;}
  busy_=true;struct Guard{bool&b;~Guard(){b=false;}}busy{busy_};++commands;
  NativeSnapshot before;ManagedSet oldManaged;SelectionRetention oldRetention;bool haveBefore=false,mutationStarted=false;
  try{
   const bool closing=command==Command::Stop;
   before=captureStable(0,closing);oldManaged=managed_;oldRetention=selectionRetention_;haveBefore=true;auto nextRetention=oldRetention;auto goal=before;const DWORD input=inputStamp();std::wstring snapTarget;
   ManagedSet additions;
   if(command==Command::HideBatch){
    check(!items.empty()&&items.size()<=before.rows.size(),"BATCH_SOURCE_COUNT");std::set<std::wstring,OrdinalLess> nativeKeys;
    // Complete preflight first: a bad final item must not partially hide earlier
    // items or repaint the desktop merely to roll back an unchanged model.
    CanonicalLookup<const NativeRow*> visible(folder_);
    if(items.size()>=visible.threshold)
     for(const auto& x:before.rows)if(!visible.insert(x.second.child,&x.second))break;
    for(const auto&i:items){check(!i.key.empty(),"EMPTY_KEY");check(!managed_.count(i.key),"ALREADY_MANAGED");LONGLONG change=0;const auto& row=find(before,i,&visible,&change);
     check(nativeKeys.insert(row.key).second,"BATCH_DUPLICATE_NATIVE_ITEM");check(additions.emplace(i.key,Managed{i,row,change}).second,"BATCH_DUPLICATE_KEY");}
   }
   // The projected snapshot is private. No desktop changes or redraw until
   // every source identity and every destination cell have been validated.
   std::vector<std::wstring> revealed;
   if(command==Command::RevealBatch){
    check(std::abs(std::int64_t(point.x))<=1000000&&std::abs(std::int64_t(point.y))<=1000000,"DROP_POINT_RANGE");
    revealed=planReveal(goal,managed_,items,visibleArea(point),point,reply.placements);
   }
   // Prepare the optional index before pausing visual updates. It is only
   // useful for sizable restores and drops. Small desktops keep the old path.
   if(command==Command::HideBatch&&managed_.size()+additions.size()>=CanonicalLookup<std::wstring>::threshold){
    auto index=std::make_unique<CanonicalLookup<std::wstring>>(folder_);
    auto addKeys=[&](const ManagedSet& rows){
     for(const auto& entry:rows)if(!index->insert(entry.second.item.child,entry.first))return false;
     return true;
    };
    if(addKeys(managed_)&&addKeys(additions))lookup_=std::move(index);
    else lookup_.reset();
   }else if(command==Command::Stop||command==Command::RestoreAll||command==Command::Rollback)lookup_.reset();
   mutationStarted=true;setRedraw(false);
   if(command==Command::HideBatch){managed_.insert(additions.begin(),additions.end());attach();goal=project(before);
    nextRetention={};if(oldManaged.empty()&&!SelectionEqual(folder_,before.selection,goal.selection)){nextRetention.valid=true;nextRetention.full=before.selection;nextRetention.projected=goal.selection;}
   }
   else if(command==Command::RevealBatch){
    nextRetention={};
    for(const auto& member:items)managed_.erase(member.key);
   }
   else if(command==Command::Hide){nextRetention.valid=false;check(!item.key.empty(),"EMPTY_KEY");check(!managed_.count(item.key),"ALREADY_MANAGED");LONGLONG change=0;auto row=find(before,item,nullptr,&change);managed_.emplace(item.key,Managed{item,row,change});attach();goal=project(before);}
   else if(command==Command::RevealPlace){nextRetention.valid=false;check(std::int64_t(point.x)>=-1000000&&std::int64_t(point.x)<=1000000&&std::int64_t(point.y)>=-1000000&&std::int64_t(point.y)<=1000000,"DROP_POINT_RANGE");auto m=managed_.find(item.key);check(m!=managed_.end()&&fileIdentity(m->second.item),"NOT_MANAGED");auto row=m->second.original;snapTarget=row.key;goal.rows[row.key]=row;managed_.erase(m);goal=project(goal);goal.rows[row.key].point=freePoint(goal,row.key,point);}
   else if(command==Command::RestoreAll||command==Command::Stop){
    // A visible item may have been moved into a managed item's former cell.
    // Reserve every still-valid managed original first, so collision repair
    // never consumes another restored item's intact original position.
    std::vector<std::wstring> restored;
    for(auto&m:managed_)if(fileIdentity(m.second.item)&&!goal.rows.count(m.second.original.key)){
     goal.rows.emplace(m.second.original.key,m.second.original);restored.push_back(m.second.original.key);
    }
    const int sx=std::max(int(goal.spacing.x),goal.icon),sy=std::max(int(goal.spacing.y),goal.icon);
    check(sx>0&&sy>0,"RESTORE_SPACING");
    for(const auto&key:restored){auto&row=goal.rows.at(key);bool collision=false;
     for(const auto&other:goal.rows)if(other.first!=key&&
      std::abs(std::int64_t(other.second.point.x)-row.point.x)<sx&&
      std::abs(std::int64_t(other.second.point.y)-row.point.y)<sy){collision=true;break;}
     if(collision)row.point=freePoint(goal,key,row.point);
    }
    // Startup may hide the originally selected/focused/marked item. Restore it
    // only while the projected visible selection has not been superseded.
    if(oldRetention.valid&&SelectionEqual(folder_,before.selection,oldRetention.projected))goal.selection=retainedSelection(oldRetention.full,goal,oldManaged);
    nextRetention={};managed_.clear();
   }
   else if(command==Command::Rollback){check(undo_.token&&rollback==undo_.token&&inputStamp()==undo_.input,"UNDO_STALE");managed_=undo_.managed;goal=undo_.before;nextRetention=undo_.retention;reply.rolledBack=true;}
   else check(command==Command::Refresh,"COMMAND");
   if(managed_.empty())detach();else attach();
   if(managed_.size()<CanonicalLookup<std::wstring>::threshold)lookup_.reset();
   if(!closing||!refillForStop(oldManaged,before,goal)){
    const auto priorCalls=filterCalls;refreshModel();
    auto observed=waitModel(goal,managed_.empty()?-1:priorCalls,closing);
    check(sameConfig(goal,observed),"REFRESH_SETTINGS_CHANGED");
    if(command==Command::RevealPlace)reply.nativeAccepted=goal.rows.at(snapTarget).point;
    batch(goal,snapTarget,revealed,closing?&observed:nullptr);
   }
   show(goal,closing);
   if(command==Command::RevealBatch){
    for(std::size_t i=0;i<revealed.size();++i)reply.placements[i].actual=goal.rows.at(revealed[i]).point;
    reply.nativeAccepted=reply.placements.front().accepted;
    reply.actual=reply.placements.front().actual;
   }
   reply.success=true;reply.othersUnchanged=true;reply.originalStateVerified=reply.rolledBack;reply.hr=S_OK;reply.token=++generation_;reply.visibleCount=int(goal.rows.size());reply.targetHidden=command==Command::Hide||command==Command::HideBatch;
   if(command==Command::RevealPlace){auto actual=capture();for(auto&x:actual.rows)if(canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(x.second.child.data()),reinterpret_cast<PCUIDLIST_RELATIVE>(item.child.data())))reply.actual=x.second.point;}
   if(command==Command::Hide||command==Command::HideBatch||command==Command::RevealBatch||command==Command::RevealPlace){undo_={reply.token,input,before,oldManaged,oldRetention};}
   selectionRetention_=std::move(nextRetention);
   if(command==Command::Stop)stopped=true;
   return reply;
  }catch(const std::exception&error){lookup_.reset();lastError=error.what();
   reply.placements.clear();reply.success=false;reply.token=0;reply.hr=E_FAIL;
   if(haveBefore&&!mutationStarted){reply.originalStateVerified=true;reply.othersUnchanged=true;reply.visibleCount=int(before.rows.size());return reply;}
   try{if(haveBefore){if(redraw_)setRedraw(false);managed_=oldManaged;selectionRetention_=oldRetention;if(managed_.empty())detach();else attach();refreshModel();waitModel(before);batch(before);show(before);reply.rolledBack=true;reply.originalStateVerified=true;reply.othersUnchanged=true;reply.visibleCount=int(before.rows.size());}}
   catch(...){reply.originalStateVerified=false;active_=false;compromised_=true;recoveryFull_=before;for(auto&m:oldManaged)if(fileIdentity(m.second.item))recoveryFull_.rows[m.second.original.key]=m.second.original;managed_=oldManaged;}
   if(!redraw_){try{setRedraw(true);}catch(...){compromised_=true;}}
   return reply;
  }
 }
 // Called only by the existing exact-view owner-thread subclass. Engine
 // transactions produce the same Win32 notifications but must not invalidate
 // their own startup checkpoint; later native selection intent always wins.
 void observeSelectionMessage(UINT message,WPARAM,LPARAM value)noexcept{
  if(!selectionRetention_.valid||busy_||notificationPending_||!owner())return;
  if(message==LVM_SETSELECTIONMARK){selectionRetention_.valid=false;return;}
  if(message==LVM_SETITEMSTATE&&value){LVITEMW row{};SIZE_T read=0;
   if(ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(value),&row,sizeof row,&read)&&read==sizeof row&&(row.stateMask&(LVIS_SELECTED|LVIS_FOCUSED)))selectionRetention_.valid=false;
  }else if(message==WM_NOTIFY&&value){NMHDR header{};SIZE_T read=0;
   if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(value),&header,sizeof header,&read)||read!=sizeof header||header.hwndFrom!=list_)return;
   if(header.code==LVN_ITEMCHANGED){NMLISTVIEW notification{};
    if(ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(value),&notification,sizeof notification,&read)&&read==sizeof notification&&(notification.uChanged&LVIF_STATE)&&((notification.uOldState^notification.uNewState)&(LVIS_SELECTED|LVIS_FOCUSED)))selectionRetention_.valid=false;
   }else if(header.code==LVN_ODSTATECHANGED){NMLVODSTATECHANGE notification{};
    if(ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(value),&notification,sizeof notification,&read)&&read==sizeof notification&&((notification.uOldState^notification.uNewState)&(LVIS_SELECTED|LVIS_FOCUSED)))selectionRetention_.valid=false;
   }
  }
 }
 void externalRefresh(){if(busy_||managed_.empty()||stopped)return;++externalRefreshes;invoke(Command::Refresh);}
 bool busy()const{return busy_;}bool drawing()const{return redraw_;}bool needsRecovery()const{return compromised_;}bool hasManaged()const{return !managed_.empty();}
 void setNotificationScheduler(std::function<void()> schedule){scheduleNotification_=std::move(schedule);}
 bool notificationPending()const{return notificationPending_;}
 void finishNotification(){
  if(!notificationPending_||busy_||!owner())return;busy_=true;struct Guard{bool&v;~Guard(){v=false;}}guard{busy_};NativeSnapshot goal=notificationBefore;
  try{auto now=captureStable();goal=now;for(auto&old:notificationBefore.rows){auto at=goal.rows.find(old.first);if(at!=goal.rows.end()&&canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(old.second.child.data()),reinterpret_cast<PCUIDLIST_RELATIVE>(at->second.child.data())))at->second.point=old.second.point;}
   goal.selection=notificationBefore.selection;auto missing=[&](const std::vector<BYTE>&p){if(p.empty())return false;for(auto&r:goal.rows)if(canonical(folder_,reinterpret_cast<PCUIDLIST_RELATIVE>(p.data()),reinterpret_cast<PCUIDLIST_RELATIVE>(r.second.child.data())))return false;return true;};
   goal.selection.selected.erase(std::remove_if(goal.selection.selected.begin(),goal.selection.selected.end(),missing),goal.selection.selected.end());if(missing(goal.selection.focused))goal.selection.focused.clear();if(missing(goal.selection.marked))goal.selection.marked.clear();
   batch(goal);show(goal);notificationPending_=false;
  }catch(const std::exception&e){lastError=e.what();active_=false;compromised_=true;recoveryFull_=goal;for(auto&m:managed_)if(fileIdentity(m.second.item))recoveryFull_.rows[m.second.original.key]=m.second.original;notificationPending_=false;if(!redraw_)try{setRedraw(true);}catch(...){};}
 }
 LONG offOwnerCallbacks()const{return filter_?filter_->offOwnerCallbacks():0;}
 HRESULT callback(UINT msg,WPARAM w,LPARAM l){if(msg==14&&!busy_&&hasManaged()&&scheduleNotification_)try{if(!notificationPending_){notificationBefore=capture();setRedraw(false);notificationPending_=true;++notifications;}scheduleNotification_();}catch(...){}return filter_->previous?filter_->previous->MessageSFVCB(msg,w,l):E_NOTIMPL;}
 // Last resort only after timed recovery failed. Do not move icons back to
 // a stale snapshot. Leave native enumeration in charge, even if the view
 // refuses to detach an old callback. This is NOT a verified restoration.
 void retireUnverified() noexcept {
  busy_=true;
  active_=false;
  notificationPending_=false;
  if(filter_)filter_->disarm();
  if(!owner())return;
  const bool refill=hasManaged()||attached_;
  try{detach();}catch(...){}
  if(!redraw_)try{setRedraw(true);}catch(...){}
  if(refill)try{refreshModel();}catch(...){}
 }
 void emergencyRestore(){if(!stopped)invoke(Command::Stop);}
};
inline HRESULT Filter::MessageSFVCB(UINT m,WPARAM w,LPARAM l){if(!ownerCallback())return E_NOTIMPL;return engine_?engine_->callback(m,w,l):(previous?previous->MessageSFVCB(m,w,l):E_NOTIMPL);}
inline HRESULT Filter::ShouldShow(IShellFolder*f,PCIDLIST_ABSOLUTE p,PCUITEMID_CHILD child){if(!ownerCallback())return S_OK;auto original=priorFilter?priorFilter->ShouldShow(f,p,child):S_OK;if(original!=S_OK)return original;try{return !engine_||engine_->allow(f,child)?S_OK:S_FALSE;}catch(...){return S_OK;}}
}
