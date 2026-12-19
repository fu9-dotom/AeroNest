#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <QImage>
#include <QPainter>
#include <QPoint>
#include <algorithm>
#include <cstdio>
#include <cstring>

// A temporary drag image owned by the GUI thread. It never participates in
// hit testing, activation, OLE, mouse capture or Explorer window parenting.
class DragVisual final {
public:
    DragVisual() noexcept : thread_(GetCurrentThreadId()) {}
    DragVisual(const DragVisual&)=delete;
    DragVisual& operator=(const DragVisual&)=delete;
    ~DragVisual(){end();}

    bool begin(QImage original,QPoint hotspot,POINT cursor,int count=1,qreal scale=1.) noexcept {
        try {
            end();
            if(GetCurrentThreadId()!=thread_||original.isNull())return false;
            if(active_&&active_!=this)active_->end();
            if(!registerClass())return false;
            original.setDevicePixelRatio(1.0);
            QSize glyph=original.size();
            // The caller already chose physical pixels using the card's DPI.
            // Preserve that size: a 40-DIP glyph at 150% is 60 physical pixels,
            // not another 40px thumbnail. Only cap unusually large inputs.
            if(glyph.width()>128||glyph.height()>128)
                glyph.scale(QSize(128,128),Qt::KeepAspectRatio);
            if(glyph.width()<1||glyph.height()<1)return false;
            constexpr int pad=7;
            const qreal ratio=qBound(1.,scale,3.);
            const int badge=count>1?qRound(18*ratio):0;
            const int badgeWidth=count>1?badge+qRound((count>99?12:count>9?6:0)*ratio):0;
            const int extra=count>1?std::max(0,badgeWidth-glyph.width()/2):0;
            size_=QSize(glyph.width()+pad*2+extra,glyph.height()+pad*2);
            hotspot_=QPoint(pad+qBound(0,qRound(double(hotspot.x())*glyph.width()/original.width()),glyph.width()),
                            pad+qBound(0,qRound(double(hotspot.y())*glyph.height()/original.height()),glyph.height()));
            QImage image(size_,QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QImage shadow=original.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            {
                QPainter tint(&shadow);
                tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tint.fillRect(shadow.rect(),QColor(0,0,0,145));
            }
            {
                QPainter paint(&image);
                paint.setRenderHint(QPainter::SmoothPixmapTransform);
                paint.setRenderHint(QPainter::Antialiasing);
                for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
                    paint.setOpacity(.11);
                    paint.drawImage(QRect(QPoint(pad+dx+1,pad+dy+2),glyph),shadow);
                }
                paint.setOpacity(.64);
                paint.drawImage(QRect(QPoint(pad,pad),glyph),original);
                if(count>1){
                    paint.setOpacity(1.);
                    paint.setRenderHint(QPainter::TextAntialiasing);
                    const QRectF pill(size_.width()-badgeWidth-2,2,badgeWidth,badge);
                    paint.setPen(QPen(QColor(255,255,255,240),ratio));
                    paint.setBrush(QColor(32,105,203,248));
                    paint.drawRoundedRect(pill,badge/2.,badge/2.);
                    QFont f(QStringLiteral("Segoe UI"));f.setWeight(QFont::DemiBold);f.setPixelSize(qRound(11*ratio));
                    paint.setFont(f);paint.setPen(Qt::white);
                    paint.drawText(pill,Qt::AlignCenter|Qt::TextSingleLine,QString::number(count));
                }
            }
            window_=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,
                className_,L"Desktop card drag image",WS_POPUP,0,0,size_.width(),size_.height(),
                nullptr,nullptr,GetModuleHandleW(nullptr),this);
            if(!window_||!owns()){end();return false;}
            HDC screen=GetDC(nullptr),memory=screen?CreateCompatibleDC(screen):nullptr;
            BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth=size_.width();info.bmiHeader.biHeight=-size_.height();
            info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
            void *pixels=nullptr;
            HBITMAP bitmap=screen?CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0):nullptr;
            HGDIOBJ prior=memory&&bitmap?SelectObject(memory,bitmap):nullptr;
            bool ok=false;
            if(prior&&prior!=HGDI_ERROR&&pixels){
                for(int y=0;y<size_.height();++y)
                    std::memcpy(static_cast<uchar*>(pixels)+y*size_.width()*4,image.constScanLine(y),size_.width()*4);
                POINT location{cursor.x-hotspot_.x(),cursor.y-hotspot_.y()},source{};
                SIZE size{size_.width(),size_.height()};
                BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
                ok=UpdateLayeredWindow(window_,screen,&location,&size,memory,&source,0,&blend,ULW_ALPHA)!=FALSE;
            }
            if(prior&&prior!=HGDI_ERROR)SelectObject(memory,prior);
            if(bitmap)DeleteObject(bitmap);
            if(memory)DeleteDC(memory);
            if(screen)ReleaseDC(nullptr,screen);
            if(!ok||!SetWindowPos(window_,HWND_TOPMOST,cursor.x-hotspot_.x(),cursor.y-hotspot_.y(),0,0,
                SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_SHOWWINDOW)){
                end();return false;
            }
            active_=this;
            announced_=true;
            std::printf("DRAG_VISUAL_BEGIN=PASS HWND=%p SIZE=%d,%d GHOST_ONLY_TOPMOST=YES\n",
                        static_cast<void*>(window_),size_.width(),size_.height());
            return visible();
        }catch(...){end();return false;}
    }

    bool move(POINT cursor) noexcept {
        return owns()&&SetWindowPos(window_,HWND_TOPMOST,cursor.x-hotspot_.x(),cursor.y-hotspot_.y(),0,0,
            SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER)!=FALSE;
    }

    void end() noexcept {
        const bool log=announced_;
        announced_=false;
        if(active_==this)active_=nullptr;
        const HWND old=window_;
        if(owns()) {
            ShowWindow(old,SW_HIDE);
            DestroyWindow(old);
        }
        window_=nullptr;
        if(log)std::puts("DRAG_VISUAL_END=PASS");
    }

    bool visible() const noexcept {
        return owns()&&IsWindowVisible(window_)&&(GetWindowLongPtrW(window_,GWL_STYLE)&WS_VISIBLE)!=0;
    }
    HWND hwnd() const noexcept {return window_;}

