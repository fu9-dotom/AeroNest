#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <cwchar>

namespace studio::rail::visibility {
// SHQueryUserNotificationState describes toast delivery. The shell or a
// wallpaper spanning a monitor can be "busy" even when the desktop is in
// front. Treat the interactive desktop as a normal place to use the rail.
enum class Surface { Desktop, Ours, Window, Fullscreen, Transition };

inline bool shellClass(const wchar_t* name){
    return name&&(!std::wcscmp(name,L"Progman")||!std::wcscmp(name,L"WorkerW")||
                  !std::wcscmp(name,L"SHELLDLL_DefView")||!std::wcscmp(name,L"Shell_TrayWnd")||
                  !std::wcscmp(name,L"Shell_SecondaryTrayWnd"));
}
// A topmost flag alone is not proof that Windows actually exposes the
// pill. Only identify a desktop surface, never another application or
// the taskbar, as a reason to restore the island's z position.
inline HWND desktopOverPill(HWND pill){
    RECT r{};
    if(!GetWindowRect(pill,&r)||IsRectEmpty(&r))return nullptr;
    const HWND hit=WindowFromPoint(POINT{r.left+(r.right-r.left)/2,r.top+(r.bottom-r.top)/2});
    if(!hit||hit==pill)return nullptr;
    const HWND root=GetAncestor(hit,GA_ROOT);
    if(!root||root==pill||root==GetDesktopWindow())return nullptr;
    if(root==GetShellWindow())return root;
    wchar_t name[96]{};
    if(!GetClassNameW(root,name,96))return nullptr;
    return !std::wcscmp(name,L"Progman")||!std::wcscmp(name,L"WorkerW")||
           !std::wcscmp(name,L"SHELLDLL_DefView")?root:nullptr;
}
inline bool covered(QUERY_USER_NOTIFICATION_STATE s,Surface surface){
    if(s==QUNS_NOT_PRESENT||s==QUNS_PRESENTATION_MODE)return true;
    if(surface==Surface::Desktop||surface==Surface::Ours)return false;
    if(s==QUNS_RUNNING_D3D_FULL_SCREEN)return true;
    return s==QUNS_BUSY&&surface==Surface::Fullscreen;
}
inline Surface foreground(HWND active){
    if(!active)return Surface::Transition;
    const HWND root=GetAncestor(active,GA_ROOT);
    if(!root)return Surface::Transition;
    if(root==GetShellWindow()||root==GetDesktopWindow())return Surface::Desktop;
    DWORD pid=0;GetWindowThreadProcessId(root,&pid);
    if(pid==GetCurrentProcessId())return Surface::Ours;
    wchar_t name[96]{};
    if(GetClassNameW(root,name,96)&&shellClass(name))return Surface::Desktop;
    if(!IsWindowVisible(root)||IsIconic(root))return Surface::Transition;
    // A maximised, framed document can overhang the screen by its resize
    // margins (particularly with the taskbar on auto-hide).
    if(IsZoomed(root)&&(GetWindowLongPtrW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION)
        return Surface::Window;
    const auto ex=GetWindowLongPtrW(root,GWL_EXSTYLE);
    if((ex&(WS_EX_NOACTIVATE|WS_EX_TRANSPARENT))!=0)return Surface::Window;
    RECT r{};MONITORINFO m{};m.cbSize=sizeof m;
    if(!GetWindowRect(root,&r)||!GetMonitorInfoW(MonitorFromWindow(root,MONITOR_DEFAULTTONEAREST),&m))
        return Surface::Transition;
    const auto& b=m.rcMonitor;
    return r.left<=b.left&&r.top<=b.top&&r.right>=b.right&&r.bottom>=b.bottom
           ?Surface::Fullscreen:Surface::Window;
}
inline bool pause(){
    QUERY_USER_NOTIFICATION_STATE state{};
    if(FAILED(SHQueryUserNotificationState(&state)))return false;
    if(state!=QUNS_BUSY&&state!=QUNS_RUNNING_D3D_FULL_SCREEN)
        return covered(state,Surface::Transition);
    return covered(state,foreground(GetForegroundWindow()));
}
} // namespace studio::rail::visibility
