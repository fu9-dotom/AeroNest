#pragma once
#include <windows.h>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
namespace aeronest_runtime {
inline QJsonObject inspect() {
 struct Version {ULONG size,major,minor,build,platform;WCHAR service[128];};Version version{};version.size=sizeof(version);
 const auto rtl=reinterpret_cast<LONG(WINAPI*)(Version*)>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion"));
 const bool versionKnown=rtl&&rtl(&version)==0;
 USHORT process=0,native=0;const auto wow=reinterpret_cast<BOOL(WINAPI*)(HANDLE,USHORT*,USHORT*)>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"IsWow64Process2"));
 const bool nativeX64=wow&&wow(GetCurrentProcess(),&process,&native)&&native==0x8664;
 const bool windows11=versionKnown&&version.major==10&&version.build>=22000;
 const wchar_t* libraries[]={L"icuuc.dll"};QJsonArray missing;int icuExports=0;
 const char* exports[]={"ucnv_open","UCNV_TO_U_CALLBACK_SUBSTITUTE","UCNV_FROM_U_CALLBACK_SUBSTITUTE","ucnv_close","ucnv_reset","ucnv_getMaxCharSize","ucnv_getName","ucnv_getToUCallBack","ucnv_getFromUCallBack","ucnv_setToUCallBack","ucnv_setFromUCallBack","ucnv_fromUnicode","ucnv_toUnicode","ucnv_countAvailable","ucnv_getAvailableName","ucnv_cbToUWriteUChars","ucnv_cbFromUWriteUChars","ucnv_toUCountPending","ucnv_fromUCountPending","ucnv_getStandardName"};
 for(auto name:libraries){auto module=LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(module){for(auto symbol:exports){if(GetProcAddress(module,symbol))++icuExports;else missing.append(QString::fromLatin1(symbol));}FreeLibrary(module);}else missing.append(QStringLiteral("Windows system ICU"));}
 DWORD shellPid=0;const HWND shell=GetShellWindow();if(shell)GetWindowThreadProcessId(shell,&shellPid);
 const bool desktopAvailable=shell&&shellPid!=0;
 QJsonObject modulePaths;
 for(const wchar_t* name:{L"Qt6Core.dll",L"Qt6Gui.dll",L"Qt6Widgets.dll",L"vcruntime140.dll",L"msvcp140.dll"}){wchar_t path[32768]{};const auto module=GetModuleHandleW(name);if(module&&GetModuleFileNameW(module,path,32768))modulePaths.insert(QString::fromWCharArray(name),QString::fromWCharArray(path));}
 return {{"application",QStringLiteral("AeroNest")},{"version",QCoreApplication::applicationVersion()},
  {"windowsBuild",int(version.build)},{"windows11",windows11},{"nativeX64",nativeX64},{"systemIcuExports",icuExports},{"missing",missing},
  {"interactiveDesktopAvailable",desktopAvailable},{"desktopBackendConnected",false},{"desktopModified",false},{"runtimeModulePaths",modulePaths},
  {"supportedEnvironment",windows11&&nativeX64&&icuExports==20&&desktopAvailable}};
}
}
