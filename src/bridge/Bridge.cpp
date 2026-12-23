#include "Engine.hpp"
#include "SessionHealth.hpp"
#include "BatchTransfer.hpp"
#include <exdisp.h>
#include <servprov.h>
#include <memory>
namespace nv=native_v3;
namespace {
struct Session;
Session*current=nullptr;
struct Session {
 nv::transfer::Inbox transfers;
 nv::session::LeaseWatch lease;
 nv::Handle map,owner,ready,ack;nv::Shared*wire=nullptr;std::unique_ptr<nv::Shared> header;
 CComPtr<IShellView> view;std::unique_ptr<nv::Engine> engine;HWND window=nullptr;bool externalQueued=false,notificationQueued=false,closed=false;
 static LRESULT CALLBACK windowProc(HWND h,UINT msg,WPARAM w,LPARAM l){
  auto*self=reinterpret_cast<Session*>(GetWindowLongPtrW(h,GWLP_USERDATA));
  if(msg==WM_NCCREATE){self=static_cast<Session*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));self->window=h;self->wire->sessionWindow=reinterpret_cast<ULONGLONG>(h);}
  if(self)try{
   if(msg==nv::CommandMessage){self->command(LONG(w));return 0;}
   if(msg==nv::RefreshMessage){self->externalQueued=false;if(self->engine)self->engine->externalRefresh();return 0;}
   if(msg==nv::NotificationMessage){self->notificationQueued=false;if(self->engine)self->engine->finishNotification();return 0;}
   if(msg==WM_TIMER&&w==81){if(self->engine&&!self->engine->busy()&&!self->closed){
    if(self->engine->notificationPending())self->engine->finishNotification();
    const auto heartbeat=ULONGLONG(InterlockedCompareExchange64(&self->wire->heartbeat,0,0));
    const bool alive=WaitForSingleObject(self->owner.h,0)==WAIT_TIMEOUT;
    if(self->lease.beginCleanup(nv::session::activeMillis(),heartbeat,alive,self->engine->needsRecovery()))self->stop();
   }return 0;}
   if(msg==WM_NCDESTROY){self->window=nullptr;self->closed=true;if(self->wire)nv::session::destroyed(*self->wire);if(current==self)current=nullptr;}
  }catch(...){InterlockedExchange(&self->wire->failed,1);}
  return DefWindowProcW(h,msg,w,l);
 }
 static LRESULT CALLBACK viewProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
  auto*self=reinterpret_cast<Session*>(data);
  if(self&&self->engine)self->engine->observeSelectionMessage(msg,w,l);
  if(self&&self->engine&&!self->engine->drawing()){
   if(msg==WM_PAINT){ValidateRect(h,nullptr);return 0;}
   if(msg==WM_ERASEBKGND)return 1;
  }
  // Win32 DefView's refresh command; key messages are captured before the
  // Explorer accelerator in the thread-specific WH_GETMESSAGE callback below.
  if(self&&!self->closed&&self->engine&&self->engine->hasManaged()&&
     ((msg==WM_COMMAND&&LOWORD(w)==0x7103)||(msg==WM_KEYDOWN&&w==VK_F5))){self->queueRefresh();return 0;}
  return DefSubclassProc(h,msg,w,l);
 }
 void queueRefresh(){if(!externalQueued&&!closed){externalQueued=true;PostMessageW(window,nv::RefreshMessage,0,0);}}
 void queueNotification(){if(!notificationQueued&&!closed){notificationQueued=true;if(!PostMessageW(window,nv::NotificationMessage,0,0))notificationQueued=false;}}
 void report(LONG serial,const nv::Reply&r){
  nv::Result out{};out.serial=serial;out.hr=r.hr;out.success=r.success;out.targetHidden=r.targetHidden;out.othersUnchanged=r.othersUnchanged;out.rolledBack=r.rolledBack;out.originalStateVerified=r.originalStateVerified;out.token=r.token;out.actual=r.actual;out.nativeRequested=r.nativeRequested;out.nativeAccepted=r.nativeAccepted;out.visibleCount=r.visibleCount;
  nv::sendPlacements(out,r);
  if(engine){out.commands=engine->commands;out.refreshes=engine->refreshes;out.externalRefreshes=engine->externalRefreshes;out.positionBatches=engine->positionBatches;out.redrawOff=engine->redrawOff;out.redrawOn=engine->redrawOn;out.badPaints=engine->badPaints;out.filterCalls=engine->filterCalls;out.filterExcludes=engine->filterExcludes;out.offOwnerCallbacks=engine->offOwnerCallbacks();}
  InterlockedIncrement(&wire->resultSequence);MemoryBarrier();wire->result=out;MemoryBarrier();InterlockedIncrement(&wire->resultSequence);SetEvent(ack.h);
 }
 void command(LONG serial){
  if(closed||!engine)return;auto request=std::make_unique<nv::Request>();auto&req=*request;bool read=false;
  for(int i=0;i<20;i++){LONG sequence=InterlockedCompareExchange(&wire->requestSequence,0,0);if(sequence&1)continue;MemoryBarrier();req=wire->request;MemoryBarrier();if(sequence==InterlockedCompareExchange(&wire->requestSequence,0,0)){read=true;break;}}
  if(!read||req.serial!=serial)return;
  nv::Reply reply;reply.complete=true;reply.hr=E_INVALIDARG;
  if(nv::transfer::batchCommand(req.command)||req.command==LONG(nv::Command::PlacementPage)){
   reply=transfers.accept(req,[this](nv::Command op,POINT where,const auto& items){
    return engine->invoke(op,{},where,0,items);
   });
  }else if(!req.batchBytes&&!req.batchCount&&!req.batchOffset&&!req.batchTotal&&wmemchr(req.key,0,nv::TextMax)&&wmemchr(req.path,0,nv::TextMax)&&req.childBytes<=nv::PidlMax&&req.hasFileId<=1&&req.command>=LONG(nv::Command::Ping)&&req.command<=LONG(nv::Command::Rollback)){
   transfers.clear();
   nv::Item item;item.key=req.key;item.path=req.path;item.child.assign(req.child,req.child+req.childBytes);item.hasFileId=req.hasFileId!=0;item.volume=req.volume;memcpy(item.fileId.data(),req.fileId,16);
   reply=engine->invoke(nv::Command(req.command),item,req.point,req.rollbackToken);
  }
  report(serial,reply);
  if(req.command==LONG(nv::Command::Stop)&&nv::session::accepted(reply))finish(reply);
 }
 void finish(const nv::Reply& stopReply){if(closed)return;closed=true;KillTimer(window,81);
  RemoveWindowSubclass(reinterpret_cast<HWND>(header->defview),viewProc,0xC3);RemoveWindowSubclass(reinterpret_cast<HWND>(header->list),viewProc,0xC3);
  nv::session::publish(*wire,stopReply,engine&&engine->stopped);
  DestroyWindow(window);if(current==this)current=nullptr;releaseResources();
 }
 void releaseResources(){
  // Preserve only this tiny inert tombstone and Filter's fail-open delegate.
  // In particular no native view, root PIDL, snapshot, mapping or process/event
  // handle is retained per controller restart.
  transfers.clear();engine.reset();view.Release();header.reset();if(wire){UnmapViewOfFile(wire);wire=nullptr;}
  for(auto*h:{&map.h,&owner.h,&ready.h,&ack.h})if(*h&&*h!=INVALID_HANDLE_VALUE){CloseHandle(*h);*h=nullptr;}
 }
 void stop(){
  if(!engine||closed)return;
  nv::Reply reply;
  try{reply=engine->invoke(nv::Command::Stop);}
  catch(...){reply.hr=E_FAIL;}
  if(closed||!wire)return;
  if(nv::session::accepted(reply)){finish(reply);return;}
  InterlockedExchange(&wire->failed,1);
  if(engine->hasManaged()&&lease.deferOnce(nv::session::activeMillis()))return;
  // The owner is gone or its lease is unusable. Do not cycle through another
  // model refresh every 250 ms. Leave the desktop interactive, never claim a
  // successful readback and use the same teardown as the normal Stop path.
  engine->retireUnverified();
  finish(reply);
 }
};
bool validTarget(const nv::Shared&s,HWND target){
 DWORD pid=0;auto tid=GetWindowThreadProcessId(target,&pid);
 if(s.magic!=nv::Magic||s.size!=sizeof(s)||s.version!=nv::Version||s.targetPid!=GetCurrentProcessId()||s.targetTid!=GetCurrentThreadId()||pid!=s.targetPid||tid!=s.targetTid||s.list!=reinterpret_cast<ULONGLONG>(target)||s.targetStart!=nv::start(GetCurrentProcess())||!nv::classIs(target,L"SysListView32")||!nv::pidlValid(s.root,s.rootBytes,true))return false;
 HWND def=reinterpret_cast<HWND>(s.defview);if(GetParent(target)!=def||!nv::classIs(def,L"SHELLDLL_DefView"))return false;
 const auto image=nv::image(GetCurrentProcess());
 wchar_t wd[MAX_PATH]{};GetWindowsDirectoryW(wd,MAX_PATH);DWORD shellPid=0;GetWindowThreadProcessId(GetShellWindow(),&shellPid);
 return s.mode==0&&pid==shellPid&&_wcsicmp(image.c_str(),(std::wstring(wd)+L"\\explorer.exe").c_str())==0&&(nv::classIs(GetAncestor(target,GA_ROOT),L"Progman")||nv::classIs(GetAncestor(target,GA_ROOT),L"WorkerW"));
}
HRESULT getView(const nv::Shared&s,IShellView**out){
 *out=nullptr;if(s.mode!=0)return E_INVALIDARG;
 CComPtr<IShellWindows>w;auto hr=w.CoCreateInstance(CLSID_ShellWindows);if(FAILED(hr))return hr;
 CComVariant loc(CSIDL_DESKTOP),empty;CComPtr<IDispatch>d;long ignored=0;hr=w->FindWindowSW(&loc,&empty,SWC_DESKTOP,&ignored,SWFO_NEEDDISPATCH,&d);if(FAILED(hr))return hr;
 CComQIPtr<IServiceProvider>sp(d);CComPtr<IShellBrowser>b;hr=sp?sp->QueryService(SID_STopLevelBrowser,IID_PPV_ARGS(&b)):E_NOINTERFACE;return SUCCEEDED(hr)?b->QueryActiveShellView(out):hr;
}
void bootstrap(const MSG&m){
 if(m.message<0xC000||(m.wParam>>32)!=nv::Wire)return;auto cookie=nv::parse(m.wParam,m.lParam);if(RegisterWindowMessageW(nv::message(cookie).c_str())!=m.message)return;
 auto*self=new Session;self->map.h=OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,nv::mapping(cookie).c_str());if(!self->map.h){delete self;return;}
 self->wire=static_cast<nv::Shared*>(MapViewOfFile(self->map.h,FILE_MAP_ALL_ACCESS,0,0,sizeof(nv::Shared)));if(!self->wire){delete self;return;}
 self->header=std::make_unique<nv::Shared>(*self->wire);
 if(!nv::same(cookie,self->header->cookie)||!validTarget(*self->header,m.hwnd)){UnmapViewOfFile(self->wire);delete self;return;}
 self->ready.h=OpenEventW(EVENT_MODIFY_STATE,FALSE,nv::event(cookie,L"ready").c_str());self->ack.h=OpenEventW(EVENT_MODIFY_STATE,FALSE,nv::event(cookie,L"ack").c_str());
 if(InterlockedCompareExchange(&self->wire->claimed,1,0)||!self->ready.h||!self->ack.h){UnmapViewOfFile(self->wire);delete self;return;}
 try{
  nv::check(!current,"ACTIVE_SESSION_EXISTS");nv::check(InSendMessageEx(nullptr)==ISMEX_NOSEND,"INPUT_SYNC");
  self->owner.h=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,self->header->controllerPid);nv::check(self->owner.h&&nv::start(self->owner.h)==self->header->controllerStart,"OWNER_HANDLE");
  DWORD ownSession=0,callerSession=0;nv::check(ProcessIdToSessionId(GetCurrentProcessId(),&ownSession)&&ProcessIdToSessionId(self->header->controllerPid,&callerSession)&&ownSession==callerSession,"OWNER_SESSION");
  HMODULE pin=nullptr;nv::check(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&bootstrap),&pin),"MODULE_PIN");
  nv::check(getView(*self->header,&self->view)==S_OK,"TARGET_VIEW");HWND def=nullptr;nv::check(self->view->GetWindow(&def)==S_OK&&def==reinterpret_cast<HWND>(self->header->defview),"EXACT_VIEW");
  CComQIPtr<IFolderView>fv(self->view);CComPtr<IPersistFolder2>pf;PIDLIST_ABSOLUTE root=nullptr;nv::check(fv&&fv->GetFolder(IID_PPV_ARGS(&pf))==S_OK&&pf->GetCurFolder(&root)==S_OK&&root,"VIEW_ROOT");const bool same=ILIsEqual(root,reinterpret_cast<PCIDLIST_ABSOLUTE>(self->header->root))!=FALSE;CoTaskMemFree(root);nv::check(same,"EXACT_ROOT");
  self->engine=std::make_unique<nv::Engine>(self->view,def,reinterpret_cast<HWND>(self->header->list));
  wchar_t className[96]{};swprintf_s(className,L"NativeDesktopCardsSession-v4-%p",pin);WNDCLASSW cls{};cls.hInstance=pin;cls.lpfnWndProc=Session::windowProc;cls.lpszClassName=className;
  if(!RegisterClassW(&cls)){nv::check(GetLastError()==ERROR_CLASS_ALREADY_EXISTS,"SESSION_CLASS_REGISTER");WNDCLASSW existing{};nv::check(GetClassInfoW(pin,className,&existing)&&existing.hInstance==pin&&existing.lpfnWndProc==Session::windowProc,"SESSION_CLASS_IDENTITY");}
  nv::check(CreateWindowExW(0,cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,pin,self)!=nullptr,"SESSION_WINDOW");
  self->engine->setNotificationScheduler([self]{self->queueNotification();});
  nv::check(SetWindowSubclass(def,Session::viewProc,0xC3,reinterpret_cast<DWORD_PTR>(self))&&SetWindowSubclass(reinterpret_cast<HWND>(self->header->list),Session::viewProc,0xC3,reinterpret_cast<DWORD_PTR>(self)),"REFRESH_SUBCLASS");
  nv::check(SetTimer(self->window,81,250,nullptr)!=0,"OWNER_TIMER");current=self;InterlockedExchange(&self->wire->installed,1);
 }catch(...){InterlockedExchange(&self->wire->failed,1);RemoveWindowSubclass(reinterpret_cast<HWND>(self->header->defview),Session::viewProc,0xC3);RemoveWindowSubclass(reinterpret_cast<HWND>(self->header->list),Session::viewProc,0xC3);if(self->window)DestroyWindow(self->window);}
 SetEvent(self->ready.h);
 if(self->wire->failed)self->releaseResources();
 // Intentional process-lifetime module/session residency covers cached native
 // COM callback references; no claim of unloading is made.
}
}
extern "C" __declspec(dllexport) LRESULT CALLBACK NativeCardsV3Hook(int code,WPARAM w,LPARAM l){
 if(code==HC_ACTION&&w==PM_REMOVE&&l)try{
  auto*m=reinterpret_cast<MSG*>(l);
  if(current&&!current->closed&&current->engine&&current->engine->hasManaged()&&m->message==WM_KEYDOWN&&m->wParam==VK_F5&&
   (m->hwnd==reinterpret_cast<HWND>(current->header->defview)||m->hwnd==reinterpret_cast<HWND>(current->header->list)||IsChild(reinterpret_cast<HWND>(current->header->defview),m->hwnd))){current->queueRefresh();m->message=WM_NULL;m->wParam=0;m->lParam=0;}
  else bootstrap(*m);
 }catch(...){}
 return CallNextHookEx(nullptr,code,w,l);
}
BOOL WINAPI DllMain(HINSTANCE,DWORD,LPVOID){return TRUE;}
