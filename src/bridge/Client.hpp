#pragma once
#include "Protocol.h"
#include "SessionHealth.hpp"
#include "BatchTransfer.hpp"
#include <exdisp.h>
#include <servprov.h>
#include <atlbase.h>
#include <bcrypt.h>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <memory>
namespace native_v3 {
class Client {
 Handle mapping_,ready_,ack_,target_,dllFile_;Shared*shared_=nullptr;HMODULE dll_=nullptr;HHOOK hook_=nullptr;LONG serial_=0,inFlight_=0;Cookie cookie_{};Identity identity_{};bool connected_=false,uncertain_=false;
 static void need(bool b,const char*t){if(!b)throw std::runtime_error(t);}
 static std::wstring hash(HANDLE f){BCRYPT_ALG_HANDLE a=nullptr;BCRYPT_HASH_HANDLE h=nullptr;need(BCryptOpenAlgorithmProvider(&a,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,"HASH_PROVIDER");
  struct A{BCRYPT_ALG_HANDLE a;~A(){BCryptCloseAlgorithmProvider(a,0);}}aa{a};DWORD n=0,len=0;need(BCryptGetProperty(a,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&len),sizeof(len),&n,0)>=0,"HASH_LENGTH");
  std::vector<BYTE>obj(len),buf(65536);need(BCryptCreateHash(a,&h,obj.data(),len,nullptr,0,0)>=0,"HASH_CREATE");struct H{BCRYPT_HASH_HANDLE h;~H(){BCryptDestroyHash(h);}}hh{h};
  LARGE_INTEGER zero{};SetFilePointerEx(f,zero,nullptr,FILE_BEGIN);for(;;){DWORD got=0;need(ReadFile(f,buf.data(),DWORD(buf.size()),&got,nullptr)!=FALSE,"HASH_READ");if(!got)break;need(BCryptHashData(h,buf.data(),got,0)>=0,"HASH_DATA");}
  BYTE bytes[32];need(BCryptFinishHash(h,bytes,32,0)>=0,"HASH_FINISH");std::wstring out;for(BYTE b:bytes){out+=L"0123456789ABCDEF"[b>>4];out+=L"0123456789ABCDEF"[b&15];}return out;
 }
 bool bootstrap(const std::wstring&path,const std::wstring&sha){
  dllFile_.h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);need(dllFile_.h!=INVALID_HANDLE_VALUE&&_wcsicmp(hash(dllFile_.h).c_str(),sha.c_str())==0,"BRIDGE_SHA");
  dll_=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);need(dll_!=nullptr,"BRIDGE_LOAD");auto proc=reinterpret_cast<HOOKPROC>(GetProcAddress(dll_,"NativeCardsV3Hook"));need(proc,"BRIDGE_EXPORT");
  hook_=SetWindowsHookExW(WH_GETMESSAGE,proc,dll_,shared_->targetTid);need(hook_!=nullptr,"TARGET_THREAD_HOOK");auto msg=RegisterWindowMessageW(message(cookie_).c_str());need(msg&&PostMessageW(reinterpret_cast<HWND>(shared_->list),msg,wp(cookie_),lp(cookie_)),"BOOTSTRAP_POST");
  need(WaitForSingleObject(ready_.h,5000)==WAIT_OBJECT_0&&shared_->installed==1&&!shared_->failed,"BOOTSTRAP_ACK");
  identity_={shared_->list,shared_->targetStart,cookie_.low};connected_=true;return true;
 }
 void makeShared(){
  need(!shared_,"ALREADY_CONNECTED");need(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&cookie_),sizeof(cookie_),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0,"RANDOM_COOKIE");
  mapping_.h=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),mapping(cookie_).c_str());need(mapping_.h&&GetLastError()!=ERROR_ALREADY_EXISTS,"NEW_MAPPING");
  shared_=static_cast<Shared*>(MapViewOfFile(mapping_.h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));need(shared_,"MAPPING");ZeroMemory(shared_,sizeof(Shared));
  shared_->magic=Magic;shared_->size=sizeof(Shared);shared_->version=Version;shared_->cookie=cookie_;shared_->controllerPid=GetCurrentProcessId();shared_->controllerStart=start(GetCurrentProcess());shared_->heartbeat=LONG64(session::activeMillis());
  ready_.h=CreateEventW(nullptr,TRUE,FALSE,event(cookie_,L"ready").c_str());ack_.h=CreateEventW(nullptr,FALSE,FALSE,event(cookie_,L"ack").c_str());need(ready_.h&&ack_.h,"EVENTS");
 }
