#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <cstdint>
#include <string>
#include <vector>
#include <array>
#include <type_traits>
namespace native_v3 {
constexpr ULONG Version=7,Wire=0xCADA5946;
constexpr ULONGLONG Magic=0x434152444E415436ULL;
constexpr UINT CommandMessage=WM_APP+0x603,RefreshMessage=WM_APP+0x604,NotificationMessage=WM_APP+0x605;
// BatchMax is the size of one transport frame, not the capacity of a card or drop.
constexpr size_t PidlMax=8192,TextMax=32768,BatchMax=512,BatchBytesMax=1024*1024;
enum class Command:LONG {Ping=1,Hide=2,RevealPlace=3,RestoreAll=4,Refresh=5,Stop=6,Rollback=7,HideBatch=8,RevealBatch=9,PlacementPage=10};
struct Item {std::wstring key,path;std::vector<BYTE>child;bool hasFileId=false;ULONGLONG volume=0;std::array<BYTE,16> fileId{};};
struct Identity {std::uint64_t window=0,processCreation=0,generation=0;};
// One result per request item, in the original order, bound to one serial.
struct PlacedPoint {POINT accepted,actual;};
struct Reply {
 bool complete=false,success=false,targetHidden=false,othersUnchanged=false,rolledBack=false,originalStateVerified=false;
 std::uint64_t token=0;POINT actual{},nativeRequested{},nativeAccepted{};HRESULT hr=E_PENDING;int visibleCount=0;
 std::vector<PlacedPoint> placements;
};
struct Cookie {ULONG high;ULONGLONG low;};
struct Request {
 LONG command;LONG serial;ULONGLONG rollbackToken;POINT point;
 ULONG childBytes;BYTE child[PidlMax];wchar_t key[TextMax],path[TextMax];
 ULONG hasFileId;ULONGLONG volume;BYTE fileId[16];
 ULONG batchOffset,batchTotal,batchBytes,batchCount;BYTE batch[BatchBytesMax];
};
struct Result {
 LONG serial;HRESULT hr;LONG success,targetHidden,othersUnchanged,rolledBack,originalStateVerified,visibleCount;
 ULONGLONG token;POINT actual,nativeRequested,nativeAccepted;
 LONG commands,refreshes,externalRefreshes,positionBatches,redrawOff,redrawOn,badPaints,filterCalls,filterExcludes,offOwnerCallbacks;
 ULONG placedCount;PlacedPoint placed[BatchMax];
};
inline void sendPlacements(Result& out,const Reply& r){
 out.placedCount=0;
 if(!r.success||r.placements.size()>BatchMax)return;
 for(const auto& p:r.placements)out.placed[out.placedCount++]=p;
}
inline bool readPlacements(Reply& reply,const Result& result){
 if(result.placedCount>BatchMax||(!result.success&&result.placedCount))return false;
 reply.placements.assign(result.placed,result.placed+result.placedCount);return true;
}
struct Shared {
 ULONGLONG magic;ULONG size,version;Cookie cookie;
 DWORD controllerPid,targetPid,targetTid,mode;ULONGLONG controllerStart,targetStart,frame,defview,list;
 ULONG rootBytes;BYTE root[PidlMax];volatile LONG ready,claimed,installed,stopped,failed,requestSequence,resultSequence;
 volatile LONG64 heartbeat;ULONGLONG sessionWindow;
 Request request;Result result;
};
static_assert(std::is_trivially_copyable_v<Shared> && sizeof(void*)==8);
inline std::wstring suffix(Cookie c){wchar_t b[32]{};swprintf_s(b,L"%08lX%016llX",c.high,c.low);return b;}
inline std::wstring mapping(Cookie c){return L"Local\\NativeDesktopCards-v5-"+suffix(c);}
inline std::wstring event(Cookie c,const wchar_t*x){return mapping(c)+L"-"+x;}
inline std::wstring message(Cookie c){return L"NativeDesktopCards.v5."+suffix(c);}
inline WPARAM wp(Cookie c){return (WPARAM(Wire)<<32)|c.high;}
inline LPARAM lp(Cookie c){return LPARAM(c.low);}
inline Cookie parse(WPARAM w,LPARAM l){return {ULONG(w),ULONGLONG(l)};}
inline bool same(Cookie a,Cookie b){return a.high==b.high&&a.low==b.low;}
inline ULONGLONG start(HANDLE p){FILETIME a{},b{},c{},d{};return GetProcessTimes(p,&a,&b,&c,&d)?(ULONGLONG(a.dwHighDateTime)<<32)|a.dwLowDateTime:0;}
inline std::wstring image(HANDLE p){wchar_t b[32768]{};DWORD n=32768;return QueryFullProcessImageNameW(p,0,b,&n)?std::wstring(b,n):L"";}
inline bool classIs(HWND h,const wchar_t*x){wchar_t b[128]{};return GetClassNameW(h,b,128)&&wcscmp(b,x)==0;}
inline bool pidlValid(const BYTE*p,ULONG n,bool root=false){if(root&&n==2&&p[0]==0&&p[1]==0)return true;if(n<4||n>PidlMax)return false;ULONG at=0;for(int i=0;i<64;i++){if(at+2>n)return false;USHORT cb=0;memcpy(&cb,p+at,2);if(!cb)return at+2==n;if(cb<2||cb>n-at)return false;at+=cb;}return false;}
// A bounded, self-contained wire payload. No addresses or COM interfaces cross
// the process boundary; lengths are checked before any target mutation.
struct BatchItemHeader {ULONG keyChars,pathChars,childBytes,hasFileId;ULONGLONG volume;BYTE fileId[16];};
inline bool encodeBatch(const std::vector<Item>&items,BYTE*out,ULONG&bytes,ULONG&count){
 bytes=0;count=0;if(!out||items.empty()||items.size()>BatchMax)return false;size_t at=0;
 for(const auto&i:items){
  if(i.key.empty()||i.key.size()>=TextMax||i.path.size()>=TextMax||i.key.find(L'\0')!=std::wstring::npos||i.path.find(L'\0')!=std::wstring::npos||i.child.size()>PidlMax||!pidlValid(i.child.data(),ULONG(i.child.size())))return false;
  const size_t keyBytes=i.key.size()*sizeof(wchar_t),pathBytes=i.path.size()*sizeof(wchar_t),needed=sizeof(BatchItemHeader)+keyBytes+pathBytes+i.child.size();
  if(needed>BatchBytesMax-at)return false;
  BatchItemHeader h{};h.keyChars=ULONG(i.key.size());h.pathChars=ULONG(i.path.size());h.childBytes=ULONG(i.child.size());h.hasFileId=i.hasFileId?1:0;h.volume=i.volume;memcpy(h.fileId,i.fileId.data(),16);
  memcpy(out+at,&h,sizeof h);at+=sizeof h;memcpy(out+at,i.key.data(),keyBytes);at+=keyBytes;if(pathBytes)memcpy(out+at,i.path.data(),pathBytes);at+=pathBytes;memcpy(out+at,i.child.data(),i.child.size());at+=i.child.size();
 }
 bytes=ULONG(at);count=ULONG(items.size());return true;
}
inline bool decodeBatch(const BYTE*data,ULONG bytes,ULONG count,std::vector<Item>&out){
 if(!data||!count||count>BatchMax||bytes>BatchBytesMax)return false;size_t at=0;std::vector<Item>result;result.reserve(count);
 for(ULONG n=0;n<count;n++){
  if(sizeof(BatchItemHeader)>bytes-at)return false;BatchItemHeader h{};memcpy(&h,data+at,sizeof h);at+=sizeof h;
  if(!h.keyChars||h.keyChars>=TextMax||h.pathChars>=TextMax||h.childBytes>PidlMax||h.hasFileId>1)return false;
  const size_t keyBytes=size_t(h.keyChars)*sizeof(wchar_t),pathBytes=size_t(h.pathChars)*sizeof(wchar_t),needed=keyBytes+pathBytes+h.childBytes;
  if(needed>bytes-at)return false;Item item;item.key.resize(h.keyChars);item.path.resize(h.pathChars);memcpy(item.key.data(),data+at,keyBytes);at+=keyBytes;if(pathBytes)memcpy(item.path.data(),data+at,pathBytes);at+=pathBytes;
  item.child.assign(data+at,data+at+h.childBytes);at+=h.childBytes;if(item.key.find(L'\0')!=std::wstring::npos||item.path.find(L'\0')!=std::wstring::npos||!pidlValid(item.child.data(),h.childBytes))return false;
  item.hasFileId=h.hasFileId!=0;item.volume=h.volume;memcpy(item.fileId.data(),h.fileId,16);result.push_back(std::move(item));
 }
 if(at!=bytes)return false;out=std::move(result);return true;
}
struct Handle {HANDLE h=nullptr;Handle()=default;explicit Handle(HANDLE p):h(p){}~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}Handle(const Handle&)=delete;Handle&operator=(const Handle&)=delete;};
}
