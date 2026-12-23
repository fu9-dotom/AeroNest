#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <d2d1effects.h>
#include <DispatcherQueue.h>
#include <windows.graphics.effects.interop.h>
#include <windows.ui.composition.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Composition.Desktop.h>

#include "Frost.hpp"
#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QScopedValueRollback>
#include <QTimer>
#include <QWidget>

namespace studio::glass {
namespace {
namespace comp = winrt::Windows::UI::Composition;
namespace gfx = winrt::Windows::Graphics::Effects;
namespace abi = ABI::Windows::Graphics::Effects;
namespace wf = winrt::Windows::Foundation;
namespace sys = winrt::Windows::System;
using Interop = ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop;
using Vector = wf::Numerics::float2;

bool permitsGlass() {
    BOOL composing = FALSE;
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof(contrast);
    if (FAILED(DwmIsCompositionEnabled(&composing)) || !composing ||
        !SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) ||
        (contrast.dwFlags & HCF_HIGHCONTRASTON)) return false;
    DWORD value = 1, bytes = sizeof(value);
    const auto read = RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &value, &bytes);
    return read == ERROR_FILE_NOT_FOUND || (read == ERROR_SUCCESS && value != 0);
}

// The system compositor accepts an IGraphicsEffect graph. Expose just two
// single-input D2D primitives; no Win2D redistributable or capture API.
struct Filter : winrt::implements<Filter, gfx::IGraphicsEffect,
                                        gfx::IGraphicsEffectSource, abi::IGraphicsEffectD2D1Interop> {
    Filter(gfx::IGraphicsEffectSource input, bool blur, float amount)
        : source(std::move(input)), gaussian(blur), strength(amount) {}
    winrt::hstring Name() const { return label; }
    void Name(winrt::hstring const& name) { label = name; }

    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override {
        if (!id) return E_POINTER;
        *id = gaussian ? CLSID_D2D1GaussianBlur : CLSID_D2D1Saturation;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR name, UINT* index,
                         abi::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override {
        if (!name || !index || !mapping) return E_POINTER;
        if (_wcsicmp(name, gaussian ? L"BlurAmount" : L"Saturation")) return E_INVALIDARG;
        *index = 0;
        *mapping = abi::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override {
        if (!count) return E_POINTER;
        *count = gaussian ? 3u : 1u;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetProperty(UINT index,
                        ABI::Windows::Foundation::IPropertyValue** value) noexcept override {
        if (!value) return E_POINTER;
        *value = nullptr;
        if (index >= (gaussian ? 3u : 1u)) return E_INVALIDARG;
        try {
            auto property = index == 0 ? wf::PropertyValue::CreateSingle(strength) :
                wf::PropertyValue::CreateUInt32(index == 1 ?
                    UINT32(D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED) : UINT32(D2D1_BORDER_MODE_HARD));
            *value = reinterpret_cast<ABI::Windows::Foundation::IPropertyValue*>(
                winrt::detach_abi(property.as<wf::IPropertyValue>()));
            return S_OK;
        } catch (...) { return winrt::to_hresult(); }
    }
    HRESULT STDMETHODCALLTYPE GetSource(UINT index, abi::IGraphicsEffectSource** result) noexcept override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (index) return E_INVALIDARG;
        *result = reinterpret_cast<abi::IGraphicsEffectSource*>(winrt::get_abi(source));
        (*result)->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override {
        if (!count) return E_POINTER;
        *count = 1;
        return S_OK;
    }
private:
    gfx::IGraphicsEffectSource source;
    bool gaussian;
    float strength;
    winrt::hstring label;
};

// The Qt GUI thread already runs a message pump. Share the dispatcher and
// compiled effect across windows; never create a second event loop.
struct Engine final : QObject {
    sys::DispatcherQueueController queue{nullptr};
    comp::Compositor compositor{nullptr};
    comp::CompositionEffectFactory factory{nullptr};
    explicit Engine(QObject* parent) : QObject(parent) {
        if (!sys::DispatcherQueue::GetForCurrentThread()) {
            DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE};
            winrt::check_hresult(CreateDispatcherQueueController(options,
                reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
        }
        compositor = comp::Compositor();
        auto blur = winrt::make<Filter>(comp::CompositionEffectSourceParameter(L"scene"), true, blurPixels);
        auto vibrance = winrt::make<Filter>(blur.as<gfx::IGraphicsEffectSource>(), false, saturation);
        factory = compositor.CreateEffectFactory(vibrance);
    }
    ~Engine() override {
        factory = nullptr;
        compositor = nullptr;
        if (queue) {
            try { queue.ShutdownQueueAsync(); } catch (...) {}
        }
    }
    static Engine& instance() {
        static QPointer<Engine> shared;
        if (!shared) shared = new Engine(qApp);
        return *shared;
    }
};

LRESULT CALLBACK backgroundProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, w, l);
}

struct Surface {
    HWND hwnd = nullptr;
    Surface() {
        static constexpr auto name = L"AeroNest.Frost.Surface";
        WNDCLASSW wc{};
        wc.lpfnWndProc = backgroundProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = name;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            winrt::throw_last_error();
        hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT |
                               WS_EX_NOREDIRECTIONBITMAP, name, L"", WS_POPUP,
                               0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd) winrt::throw_last_error();
    }
    ~Surface() { if (hwnd) DestroyWindow(hwnd); }
};
} // namespace