public:
 Client()=default;Client(const Client&)=delete;Client&operator=(const Client&)=delete;
 ~Client(){shutdown();if(hook_)UnhookWindowsHookEx(hook_);if(dll_)FreeLibrary(dll_);if(shared_)UnmapViewOfFile(shared_);}
 bool connect(const std::wstring&dllPath,const std::wstring&sha){
  try{makeShared();CComPtr<IShellWindows>w;need(w.CoCreateInstance(CLSID_ShellWindows)==S_OK,"SHELL_WINDOWS");CComVariant loc(CSIDL_DESKTOP),empty;CComPtr<IDispatch>d;long hwnd=0;
   need(w->FindWindowSW(&loc,&empty,SWC_DESKTOP,&hwnd,SWFO_NEEDDISPATCH,&d)==S_OK,"FIND_DESKTOP");CComQIPtr<IServiceProvider>sp(d);CComPtr<IShellBrowser>b;CComPtr<IShellView>v;
   need(sp&&sp->QueryService(SID_STopLevelBrowser,IID_PPV_ARGS(&b))==S_OK&&b->QueryActiveShellView(&v)==S_OK,"FIND_VIEW");HWND def=nullptr;need(v->GetWindow(&def)==S_OK,"VIEW_WINDOW");HWND list=FindWindowExW(def,nullptr,L"SysListView32",nullptr);DWORD pid=0;DWORD tid=GetWindowThreadProcessId(list,&pid),shellPid=0;GetWindowThreadProcessId(GetShellWindow(),&shellPid);
   need(list&&tid&&pid==shellPid&&classIs(def,L"SHELLDLL_DefView"),"NATIVE_TARGET");target_.h=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);need(target_.h,"TARGET_PROCESS");
   wchar_t wd[MAX_PATH]{};GetWindowsDirectoryW(wd,MAX_PATH);need(_wcsicmp(image(target_.h).c_str(),(std::wstring(wd)+L"\\explorer.exe").c_str())==0,"TARGET_IMAGE");
   CComQIPtr<IFolderView>fv(v);CComPtr<IPersistFolder2>folder;PIDLIST_ABSOLUTE root=nullptr;need(fv&&fv->GetFolder(IID_PPV_ARGS(&folder))==S_OK&&folder->GetCurFolder(&root)==S_OK&&root,"ROOT");auto bytes=ILGetSize(root);
   if(bytes>PidlMax){CoTaskMemFree(root);throw std::runtime_error("ROOT_LIMIT");}shared_->rootBytes=bytes;memcpy(shared_->root,root,bytes);CoTaskMemFree(root);
   shared_->mode=0;shared_->targetPid=pid;shared_->targetTid=tid;shared_->targetStart=start(target_.h);shared_->defview=reinterpret_cast<ULONGLONG>(def);shared_->list=reinterpret_cast<ULONGLONG>(list);
   return bootstrap(dllPath,sha);
  }catch(...){return false;}
 }
 Identity identity()const{return identity_;}
 bool connected()const noexcept{return connected_;}
 bool uncertain()const noexcept{return uncertain_;}
 bool restored()const noexcept{
  return session::confirmed(shared_,cookie_,identity_,GetCurrentProcessId());
 }
 void heartbeat()noexcept{
  if(shared_&&!shared_->stopped&&!uncertain_)InterlockedExchange64(&shared_->heartbeat,LONG64(session::activeMillis()));
 }
 // A timeout is not a cancellation. Only a matching, stable receipt can clear
 // the pending serial; no subsequent command may overwrite that request slot.
 Reply pollReply(){
  Reply reply;if(!shared_||!inFlight_){reply.complete=true;reply.hr=E_INVALIDARG;return reply;}
  Result result{};bool read=false;for(int i=0;i<30;i++){auto before=InterlockedCompareExchange(&shared_->resultSequence,0,0);if(before&1)continue;MemoryBarrier();result=shared_->result;MemoryBarrier();if(before==InterlockedCompareExchange(&shared_->resultSequence,0,0)){read=true;break;}}
  if(!read||result.serial!=inFlight_){
   // A closed channel can no longer deliver a matching reply. Record only
   // failure here; a verified terminal Stop is checked independently.
   if(shared_->stopped||(target_.h&&WaitForSingleObject(target_.h,0)==WAIT_OBJECT_0)){
    reply.complete=true;reply.hr=E_HANDLE;inFlight_=0;uncertain_=false;connected_=false;
   }else reply.hr=E_PENDING;
   return reply;
  }
  reply.complete=true;reply.success=result.success!=0;reply.hr=result.hr;reply.targetHidden=result.targetHidden!=0;reply.othersUnchanged=result.othersUnchanged!=0;reply.rolledBack=result.rolledBack!=0;reply.originalStateVerified=result.originalStateVerified!=0;reply.token=result.token;reply.actual=result.actual;reply.nativeRequested=result.nativeRequested;reply.nativeAccepted=result.nativeAccepted;reply.visibleCount=result.visibleCount;
  if(!readPlacements(reply,result)){reply.complete=false;reply.success=false;reply.hr=E_INVALIDARG;}
  inFlight_=0;uncertain_=false;return reply;
 }
