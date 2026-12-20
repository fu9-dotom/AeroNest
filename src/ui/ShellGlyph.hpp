#pragma once

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <atlbase.h>
#include <QImage>
#include <QHash>
#include <QString>
#include <QtGlobal>

// Shell icon pixels only. Call on the transient icon STA or the desktop
// worker, never from a paint or Explorer OLE Drop callback. Neither
// shortcuts nor desktop view settings are modified, and no overlay is requested.
namespace shell_glyph {
inline constexpr int CacheEdge=96;

inline int contentEdge(const QImage& source) {
    if(source.isNull())return 0;
    int left=source.width(),top=source.height(),right=-1,bottom=-1;
    const auto image=source.convertToFormat(QImage::Format_ARGB32);
    for(int y=0;y<image.height();++y){
        const auto* row=reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for(int x=0;x<image.width();++x)if(qAlpha(row[x])){
            left=qMin(left,x);top=qMin(top,y);right=qMax(right,x);bottom=qMax(bottom,y);
        }
    }
    return right<left?0:qMax(right-left+1,bottom-top+1);
}

inline QImage prefer(const QImage& current,const QImage& candidate) {
    const int next=contentEdge(candidate),previous=contentEdge(current);
    if(!next||next<=previous)return current;
    // Some legacy handlers put a tiny original into a 256px transparent jumbo
    // canvas. Scaling that canvas would make the glyph smaller, not sharper.
    // Keep the ordinary Shell version rather than cropping its intended art.
    const int canvas=qMax(candidate.width(),candidate.height());
    if(previous&&canvas>qMax(current.width(),current.height())*2&&next*2<canvas)
        return current;
    return candidate;
}

inline QImage bounded(const QImage& image) {
    if(image.isNull())return {};
    if(image.width()<=CacheEdge&&image.height()<=CacheEdge)return image;
    return image.scaled(CacheEdge,CacheEdge,Qt::KeepAspectRatio,Qt::SmoothTransformation);
}

inline QImage takeIcon(HICON icon) {
    if(!icon)return {};
    const auto result=QImage::fromHICON(icon);DestroyIcon(icon);return result;
}

inline QImage imageListIcon(int kind,int index) {
    CComPtr<IImageList> list;
    if(FAILED(SHGetImageList(kind,IID_PPV_ARGS(&list)))||!list)return {};
    HICON icon=nullptr;
    if(FAILED(list->GetIcon(index,ILD_TRANSPARENT,&icon)))return {};
    return takeIcon(icon);
}

inline int targetPixels(UINT dpi) {
    return qBound(40,MulDiv(40,int(qBound<UINT>(96,dpi,768)),96),CacheEdge);
}

inline bool needsUpgrade(const QImage& image,UINT dpi) {
    return contentEdge(image)<targetPixels(dpi);
}

// An external .ico can be replaced without changing its .lnk timestamp.
// Query only from the icon STA. Keep the Shell as the image decoder: do not
// resolve / launch the target or load a shortcut-supplied executable or DLL.
inline bool hasStandaloneIcon(PCIDLIST_ABSOLUTE absolute) {
    SHFILEINFOW info{};
    if(!absolute||!SHGetFileInfoW(reinterpret_cast<LPCWSTR>(absolute),0,&info,sizeof info,
                                  SHGFI_PIDL|SHGFI_ICONLOCATION))return false;
    return QString::fromWCharArray(info.szDisplayName).endsWith(u".ico",Qt::CaseInsensitive);
}

inline QImage extract(PCIDLIST_ABSOLUTE absolute,UINT dpi=96,QHash<int,QImage>* indices=nullptr) {
    if(!absolute)return {};
    SHFILEINFOW info{};
    const auto ordinary=reinterpret_cast<HIMAGELIST>(SHGetFileInfoW(
        reinterpret_cast<LPCWSTR>(absolute),0,&info,sizeof info,
        SHGFI_PIDL|SHGFI_SYSICONINDEX|SHGFI_LARGEICON|SHGFI_SHELLICONSIZE));
    if(!ordinary)return {};
    // System image indices are shared only for this single STA pass and DPI.
    if(indices){
        const auto found=indices->constFind(info.iIcon);
        if(found!=indices->cend())return found.value();
    }
    QImage result=takeIcon(ImageList_GetIcon(ordinary,info.iIcon,ILD_TRANSPARENT));
    // Use precisely the same system index as before, without ADDOVERLAYS or
    // OVERLAYINDEX. EXTRALARGE scales with DPI and normally already covers
    // the new 40-DIP glyph. JUMBO is only a bounded, content-checked fallback.
    result=prefer(result,imageListIcon(SHIL_EXTRALARGE,info.iIcon));
    if(needsUpgrade(result,dpi))
        result=prefer(result,imageListIcon(SHIL_JUMBO,info.iIcon));
    result=bounded(result);
    if(indices&&!result.isNull())indices->insert(info.iIcon,result);
    return result;
}
}
