#pragma once
#include "Client.hpp"
#include "Model.hpp"
#include <QCoreApplication>
#include <QImage>
#include <QFileInfo>
#include <QTimer>
#include <QThread>
#include <QElapsedTimer>
#include <commctrl.h>
#include <map>
#include <memory>
#include "ShellGlyph.hpp"
#include "StartupIcons.hpp"

namespace v3ui {
struct Entry {
 native_v3::Item item;
 QString reference,title;
 QImage icon;
 QByteArray iconStamp;
 POINT position{};
 bool visible=false,isDirectory=false,available=true;
};
// Both GUI and worker mirrors invalidate the same previous pixels on entry.
// An earlier in-flight startup/drop batch must not overwrite a newer choice.
// This short transfer tag never becomes a persistent 32-byte cache key.
inline bool beginDropIcon(Entry& e,const std::string& id,quint64 serial){
 if(!startup_icons::isShortcut(id))return false;
 e.icon=QImage{};
 e.iconStamp=QByteArrayLiteral("drop:")+QByteArray::number(serial);
 return true;
}
struct Inventory {
 native_v3::Identity identity;
 std::map<std::string,Entry> entries;
 std::set<std::string> visible;
 POINT spacing{},origin{};
 RECT workArea{};
 UINT dpi=96,iconSize=32;
 DWORD folderFlags=0;
};
// Called only after a complete, idle enumeration on the same native view.
// Missing files and virtual Shell items must survive as long as a card owns them.
inline void pruneInventory(Inventory& next,const std::set<std::string>& members){
 for(auto it=next.entries.begin();it!=next.entries.end();){
  if(!next.visible.count(it->first)&&!members.count(it->first))it=next.entries.erase(it);
  else ++it;
 }
}
// Inventory refresh may only have changed the desktop position of an
// unrelated icon. Do not rebuild a user's search results in that case.
inline bool presentationChanged(const Inventory& before,const Inventory& next,const dm::Snapshot& state){
 for(const auto& row:state.rows)for(const auto& key:row.second){
  const auto a=before.entries.find(key),b=next.entries.find(key);
  if(a==before.entries.end()||b==next.entries.end()){
   if((a==before.entries.end())!=(b==next.entries.end()))return true;
   continue;
  }
  const auto& x=a->second;const auto& y=b->second;
  if(x.reference!=y.reference||x.title!=y.title||x.available!=y.available||
     x.icon.cacheKey()!=y.icon.cacheKey())return true;
 }
 return false;
}
struct Result {native_v3::Identity identity; native_v3::Reply receipt; Entry entry; qint64 milliseconds=0;QString error;int externalRefreshes=-1,refreshes=-1,commands=-1;};
struct HydrationResult {
 Result result;Inventory inventory;int requested=0,hidden=0;
 qint64 nativeMilliseconds=0,iconMilliseconds=0;
 bool pendingIcons=false;
 startup_icons::Stats iconStats;
 int commandsDelta=0,refreshesDelta=0,positionBatchesDelta=0,redrawOffDelta=0,redrawOnDelta=0;
};
// Desktop COM pointers live exclusively on one STA QThread. The temporary
// icon STA receives only independent, absolute PIDL byte copies.
// In particular no Explorer RPC, bootstrap wait, or icon extraction occurs in Drop.
class Worker final:public QObject {
 native_v3::Client client_;
 CComPtr<IFolderView2> folder_;
 PIDLIST_ABSOLUTE root_=nullptr;
 QTimer *heartbeat_=nullptr;
 Inventory cache_;
 std::unique_ptr<startup_icons::Pass> icons_;
 std::unique_ptr<startup_icons::Pass> dropIcons_;
 bool initialized_=false;
 static void need(bool b,const char *s){if(!b)throw std::runtime_error(s);}
 static QString name(PCIDLIST_ABSOLUTE p,SIGDN kind){PWSTR s=nullptr;const HRESULT hr=SHGetNameFromIDList(p,kind,&s);QString result;if(SUCCEEDED(hr)&&s)result=QString::fromWCharArray(s);CoTaskMemFree(s);return result;}
 void bind(){
  CComPtr<IShellWindows>w;need(SUCCEEDED(w.CoCreateInstance(CLSID_ShellWindows)),"SHELL_WINDOWS");
  CComVariant location(CSIDL_DESKTOP),empty;CComPtr<IDispatch>d;long h=0;
  need(w->FindWindowSW(&location,&empty,SWC_DESKTOP,&h,SWFO_NEEDDISPATCH,&d)==S_OK,"DESKTOP");
  CComQIPtr<IServiceProvider>sp(d);CComPtr<IShellBrowser>b;CComPtr<IShellView>v;
  need(sp&&SUCCEEDED(sp->QueryService(SID_STopLevelBrowser,IID_PPV_ARGS(&b)))&&SUCCEEDED(b->QueryActiveShellView(&v)),"SHELL_VIEW");
  need(SUCCEEDED(v->QueryInterface(IID_PPV_ARGS(&folder_))),"FOLDER_VIEW2");
  CComPtr<IPersistFolder2>folder;need(SUCCEEDED(folder_->GetFolder(IID_PPV_ARGS(&folder)))&&SUCCEEDED(folder->GetCurFolder(&root_))&&root_,"ROOT_PIDL");
 }
 static void fileIdentity(Entry&e,const std::string&key,UINT dpi,bool stamp){
  e.iconStamp.clear();
  if(e.item.path.empty())return;
  native_v3::Handle f(CreateFileW(e.item.path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr));
  FILE_ID_INFO id{};if(f.h!=INVALID_HANDLE_VALUE&&GetFileInformationByHandleEx(f.h,FileIdInfo,&id,sizeof id)){
   e.item.hasFileId=true;e.item.volume=id.VolumeSerialNumber;memcpy(e.item.fileId.data(),id.FileId.Identifier,16);
   if(stamp){
    BY_HANDLE_FILE_INFORMATION info{};
    if(GetFileInformationByHandle(f.h,&info)){
     const auto& mt=info.ftLastWriteTime;
     const auto time=(quint64(mt.dwHighDateTime)<<32)|mt.dwLowDateTime;
     const auto length=(quint64(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
     e.iconStamp=startup_icons::fingerprint(key,e.item.volume,e.item.fileId.data(),time,length,dpi);
    }
   }
  }
 }
 static QImage icon(PCIDLIST_ABSOLUTE absolute,UINT dpi){return shell_glyph::extract(absolute,dpi);}
 Inventory enumerate(bool iconsForAll=false,const std::set<std::string>* members=nullptr,
                     const std::set<std::string>* startupMembers=nullptr){
  Inventory next=cache_;next.identity=client_.identity();next.visible.clear();for(auto&kv:next.entries)kv.second.visible=false;
  HWND list=reinterpret_cast<HWND>(next.identity.window);need(IsWindow(list),"NATIVE_VIEW_LOST");
  next.origin={0,0};need(ScreenToClient(list,&next.origin)!=FALSE,"VIEW_COORDINATES");next.origin={0,0};need(ClientToScreen(list,&next.origin)!=FALSE,"VIEW_ORIGIN");
  next.dpi=GetDpiForWindow(list);if(!next.dpi)next.dpi=96;
  int size=32;FOLDERVIEWMODE mode{};need(SUCCEEDED(folder_->GetViewModeAndIconSize(&mode,&size)),"NATIVE_ICON_SIZE");next.iconSize=UINT(size);
  need(SUCCEEDED(folder_->GetCurrentFolderFlags(&next.folderFlags)),"NATIVE_FOLDER_FLAGS");
  need(SUCCEEDED(folder_->GetSpacing(&next.spacing)),"NATIVE_SPACING");
  MONITORINFO monitor{sizeof monitor};need(GetMonitorInfoW(MonitorFromWindow(list,MONITOR_DEFAULTTOPRIMARY),&monitor)!=FALSE,"WORK_AREA");next.workArea=monitor.rcWork;
  int count=0;need(SUCCEEDED(folder_->ItemCount(SVGIO_ALLVIEW,&count))&&count>=0,"INVENTORY_COUNT");
  for(int i=0;i<count;i++){
   PITEMID_CHILD child=nullptr;need(SUCCEEDED(folder_->Item(i,&child))&&child,"INVENTORY_ITEM");
   struct Free{LPITEMIDLIST p;~Free(){CoTaskMemFree(p);}}freeChild{child};
   auto n=ILGetSize(child);need(n<=native_v3::PidlMax,"PIDL_LIMIT");
   PIDLIST_ABSOLUTE absolute=ILCombine(root_,child);need(absolute,"COMBINE_PIDL");Free freeAbsolute{absolute};
   QString path=name(absolute,SIGDN_FILESYSPATH),reference=path.isEmpty()?name(absolute,SIGDN_DESKTOPABSOLUTEPARSING):path;
   need(!reference.isEmpty(),"EMPTY_REFERENCE");auto key=desktop_item_policy::referenceKey(reference);auto id=key.toUtf8().toStdString();
   need(next.visible.insert(id).second,"DUPLICATE_CANONICAL_ID");
   Entry e;auto found=next.entries.find(id);if(found!=next.entries.end())e=found->second;
   e.reference=reference;e.title=name(absolute,SIGDN_NORMALDISPLAY);e.item.key=key.toStdWString();e.item.path=path.toStdWString();
   CComPtr<IShellItem> shellItem;SFGAOF attributes=0;
   e.isDirectory=SUCCEEDED(SHCreateItemFromIDList(absolute,IID_PPV_ARGS(&shellItem)))&&
     SUCCEEDED(shellItem->GetAttributes(SFGAO_FOLDER,&attributes))&&(attributes&SFGAO_FOLDER);
   e.available=true;
   e.item.child.assign(reinterpret_cast<BYTE*>(child),reinterpret_cast<BYTE*>(child)+n);e.visible=true;fileIdentity(e,id,next.dpi,startupMembers&&startupMembers->count(id));
   need(SUCCEEDED(folder_->GetItemPosition(child,&e.position)),"NATIVE_POSITION_READ");
   if(iconsForAll&&e.icon.isNull())e.icon=icon(absolute,next.dpi);
   next.entries[id]=std::move(e);
  }
  if(members){
   need(!client_.uncertain()&&identityEqual(next.identity,cache_.identity)&&
        identityEqual(next.identity,client_.identity()),"INVENTORY_VIEW_CHANGED");
   pruneInventory(next,*members);
  }
  // Hidden desktop rows intentionally stay cached. Recheck filesystem presence on
  // this existing STA inventory pass, never during GUI filtering or sorting.
  for(auto& [key,e]:next.entries)if(!e.visible&&!e.item.path.empty())
   e.available=GetFileAttributesW(e.item.path.c_str())!=INVALID_FILE_ATTRIBUTES;
  cache_=next;return next;
 }
 void ensureIcon(Entry&e){if(!e.icon.isNull())return;auto absolute=ILCombine(root_,reinterpret_cast<PCUIDLIST_RELATIVE>(e.item.child.data()));if(absolute){e.icon=icon(absolute,cache_.dpi);CoTaskMemFree(absolute);}}
 void counters(Result&r){
  const auto wire=client_.diagnosticsWire();if(!wire||!r.receipt.complete)return;
  for(int i=0;i<30;i++){const auto before=InterlockedCompareExchange(&wire->resultSequence,0,0);if(before&1)continue;MemoryBarrier();const auto snapshot=wire->result;MemoryBarrier();
   if(before==InterlockedCompareExchange(&wire->resultSequence,0,0)){r.externalRefreshes=snapshot.externalRefreshes;r.refreshes=snapshot.refreshes;r.commands=snapshot.commands;return;}}
 }
 native_v3::Result counterSample(){
  const auto wire=client_.diagnosticsWire();need(wire,"COUNTER_CHANNEL");
  for(int i=0;i<30;i++){const auto before=InterlockedCompareExchange(&wire->resultSequence,0,0);if(before&1)continue;MemoryBarrier();const auto snapshot=wire->result;MemoryBarrier();
   if(before==InterlockedCompareExchange(&wire->resultSequence,0,0))return snapshot;}
  throw std::runtime_error("UNSETTLED_COUNTERS");
 }
public:
 explicit Worker(QObject*parent=nullptr):QObject(parent){}
 ~Worker(){if(root_)CoTaskMemFree(root_);}
 void initialize(const QString&dll,const QString&sha,std::function<void(Inventory,QString)>done,
                 const std::vector<std::string>& saved){
  QString error;
  try{
   HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);need(SUCCEEDED(hr),"WORKER_STA");initialized_=true;
   need(client_.connect(dll.toStdWString(),sha.toStdWString()),"BRIDGE_CONNECT");
   heartbeat_=new QTimer(this);heartbeat_->setInterval(500);connect(heartbeat_,&QTimer::timeout,this,[this]{client_.heartbeat();});heartbeat_->start();
   const std::set<std::string> members(saved.begin(),saved.end());
   bind();cache_=enumerate(false,nullptr,&members);
  }catch(const std::exception&e){error=QString::fromUtf8(e.what());}
  done(cache_,error);
 }
 void inventory(native_v3::Identity view,const std::set<std::string>&members,
                std::function<void(Inventory,QString)>done){
  QString error;
  try{
   need(!client_.uncertain()&&identityEqual(view,client_.identity()),"INVENTORY_NOT_SETTLED");
   enumerate(false,&members);
  }catch(const std::exception&e){error=QString::fromUtf8(e.what());}
  done(cache_,error);
 }
 // Drain only completed pixels. A drop, deletion or refreshed item may
 // already have superseded this snapshot; never recreate or move a row here.
 startup_icons::Batch collectIcons(bool drop=false){
  auto& pass=drop?dropIcons_:icons_;
  if(!pass)return {};
  auto b=pass->take();
  b.ready.erase(std::remove_if(b.ready.begin(),b.ready.end(),[this](const auto& v){
   const auto it=cache_.entries.find(v.id);
   if(it==cache_.entries.end()||it->second.visible||it->second.iconStamp!=v.key||v.image.isNull())return true;
   it->second.icon=v.image;return false;
  }),b.ready.end());
  if(b.done)pass.reset();
  return b;
 }
 // Reuse the asynchronous pixel decoder without disturbing a startup pass.
 // The UI coalesces later selections until this pass has drained.
 void startDropIcons(const std::set<std::string>& keys){
  if(dropIcons_)return;
  try{
   std::vector<startup_icons::Job> jobs;jobs.reserve(keys.size());
   for(const auto& id:keys){
    const auto it=cache_.entries.find(id);
    if(it==cache_.entries.end())continue;
    const auto& entry=it->second;
    if(entry.visible||!entry.icon.isNull()||entry.item.child.empty())continue;
    auto p=ILCombine(root_,reinterpret_cast<PCUIDLIST_RELATIVE>(entry.item.child.data()));
    if(!p)continue;
    struct Free{LPITEMIDLIST p;~Free(){CoTaskMemFree(p);}}freePidl{p};
    jobs.push_back({id,QByteArray(reinterpret_cast<const char*>(p),ILGetSize(p)),entry.iconStamp});
   }
   if(jobs.empty())return;
   dropIcons_=std::make_unique<startup_icons::Pass>(std::move(jobs),QString{},cache_.dpi);
   dropIcons_->start(QThread::LowPriority);
   if(!dropIcons_->isRunning()&&!dropIcons_->isFinished())dropIcons_.reset();
  }catch(...){dropIcons_.reset();} // A missing image must not undo a saved drop.
 }
 void hydrate(const std::vector<std::string>&ids,const QString&cacheFile,std::function<void(HydrationResult)>done,
              const std::set<std::string>& leading={}){
  HydrationResult h;auto&r=h.result;r.identity=client_.identity();QElapsedTimer total;total.start();bool dispatched=false;
  try{
   std::vector<native_v3::Item>items;std::vector<std::string>visible;std::set<std::string>seen;
   QElapsedTimer icons;icons.start();
   std::vector<startup_icons::Job> jobs; jobs.reserve(ids.size());
   for(const auto&id:ids){
    need(seen.insert(id).second,"DUPLICATE_SAVED_MEMBER");auto it=cache_.entries.find(id);
    if(it==cache_.entries.end()||!it->second.visible)continue;
    const auto& entry=it->second;
    if(entry.icon.isNull()){
     auto p=ILCombine(root_,reinterpret_cast<PCUIDLIST_RELATIVE>(entry.item.child.data()));
     if(p){
      struct Free{LPITEMIDLIST p;~Free(){CoTaskMemFree(p);}}freePidl{p};
      jobs.push_back({id,QByteArray(reinterpret_cast<const char*>(p),ILGetSize(p)),entry.iconStamp});
     }else ++h.iconStats.unavailable;
    }
    items.push_back(it->second.item);visible.push_back(id);
   }
   // Start the pixel-only work before the one native transaction. No
   // extraction, cache read, or join is required to present the cards.
   if(!jobs.empty()){
    client_.heartbeat();
    if(!leading.empty())std::stable_partition(jobs.begin(),jobs.end(),[&](const auto& j){return leading.count(j.id)!=0;});
    icons_=std::make_unique<startup_icons::Pass>(std::move(jobs),cacheFile,cache_.dpi);
    icons_->start(QThread::LowPriority);
    if(!icons_->isRunning()&&!icons_->isFinished()){icons_.reset();h.iconStats.unavailable=int(items.size());}
   }
   h.iconMilliseconds=icons.elapsed();h.requested=int(items.size());
   if(items.empty()){
    r.receipt.complete=r.receipt.success=r.receipt.targetHidden=r.receipt.othersUnchanged=r.receipt.originalStateVerified=true;r.receipt.hr=S_OK;
   }else{
    const auto before=counterSample();QElapsedTimer native;native.start();dispatched=true;r.receipt=client_.hideBatch(items);h.nativeMilliseconds=native.elapsed();
    if(r.receipt.complete){const auto after=counterSample();
     h.commandsDelta=after.commands-before.commands;h.refreshesDelta=after.refreshes-before.refreshes;h.positionBatchesDelta=after.positionBatches-before.positionBatches;
     h.redrawOffDelta=after.redrawOff-before.redrawOff;h.redrawOnDelta=after.redrawOn-before.redrawOn;counters(r);
    }
    if(r.receipt.complete&&r.receipt.success&&r.receipt.targetHidden){
     for(const auto&id:visible){cache_.entries.at(id).visible=false;cache_.visible.erase(id);}h.hidden=int(visible.size());
    }
   }
  }catch(const std::exception&e){r.error=QString::fromUtf8(e.what());r.receipt.complete=!dispatched;r.receipt.success=false;r.receipt.originalStateVerified=!dispatched;r.receipt.othersUnchanged=!dispatched;r.receipt.hr=E_INVALIDARG;}
  if(icons_&&r.receipt.complete&&r.receipt.success&&r.receipt.targetHidden&&r.receipt.othersUnchanged){
   auto batch=collectIcons();h.pendingIcons=!batch.done;
   const int failed=h.iconStats.unavailable;h.iconStats=batch.stats;h.iconStats.unavailable+=failed;
  }else if(icons_)icons_->requestInterruption();
  r.milliseconds=total.elapsed();h.inventory=cache_;done(std::move(h));
 }
 // For both directions, do not publish a tentative batch in either cache.
 // Called in queue order after the joint store commits, before any new work.
 void publishBatch(const std::vector<std::string>& ids,const std::vector<native_v3::PlacedPoint>& points,quint64 serial){
  for(std::size_t i=0;i<ids.size();++i){
   const auto& key=ids[i];auto it=cache_.entries.find(key);
   if(it==cache_.entries.end())continue;
   it->second.visible=!points.empty();
   if(points.empty()){cache_.visible.erase(key);beginDropIcon(it->second,key,serial);}
   else{it->second.position=points.at(i).actual;cache_.visible.insert(key);}
  }
 }
 void act(Action action,std::function<void(Result)>done){
  Result result;result.identity=client_.identity();QElapsedTimer elapsed;elapsed.start();bool dispatched=false;
  try{
   if(action.kind==ActionKind::Rollback){
    dispatched=true;result.receipt=client_.invoke(native_v3::Command::Rollback,{},POINT{},action.token);
   }else if(!action.batch.empty()){
    const bool leaving=action.kind==ActionKind::Leave;
    need(leaving||action.kind==ActionKind::Enter,"DROP_BATCH_KIND");
    std::vector<native_v3::Item> items;items.reserve(action.batch.size());
    for(const auto& key:action.batch){
     auto it=cache_.entries.find(key);
     need(it!=cache_.entries.end()&&it->second.visible!=leaving&&(!leaving||it->second.available),"DROP_SOURCE_CHANGED");
     items.push_back(it->second.item);
    }
    // One native transaction, no intermediate layout or per-item refresh.
    dispatched=true;
    result.receipt=leaving?client_.revealBatch(items,POINT{action.native.x,action.native.y}):client_.hideBatch(items);
   }else{
    auto it=cache_.entries.find(action.id);
    // A known source already has a validated canonical PIDL/path/fileID. F5
    // temporarily rebuilds the model, so an eager re-enumeration here can falsely
    // turn it invisible before the native engine can issue its settled busy ACK.
    // Hide still performs its own canonical identity and native readback checks.
    if(it==cache_.entries.end()){enumerate();it=cache_.entries.find(action.id);}
    need(it!=cache_.entries.end(),"ITEM_NOT_IN_NATIVE_INVENTORY");
    if(action.kind==ActionKind::Enter)need(it->second.visible,"ITEM_NOT_VISIBLE");
    // Only prepare the icon ticket here; actual link pixels are queued
    // after the membership commit. Keep the original visibility in Result
    // in case the native action is rolled back by the layout store.
    if(action.kind==ActionKind::Enter&&!beginDropIcon(it->second,action.id,action.serial))
     ensureIcon(it->second);
    result.entry=it->second;
    dispatched=true;result.receipt=client_.invoke(action.kind==ActionKind::Enter?native_v3::Command::Hide:native_v3::Command::RevealPlace,it->second.item,POINT{action.native.x,action.native.y});
    if(result.receipt.complete&&result.receipt.success){it->second.visible=!result.receipt.targetHidden;if(it->second.visible){it->second.position=result.receipt.actual;cache_.visible.insert(action.id);}else cache_.visible.erase(action.id);}
   }
  }catch(const std::exception&e){result.error=QString::fromUtf8(e.what());result.receipt.complete=!dispatched;result.receipt.success=false;result.receipt.originalStateVerified=!dispatched;result.receipt.othersUnchanged=!dispatched;result.receipt.hr=E_INVALIDARG;}
  result.milliseconds=elapsed.elapsed();done(std::move(result));
 }
 void interruptPixelJobs(){
  if(icons_)icons_->requestInterruption();
  if(dropIcons_)dropIcons_->requestInterruption();
 }
 void command(native_v3::Command command,std::function<void(Result)>done){
  // The UI has stopped consuming these pixels. Allow the current decode to
  // finish during native restoration, not after it. Still join in stop().
  if(command==native_v3::Command::Stop)interruptPixelJobs();
  Result r;r.identity=client_.identity();QElapsedTimer t;t.start();
  // The lease may have restored the entire desktop while this process was
  // suspended. Do not send a second Stop to an already-closed session.
  const bool closing=command==native_v3::Command::Stop;
  const bool alreadyRestored=closing&&client_.restored();
  if(!alreadyRestored)r.receipt=client_.invoke(command);
  // A watchdog Stop can also win the race between checking and dispatch.
  // E_HANDLE alone, or a destroyed window, is never evidence of restoration.
  if(alreadyRestored||(closing&&!r.receipt.success&&client_.restored())){
   r.receipt={};r.receipt.complete=r.receipt.success=r.receipt.othersUnchanged=true;
   r.receipt.hr=S_OK;
  }
  r.milliseconds=t.elapsed();counters(r);done(r);
 }
 void reconcile(std::function<void(bool,bool,Result)>done){
  Result result;result.identity=client_.identity();
  if(client_.uncertain())result.receipt=client_.pollReply();
  // No new request is dispatched by this read-only poll. A matching late ACK
  // clears the original slot, or a verified lease Stop confirms restoration.
  done(client_.restored(),!client_.uncertain(),result);
 }
 void stop(std::function<void()>done){
  interruptPixelJobs();
  if(heartbeat_)heartbeat_->stop();client_.shutdown();icons_.reset();dropIcons_.reset();folder_.Release();if(root_){CoTaskMemFree(root_);root_=nullptr;}if(initialized_){CoUninitialize();initialized_=false;}done();}
};
}