// Qt's layered backing store is independent from the GPU surface below it.
// There is no parent/owner link and no promotion of the foreground HWND.
// A zero-inset rectangular host would leak blur outside the pill, so both
// the compositor clip and its input region follow the actual paint outline.
struct Backdrop::Plane {
    Surface surface;
    comp::Desktop::DesktopWindowTarget target{nullptr};
    comp::SpriteVisual sprite{nullptr};
    comp::CompositionRoundedRectangleGeometry mask{nullptr};
    QRectF previous;
    qreal rounding = 0;

    Plane() {
        const BOOL yes = TRUE;
        const DWORD border = DWMWA_COLOR_NONE, square = DWMWCP_DONOTROUND;
        auto hwnd = surface.hwnd;
        winrt::check_hresult(DwmSetWindowAttribute(hwnd, DWMWA_USE_HOSTBACKDROPBRUSH, &yes, sizeof(yes)));
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &square, sizeof(square));
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
        auto& engine = Engine::instance();
        auto& compositor = engine.compositor;
        winrt::check_hresult(compositor.as<Interop>()->CreateDesktopWindowTarget(hwnd, TRUE,
            reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(
                winrt::put_abi(target))));
        auto brush = engine.factory.CreateBrush();
        brush.SetSourceParameter(L"scene", compositor.CreateHostBackdropBrush());
        mask = compositor.CreateRoundedRectangleGeometry();
        sprite = compositor.CreateSpriteVisual();
        sprite.Brush(brush);
        sprite.Clip(compositor.CreateGeometricClip(mask));
        target.Root(sprite);

    }
    bool ready() {
        if (primed) return true;
        auto& factory = Engine::instance().factory;
        const auto status = factory.LoadStatus();
        if (status == comp::CompositionEffectFactoryLoadStatus::Pending) return false;
        if (status != comp::CompositionEffectFactoryLoadStatus::Success) {
            winrt::check_hresult(factory.ExtendedError());
            winrt::throw_hresult(E_FAIL);
        }
        return primed = true;
    }
    bool primed = false;
    ~Plane() {
        try { if (target) { target.Root(nullptr); target.Close(); } } catch (...) {}
    }
    void place(HWND front, const RECT& bounds, const Shape& outline, const QSize& logical) {
        const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        const qreal sx = qreal(width) / logical.width(), sy = qreal(height) / logical.height();
        const auto& r = outline.box;
        const QRectF frame(r.x()*sx, r.y()*sy, r.width()*sx, r.height()*sy);
        const auto radius = outline.radius * qMin(sx,sy);
        const HWND back = surface.hwnd;
        if (frame != previous || radius != rounding) {
            const auto inner = frame.adjusted(.5,.5,-.5,-.5);
            const auto cr = qMax(0., qMin(radius-.5, qMin(inner.width(),inner.height())/2.));
            const Vector size{float(qMax(1.,inner.width())), float(qMax(1.,inner.height()))};
            mask.Size(size);
            mask.CornerRadius({float(cr),float(cr)});
            sprite.Offset({float(inner.x()),float(inner.y()),0.f});
            sprite.Size(size);
            const auto diameter = qMax(1, qRound(2*radius));
            HRGN region = CreateRoundRectRgn(qFloor(frame.left()), qFloor(frame.top()),
                qCeil(frame.right())+1, qCeil(frame.bottom())+1, diameter, diameter);
            if (!region) winrt::throw_last_error();
            if (!SetWindowRgn(back, region, FALSE)) {
                DeleteObject(region);
                winrt::throw_hresult(E_FAIL);
            }
            previous = frame;
            rounding = radius;
        }
        RECT old{};
        UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
        // A new blur surface starts in the regular band. Inserting it behind
        // the last topmost window does not by itself promote it, even if the
        // two happen to be adjacent. The next ordinary window can then split
        // the pair. Match the foreground's band before anchoring our own
        // non-activating surface; never reorder the foreground or other apps.
        const auto band=[](HWND h){return (GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;};
        const bool floating=band(front);
        if(floating!=band(back)){
            if(!SetWindowPos(back,floating?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
                             flags|SWP_NOSIZE|SWP_NOMOVE))winrt::throw_last_error();
        }
        if (GetWindowRect(back,&old) && EqualRect(&old,&bounds)) flags |= SWP_NOMOVE | SWP_NOSIZE;
        if (GetWindow(front,GW_HWNDNEXT)==back) flags |= SWP_NOZORDER;
        if (!IsWindowVisible(back)) flags |= SWP_SHOWWINDOW;
        constexpr UINT idle = SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_SHOWWINDOW;
        if ((flags & idle) == (SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER)) return;
        if (!SetWindowPos(back,front,bounds.left,bounds.top,width,height,flags))
            winrt::throw_last_error();
    }
};

