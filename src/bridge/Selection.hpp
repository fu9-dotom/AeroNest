#pragma once
// Selection only. Call Capture/Restore/Equal on the precise native view owner
// thread. No Refresh, redraw, coordinates, file writes, global input or timers.
// Restore returns a failure if partially applied; the enclosing layout
// transaction remains responsible for rollback before reopening redraw.
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <atlbase.h>
#include <vector>
#include <algorithm>
#include <limits>
#include "CanonicalLookup.hpp"

namespace native_v3 {
struct Selection {
    std::vector<std::vector<BYTE>> selected;
    std::vector<BYTE> focused, marked;
};
namespace selection_detail {
inline constexpr UINT MaxPidl = 8192;
inline bool valid(const std::vector<BYTE>& p) noexcept {
    if(p.size()<4 || p.size()>MaxPidl)return false;
    size_t at=0;for(unsigned n=0;n<64;++n){if(at+2>p.size())return false;
        USHORT size=0;memcpy(&size,p.data()+at,2);
        if(!size)return at+2==p.size();
        if(size<2 || size>p.size()-at)return false;at+=size;
    }return false;
}
inline HRESULT copy(PCUITEMID_CHILD p,std::vector<BYTE>& out) {
    out.clear();const auto start=reinterpret_cast<ULONG_PTR>(p);if(start<0x10000)return E_INVALIDARG;
    for(unsigned n=0;n<64;++n){const size_t at=out.size();if(at>MaxPidl-2 || start>UINTPTR_MAX-at)return E_INVALIDARG;
        USHORT count=0;SIZE_T got=0;
        if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(start+at),&count,2,&got)||got!=2)return E_INVALIDARG;
        if(!count){out.push_back(0);out.push_back(0);return valid(out)?S_OK:E_INVALIDARG;}
        if(count<2 || count>MaxPidl-at-2)return E_INVALIDARG;
        out.resize(at+count);if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(start+at),out.data()+at,count,&got)||got!=count)return E_INVALIDARG;
    }return E_INVALIDARG;
}
inline PCUIDLIST_RELATIVE pidl(const std::vector<BYTE>& p) {return reinterpret_cast<PCUIDLIST_RELATIVE>(p.data());}
inline bool same(IShellFolder* folder,const std::vector<BYTE>& a,const std::vector<BYTE>& b) {
    if(a.empty()||b.empty())return a.empty()&&b.empty();
    if(!valid(a)||!valid(b))return false;
    if(a==b)return true;
    const auto h=folder->CompareIDs(SHCIDS_CANONICALONLY,pidl(a),pidl(b));
    return SUCCEEDED(h)&&short(HRESULT_CODE(h))==0;
}
inline HRESULT readIndex(HRESULT h,int& value,int count) noexcept {
    if(FAILED(h))return h;
    if(h==S_FALSE)value=-1;
    return value>=-1&&value<count?S_OK:E_INVALIDARG;
}
struct Row {std::vector<BYTE> id;};
inline HRESULT rows(IFolderView2* view,std::vector<Row>& out) {
    int count=0;auto h=view->ItemCount(SVGIO_ALLVIEW,&count);
    if(FAILED(h))return h;if(count<0)return E_INVALIDARG;
    out.clear();out.reserve(size_t(count));
    for(int i=0;i<count;++i){PITEMID_CHILD raw=nullptr;h=view->Item(i,&raw);
        if(FAILED(h)||!raw){if(raw)CoTaskMemFree(raw);return FAILED(h)?h:E_FAIL;}
        Row r;h=copy(raw,r.id);CoTaskMemFree(raw);if(FAILED(h))return h;out.push_back(std::move(r));
    }
    int end=0;h=view->ItemCount(SVGIO_ALLVIEW,&end);
    return SUCCEEDED(h)&&end==count?S_OK:(FAILED(h)?h:HRESULT_FROM_WIN32(ERROR_RETRY));
}
inline HRESULT owner(IFolderView2* view,HWND list,IShellFolder* expectedFolder) {
    DWORD pid=0;const auto thread=GetWindowThreadProcessId(list,&pid);
    if(!thread||thread!=GetCurrentThreadId()||pid!=GetCurrentProcessId())return RPC_E_WRONG_THREAD;
    wchar_t name[64]{};if(!GetClassNameW(list,name,64)||wcscmp(name,L"SysListView32"))return E_HANDLE;
    // IFolderView2 is a separate Windows view service and need not QI to
    // IOleWindow. The engine binds this list to its IShellView.GetWindow before
    // calling us. Here we independently bind the supplied folder to this view.
    CComPtr<IShellFolder> actualFolder;auto h=view->GetFolder(IID_PPV_ARGS(&actualFolder));if(FAILED(h))return h;
    CComPtr<IUnknown> a,b;if(!actualFolder||!expectedFolder||FAILED(actualFolder->QueryInterface(IID_PPV_ARGS(&a)))||FAILED(expectedFolder->QueryInterface(IID_PPV_ARGS(&b)))||a!=b)return E_INVALIDARG;
    return S_OK;
}
inline HRESULT locate(IShellFolder* folder,const std::vector<Row>& rows,const std::vector<BYTE>& id,int& index,ULONGLONG deadline,
                      const CanonicalLookup<int>* lookup=nullptr) {
    index=-1;if(id.empty())return S_OK;if(!valid(id))return E_INVALIDARG;unsigned matches=0;
    if(GetTickCount64()>deadline)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if(lookup)if(auto hit=lookup->hint(pidl(id));hit&&*hit>=0&&size_t(*hit)<rows.size()&&same(folder,rows[*hit].id,id)){
        index=*hit;return S_OK;
    }
    for(size_t n=0;n<rows.size();++n){if(GetTickCount64()>deadline)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        if(same(folder,rows[n].id,id)){index=int(n);++matches;}}
    return matches==1?S_OK:HRESULT_FROM_WIN32(matches?ERROR_DUPLICATE_TAG:ERROR_NOT_FOUND);
}
inline HRESULT equal(const Selection&a,const Selection&b,IShellFolder* folder,bool& result) {
    result=false;if(a.selected.size()!=b.selected.size())return S_OK;
    if(!same(folder,a.focused,b.focused)||!same(folder,a.marked,b.marked))return S_OK;
    if(a.selected==b.selected&&std::all_of(a.selected.begin(),a.selected.end(),valid)){result=true;return S_OK;}
    std::vector<bool> used(b.selected.size(),false);const auto end=GetTickCount64()+500;
    for(auto& p:a.selected){bool found=false;for(size_t i=0;i<b.selected.size();++i){
        if(GetTickCount64()>end)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        if(!used[i]&&same(folder,p,b.selected[i])){used[i]=true;found=true;break;}}
        if(!found)return S_OK;}
    result=true;return S_OK;
}
}
inline HRESULT Capture(IFolderView2* view,Selection& result) noexcept {
    if(!view)return E_POINTER;try{
        int count=0;auto h=view->ItemCount(SVGIO_ALLVIEW,&count);if(FAILED(h))return h;
        if(count<0)return E_INVALIDARG;
        int focus=-1,mark=-1;
        h=selection_detail::readIndex(view->GetFocusedItem(&focus),focus,count);if(FAILED(h))return h;
        h=selection_detail::readIndex(view->GetSelectionMarkedItem(&mark),mark,count);if(FAILED(h))return h;
        Selection next;
        for(int n=0;n<count;++n){PITEMID_CHILD raw=nullptr;h=view->Item(n,&raw);
            if(FAILED(h)||!raw){if(raw)CoTaskMemFree(raw);return FAILED(h)?h:E_FAIL;}
            DWORD bits=0;h=view->GetSelectionState(raw,&bits);std::vector<BYTE> p;
            if(SUCCEEDED(h))h=selection_detail::copy(raw,p);CoTaskMemFree(raw);if(FAILED(h))return h;
            if(bits&SVSI_SELECT){next.selected.push_back(p);}
            if(n==focus)next.focused=p;if(n==mark)next.marked=std::move(p);
        }
        int end=0;h=view->ItemCount(SVGIO_ALLVIEW,&end);if(FAILED(h)||end!=count)return FAILED(h)?h:HRESULT_FROM_WIN32(ERROR_RETRY);
        result=std::move(next);return S_OK;
    }catch(...){return E_OUTOFMEMORY;}
}
inline HRESULT Equal(IFolderView2* view,IShellFolder* folder,const Selection& expected,bool& equal) noexcept {
    equal=false;if(!view||!folder)return E_POINTER;try{Selection current;const auto h=Capture(view,current);if(FAILED(h))return h;
        return selection_detail::equal(current,expected,folder,equal);
    }catch(...){return E_OUTOFMEMORY;}
}
inline bool Equal(IFolderView2* view,IShellFolder* folder,const Selection& expected) noexcept {
    bool equal=false;return SUCCEEDED(Equal(view,folder,expected,equal))&&equal;
}
inline bool SelectionEqual(IShellFolder* folder,const Selection& a,const Selection& b) noexcept {
    if(!folder)return false;try{bool equal=false;return SUCCEEDED(selection_detail::equal(a,b,folder,equal))&&equal;}catch(...){return false;}
}
inline HRESULT Restore(IFolderView2* view,HWND list,IShellFolder* folder,const Selection& expected) noexcept {
    if(!view||!folder)return E_POINTER;try{
        auto h=selection_detail::owner(view,list,folder);if(FAILED(h))return h;
        std::vector<selection_detail::Row> rows;h=selection_detail::rows(view,rows);if(FAILED(h))return h;
        if(expected.selected.size()>rows.size())return E_INVALIDARG;
        const auto deadline=GetTickCount64()+500;std::vector<int> selected;int focus=-1,mark=-1;
        CanonicalLookup<int> lookup(folder);
        if(expected.selected.size()>=lookup.threshold){
            for(size_t n=0;n<rows.size();++n){
                if(GetTickCount64()>deadline)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
                if(!lookup.insert(rows[n].id,int(n)))break;
            }
        }
        std::vector<bool> used(rows.size());
        for(auto& p:expected.selected){int index=-1;h=selection_detail::locate(folder,rows,p,index,deadline,&lookup);if(FAILED(h)||index<0)return FAILED(h)?h:E_INVALIDARG;
            if(used[index])return E_INVALIDARG;used[index]=true;selected.push_back(index);}
        h=selection_detail::locate(folder,rows,expected.focused,focus,deadline,&lookup);if(FAILED(h))return h;
        h=selection_detail::locate(folder,rows,expected.marked,mark,deadline,&lookup);if(FAILED(h))return h;
        // No mutations until the entire intended selection maps uniquely.
        std::vector<selection_detail::Row> fresh;h=selection_detail::rows(view,fresh);if(FAILED(h))return h;
        if(fresh.size()!=rows.size())return HRESULT_FROM_WIN32(ERROR_RETRY);
        for(size_t n=0;n<fresh.size();++n)if(!selection_detail::same(folder,fresh[n].id,rows[n].id))return HRESULT_FROM_WIN32(ERROR_RETRY);
        h=selection_detail::owner(view,list,folder);if(FAILED(h))return h;
        if(!rows.empty()){
            LVITEMW clear{};clear.stateMask=LVIS_SELECTED|LVIS_FOCUSED;
            if(!SendMessageW(list,LVM_SETITEMSTATE,WPARAM(-1),reinterpret_cast<LPARAM>(&clear)))return E_FAIL;
            for(int index:selected){LVITEMW row{};row.stateMask=LVIS_SELECTED;row.state=LVIS_SELECTED;
                if(!SendMessageW(list,LVM_SETITEMSTATE,WPARAM(index),reinterpret_cast<LPARAM>(&row)))return E_FAIL;}
            if(focus>=0){LVITEMW row{};row.stateMask=LVIS_FOCUSED;row.state=LVIS_FOCUSED;
                if(!SendMessageW(list,LVM_SETITEMSTATE,WPARAM(focus),reinterpret_cast<LPARAM>(&row)))return E_FAIL;}
        }
        SendMessageW(list,LVM_SETSELECTIONMARK,0,LPARAM(mark));
        bool equal=false;h=Equal(view,folder,expected,equal);
        return FAILED(h)?h:(equal?S_OK:E_FAIL);
    }catch(...){return E_OUTOFMEMORY;}
}
}
