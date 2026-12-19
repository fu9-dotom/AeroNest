#pragma once
#include <windows.h>
#include <cwchar>
#include <vector>
#include <string>
#include <cstdint>
#include <dwmapi.h>
inline bool desktopBandOwn(HWND w) {
    DWORD p=0; const DWORD t=GetWindowThreadProcessId(w,&p);
    return w&&IsWindow(w)&&p==GetCurrentProcessId()&&t==GetCurrentThreadId()&&
        !(GetWindowLongPtrW(w,GWL_STYLE)&WS_CHILD)&&GetParent(w)==nullptr&&GetWindow(w,GW_OWNER)==nullptr;
}
inline bool desktopBandKeepCardsAboveMirrors() {
    // Snapshot only our two desktop-widget classes before changing Z order.
    // Moving mirrors downward preserves each foreign window's order vs cards.
    std::vector<HWND> mirrors;
    HWND lowestCard=nullptr;
    std::size_t mirrorsAbove=0;
    HWND at=GetTopWindow(nullptr);
    unsigned visited=0;
    for(;at&&visited<4096;at=GetWindow(at,GW_HWNDNEXT),++visited){
        wchar_t name[96]{};
        if(!GetClassNameW(at,name,96))continue;
        const bool card=std::wcscmp(name,L"CourseDesktopIconLayerInteractivePreviewCard")==0;
        const bool mirror=std::wcscmp(name,L"CourseDesktopLayerMirrorIcon")==0;
        if((!card&&!mirror)||!desktopBandOwn(at)||!IsWindowVisible(at)||IsIconic(at))continue;
        if(GetWindowLongPtrW(at,GWL_EXSTYLE)&WS_EX_TOPMOST)return false;
        if(mirror)mirrors.push_back(at);
        else {lowestCard=at;mirrorsAbove=mirrors.size();}
    }
    if(at)return false; // Bounded even if the native window list keeps changing.
    if(!lowestCard||!mirrorsAbove)return true;
    constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
    // Reverse insertion after the fixed floor retains the original mirror order.
    for(std::size_t i=mirrorsAbove;i>0;--i){
        const HWND mirror=mirrors[i-1];
        if(!desktopBandOwn(lowestCard)||!desktopBandOwn(mirror)||
           !IsWindowVisible(lowestCard)||!IsWindowVisible(mirror)||
           ((GetWindowLongPtrW(lowestCard,GWL_EXSTYLE)|GetWindowLongPtrW(mirror,GWL_EXSTYLE))&WS_EX_TOPMOST))return false;
        if(!SetWindowPos(mirror,lowestCard,0,0,0,0,flags)||
           (GetWindowLongPtrW(mirror,GWL_EXSTYLE)&WS_EX_TOPMOST))return false;
    }
    return true;
}
inline bool desktopBandPlace(HWND own,HWND referenceHost,std::wstring* diagnostic=nullptr) {
    auto note=[&](const wchar_t* stage,HWND root=nullptr,HWND prior=nullptr){if(!diagnostic)return;const auto error=GetLastError();DWORD a=0,b=0,c=0;auto shell=GetShellWindow();GetWindowThreadProcessId(root,&a);GetWindowThreadProcessId(shell,&b);GetWindowThreadProcessId(prior,&c);wchar_t cls[96]{},pc[96]{};GetClassNameW(root,cls,96);GetClassNameW(prior,pc,96);*diagnostic=std::wstring(stage)+L" error="+std::to_wstring(error)+L" root="+std::to_wstring(reinterpret_cast<std::uintptr_t>(root))+L" rootClass="+cls+L" rootPid="+std::to_wstring(a)+L" shell="+std::to_wstring(reinterpret_cast<std::uintptr_t>(shell))+L" shellPid="+std::to_wstring(b)+L" prior="+std::to_wstring(reinterpret_cast<std::uintptr_t>(prior))+L" priorClass="+pc+L" priorPid="+std::to_wstring(c);SetLastError(error);};
    if(!desktopBandOwn(own)||!referenceHost){note(L"own-or-reference");return false;}
    HWND shell=GetShellWindow(),root=GetAncestor(referenceHost,GA_ROOT);
    DWORD p=0,r=0;
    GetWindowThreadProcessId(shell,&p);GetWindowThreadProcessId(root,&r);
    wchar_t cls[64]{};
    if(!p||p!=r||!GetClassNameW(root,cls,64)||
       (std::wcscmp(cls,L"Progman")&&std::wcscmp(cls,L"WorkerW"))){note(L"root-identity",root);return false;}
    // Insert immediately above the shell desktop, below ordinary application
    // windows. No foreign parent, owner, focus, input capture or input attach.
    HWND prior=GetWindow(root,GW_HWNDPREV);
    unsigned examined=0;
    while(prior&&examined++<4096){
        DWORD process=0;GetWindowThreadProcessId(prior,&process);
        RECT anchorRect{};const bool hasArea=GetWindowRect(prior,&anchorRect)&&anchorRect.right>anchorRect.left&&anchorRect.bottom>anchorRect.top;
        DWORD cloaked=0;const HRESULT cloakStatus=DwmGetWindowAttribute(prior,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
        // Nonvisual helper/minimized/cloaked windows are not application-layer
        // anchors. Some belong to protected processes and reject insertion;
        // their position must not determine whether our desktop card can show.
        if(process&&process!=GetCurrentProcessId()&&hasArea&&IsWindowVisible(prior)&&!IsIconic(prior)&&
           !(SUCCEEDED(cloakStatus)&&cloaked))break;
        prior=GetWindow(prior,GW_HWNDPREV);
    }
    if(prior&&examined>=4096){note(L"anchor-enumeration-limit",root,prior);return false;}
    constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
    if(GetWindowLongPtrW(own,GWL_EXSTYLE)&WS_EX_TOPMOST){
        if(!SetWindowPos(own,HWND_NOTOPMOST,0,0,0,0,flags)){note(L"clear-topmost",root,prior);return false;}
    }
    // Inserting after a topmost taskbar would implicitly promote our widget.
    // HWND_TOP preserves the non-topmost band while remaining below taskbar.
    if(prior&&(GetWindowLongPtrW(prior,GWL_EXSTYLE)&WS_EX_TOPMOST))prior=HWND_TOP;
    if(!SetWindowPos(own,prior?prior:HWND_TOP,0,0,0,0,flags)){note(L"insert",root,prior);return false;}
    if(GetWindowLongPtrW(own,GWL_EXSTYLE)&WS_EX_TOPMOST){note(L"unexpected-topmost",root,prior);return false;}
    const bool okay=desktopBandKeepCardsAboveMirrors();note(okay?L"placed":L"mirror-order",root,prior);return okay;
}
// Only change our own window. No input queue attachment, ownership, activation
// or topmost use. The desktop may deliberately cover non-minimisable popups.
inline bool desktopBandEnsure(HWND own,HWND referenceHost) {
    if(!desktopBandOwn(own)||!referenceHost||!IsWindow(referenceHost)||!IsWindowVisible(own)||IsIconic(own))return false;
    const HWND root=GetAncestor(referenceHost,GA_ROOT);
    const HWND shell=GetShellWindow();
    DWORD a=0,b=0;GetWindowThreadProcessId(root,&a);GetWindowThreadProcessId(shell,&b);
    wchar_t name[64]{};
    if(!a||a!=b||!GetClassNameW(root,name,64)||
       (std::wcscmp(name,L"Progman")&&std::wcscmp(name,L"WorkerW")))return false;
    const HWND foreground=GetAncestor(GetForegroundWindow(),GA_ROOT);
    auto before=[](HWND first,HWND second){
        for(HWND at=GetTopWindow(nullptr);at;at=GetWindow(at,GW_HWNDNEXT)){
            if(at==first)return true;
            if(at==second)return false;
        }
        return false;
    };
    if(foreground==root){
        // Do not let cloaked UWP/background shell windows below the raised
        // desktop prevent the widget from returning to the desktop band.
        if(before(root,own))return desktopBandPlace(own,referenceHost);
        return true;
    }
    // After Show Desktop is undone, lower widgets behind the restored normal
    // foreground app if needed. Never move the app or give our widget focus.
    if(foreground&&foreground!=own&&IsWindowVisible(foreground)&&!IsIconic(foreground)){
        DWORD process=0;GetWindowThreadProcessId(foreground,&process);
        if(process!=GetCurrentProcessId()&&before(own,foreground)&&before(foreground,root))
            return desktopBandPlace(own,referenceHost);
    }
    return true;
}