Backdrop::Backdrop(QWidget& window, Outline outline)
    : window_(window), outline_(std::move(outline)), native_(QGuiApplication::platformName()==u"windows") {
    // Offscreen paint devices receive the translucent foreground layer alone.
    if (native_) window_.installEventFilter(this);
}
Backdrop::~Backdrop() {
    window_.removeEventFilter(this);
    changing_ = true;
    discard();
}

void Backdrop::conceal() {
    if (plane_ && showing_) ShowWindow(plane_->surface.hwnd, SW_HIDE);
    showing_ = false;
}
void Backdrop::discard() {
    conceal();
    plane_.reset();
    pendingChecks_ = 0;
    failed_ = false;
}
void Backdrop::refresh() {
    if (!native_ || changing_) return;
    QScopedValueRollback<bool> guard(changing_, true);
    const auto front = reinterpret_cast<HWND>(window_.internalWinId());
    RECT rect{};
    if (!front || !window_.isVisible() || window_.isMinimized() || !IsWindowVisible(front) ||
        IsIconic(front) || window_.size().isEmpty() || !GetWindowRect(front, &rect) || IsRectEmpty(&rect)) {
        conceal();
        return;
    }
    const Shape shape = outline_();
    if (shape.box.isEmpty()) { conceal(); return; }
    if (failed_) return;
    const bool wasShowing = showing_;
    try {
        if (!plane_) {
            if (!permitsGlass()) { failed_ = true; return; }
            plane_ = std::make_unique<Plane>();
        }
        // Compilation is asynchronous on first use. Keep a readable solid
        // foreground while pending; never block startup or spin a timer at rest.
        if (!plane_->ready()) {
            if (checking_) return;
            if (pendingChecks_ >= 8) winrt::throw_hresult(E_PENDING);
            checking_ = true;
            QTimer::singleShot(16 << pendingChecks_++, this, [this] {
                checking_ = false;
                refresh();
            });
            return;
        }
        plane_->place(front,rect,shape,window_.size());
        showing_ = true;
    } catch (winrt::hresult_error const& problem) {
        qWarning("AeroNest: backdrop unavailable (0x%08X)", unsigned(problem.code().value));
        discard();
        failed_ = true;
    } catch (...) {
        // No half-transparent, unblurred UI over the user's text on failure.
        discard();
        failed_ = true;
    }
    if (wasShowing != showing_) window_.update();
}
void Backdrop::nativeMessage(void* message) {
    if (!native_ || changing_ || !message) return;
    const auto& msg = *static_cast<MSG*>(message);
    switch (msg.message) {
    case WM_WINDOWPOSCHANGED:
        if (reinterpret_cast<const WINDOWPOS*>(msg.lParam)->flags & SWP_HIDEWINDOW) conceal();
        else refresh();
        break;
    case WM_SHOWWINDOW:
        if (!msg.wParam) conceal();
        break;
    case WM_SETTINGCHANGE:
        // Do not rebuild surfaces for unrelated notifications.
        if (permitsGlass() == bool(plane_)) break;
        [[fallthrough]];
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_DISPLAYCHANGE:
        // Rebuild only after Qt has processed the display notification.
        discard();
        window_.update();
        QTimer::singleShot(0, this, [this] { refresh(); });
        break;
    case WM_NCDESTROY: discard(); break;
    }
}
bool Backdrop::eventFilter(QObject* object, QEvent* event) {
    if (object == &window_ && !changing_) {
        switch (event->type()) {
        case QEvent::Show:
            QTimer::singleShot(0, this, [this] { refresh(); });
            break;
        case QEvent::Hide: conceal(); break;
        case QEvent::Resize:
        case QEvent::Move:
        case QEvent::DevicePixelRatioChange:
        case QEvent::WindowStateChange: refresh(); break;
        default: break;
        }
    }
    return false;
}
} // namespace studio::glass