private:
 Reply dispatchRequest(std::unique_ptr<Request>request){
  Reply reply;if(inFlight_){reply.hr=E_PENDING;return reply;}if(!connected_||!shared_||shared_->stopped){reply.hr=E_HANDLE;return reply;}heartbeat();request->serial=++serial_;
  HWND h=reinterpret_cast<HWND>(shared_->sessionWindow);DWORD pid=0;if(!h||GetWindowThreadProcessId(h,&pid)!=shared_->targetTid||pid!=shared_->targetPid){reply.hr=E_HANDLE;return reply;}
  ResetEvent(ack_.h);inFlight_=request->serial;InterlockedIncrement(&shared_->requestSequence);MemoryBarrier();shared_->request=*request;MemoryBarrier();InterlockedIncrement(&shared_->requestSequence);
  if(!PostMessageW(h,CommandMessage,WPARAM(serial_),0)){inFlight_=0;reply.hr=HRESULT_FROM_WIN32(GetLastError());return reply;}
  if(WaitForSingleObject(ack_.h,2500)!=WAIT_OBJECT_0){uncertain_=true;reply.hr=HRESULT_FROM_WIN32(WAIT_TIMEOUT);return reply;}
  reply=pollReply();if(!reply.complete)uncertain_=true;return reply;
 }
public:
 Reply invoke(Command command,const Item&item={},POINT point={},std::uint64_t undo=0){
  Reply reply;if(inFlight_){reply.hr=E_PENDING;return reply;}if(!connected_||!shared_||shared_->stopped){reply.hr=E_HANDLE;return reply;}
  if(command==Command::HideBatch||command==Command::RevealBatch||item.child.size()>PidlMax||item.key.size()>=TextMax||item.path.size()>=TextMax){reply.complete=true;reply.hr=E_INVALIDARG;return reply;}
  auto request=std::make_unique<Request>();request->command=LONG(command);request->rollbackToken=undo;request->point=point;request->childBytes=ULONG(item.child.size());if(!item.child.empty())memcpy(request->child,item.child.data(),item.child.size());wcscpy_s(request->key,item.key.c_str());wcscpy_s(request->path,item.path.c_str());request->hasFileId=item.hasFileId;request->volume=item.volume;memcpy(request->fileId,item.fileId.data(),16);
  auto result=dispatchRequest(std::move(request));
  // The terminal command includes the restore. A positive receipt means
  // shutdown() only has local cleanup left, even if the server is unwinding.
  if(command==Command::Stop&&session::accepted(result))connected_=false;
  return result;
 }
 Reply hideBatch(const std::vector<Item>&items){return dispatchBatch(Command::HideBatch,items,{});}
 Reply revealBatch(const std::vector<Item>&items,POINT point){return dispatchBatch(Command::RevealBatch,items,point);}
private:
 Reply dispatchBatch(Command command,const std::vector<Item>&items,POINT point){
  Reply reply;if(inFlight_){reply.hr=E_PENDING;return reply;}if(!connected_||!shared_||shared_->stopped){reply.hr=E_HANDLE;return reply;}
  return transfer::send(command,items,point,[this](auto request){return dispatchRequest(std::move(request));});
 }
public:
 void shutdown()noexcept{if(connected_){if(!inFlight_&&shared_&&!shared_->stopped)try{invoke(Command::Stop);}catch(...){}connected_=false;}if(hook_){UnhookWindowsHookEx(hook_);hook_=nullptr;}}
 // Counter snapshots use the result seqlock; request dispatch remains private.
 Shared* diagnosticsWire()const noexcept{return shared_;}
};
}