private:
    inline static constexpr const wchar_t *className_=L"CourseDesktopCardDragVisual";
    inline static DragVisual *active_=nullptr;
    HWND window_=nullptr;
    DWORD thread_=0;
    QSize size_;
    QPoint hotspot_;
    bool announced_=false;

    bool owns() const noexcept {
        DWORD process=0;
        const DWORD thread=window_?GetWindowThreadProcessId(window_,&process):0;
        return window_&&IsWindow(window_)&&thread==thread_&&thread==GetCurrentThreadId()&&
            process==GetCurrentProcessId()&&GetParent(window_)==nullptr&&GetWindow(window_,GW_OWNER)==nullptr&&
            GetWindowLongPtrW(window_,GWLP_USERDATA)==reinterpret_cast<LONG_PTR>(this);
    }
    static bool registerClass() noexcept {
        WNDCLASSEXW wc{};wc.cbSize=sizeof wc;wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpfnWndProc=&dispatch;wc.lpszClassName=className_;
        if(RegisterClassExW(&wc))return true;
        if(GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
        WNDCLASSEXW existing{};existing.cbSize=sizeof existing;
        return GetClassInfoExW(wc.hInstance,className_,&existing)&&existing.lpfnWndProc==wc.lpfnWndProc;
    }
    static LRESULT CALLBACK dispatch(HWND w,UINT msg,WPARAM wp,LPARAM lp) noexcept {
        auto *self=reinterpret_cast<DragVisual*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            const auto *create=reinterpret_cast<const CREATESTRUCTW*>(lp);
            self=static_cast<DragVisual*>(create->lpCreateParams);
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        switch(msg) {
        case WM_NCHITTEST:return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT paint{};BeginPaint(w,&paint);EndPaint(w,&paint);return 0;}
        case WM_NCDESTROY:
            SetWindowLongPtrW(w,GWLP_USERDATA,0);
            if(self&&self->window_==w)self->window_=nullptr;
            return DefWindowProcW(w,msg,wp,lp);
        default:return DefWindowProcW(w,msg,wp,lp);
        }
    }
};
