#pragma once

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj_core.h>
#include <shobjidl.h>
#include <atlbase.h>

#include <QStringList>

#include <cstring>
#include <cstdio>
#include <functional>
#include <new>
#include <utility>
#include <vector>

// The caller owns the HWND and initializes OLE, pumps messages, and detaches
// on the same UI thread before destroying the HWND or uninitializing OLE.
class NativeDropTargetRegistration final
{
public:
    // One callback per drop, in the order supplied by Explorer.
    using Callback = std::function<bool(const QStringList&)>;
    static constexpr size_t DropBytes = 64u*1024u*1024u;

    using Feedback = std::function<void(bool)>;
    NativeDropTargetRegistration() = default;
    NativeDropTargetRegistration(const NativeDropTargetRegistration&) = delete;
    NativeDropTargetRegistration& operator=(const NativeDropTargetRegistration&) = delete;
    ~NativeDropTargetRegistration() { detach(); }

    bool attach(HWND hwnd, Callback canAdd, Callback add, bool diagnostic=false, Feedback feedback={})
    {
        detach();
        if (!hwnd || !canAdd || !add
            || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId())
            return false;

        auto *target = new (std::nothrow) Target(std::move(canAdd), std::move(add), diagnostic, std::move(feedback));
        if (!target)
            return false;
        const HRESULT result = RegisterDragDrop(hwnd, target);
        if (FAILED(result)) {
            target->Release();
            return false;
        }
        hwnd_ = hwnd;
        target_ = target;
        return true;
    }

    void detach() noexcept
    {
        auto *target = std::exchange(target_, nullptr);
        const HWND hwnd = std::exchange(hwnd_, nullptr);
        if (!target)
            return;

        // Revoke can release OLE's reference; deactivate first to prevent any
        // late callback touching the card if revocation is no longer possible.
        target->deactivate();
        RevokeDragDrop(hwnd);
        target->Release();
    }

private:
    class Target final : public IDropTarget
    {
    public:
        Target(Callback canAdd, Callback add, bool diagnostic, Feedback feedback) noexcept
            : canAdd_(std::move(canAdd)), add_(std::move(add)), diagnostic_(diagnostic), feedback_(std::move(feedback)) {}

        void deactivate() noexcept
        {
            active_ = false;
            feedback_=nullptr;
            offeredPaths_.clear();
            canAdd_ = nullptr;
            add_ = nullptr;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
        {
            if (!out)
                return E_POINTER;
            *out = nullptr;
            if (!IsEqualIID(iid, IID_IUnknown) && !IsEqualIID(iid, IID_IDropTarget))
                return E_NOINTERFACE;
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return static_cast<ULONG>(InterlockedIncrement(&refs_));
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const LONG remaining = InterlockedDecrement(&refs_);
            if (remaining == 0)
                delete this;
            return static_cast<ULONG>(remaining);
        }

        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD, POINTL, DWORD *effect) override
        {
            const Hold alive(this);
            offeredPaths_.clear();
            highlight(false);
            if (!effect)
                return E_POINTER;
            const DWORD offered = referenceEffect(*effect);
            *effect = DROPEFFECT_NONE;
            if (!offered || !active_)
                return S_OK;

            try {
                auto paths = readPaths(data);
                const auto acceptable=canAccept(paths);
                if(diagnostic_)std::fprintf(stderr,"OLE_ENTER_PATHS=%d ACCEPTABLE=%d\n",int(paths.size()),int(acceptable));
                if (acceptable) {
                    offeredPaths_ = std::move(paths);
                    highlight(true);
                    *effect = offered;
                }
            } catch (...) {
                offeredPaths_.clear();
            }
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD *effect) override
        {
            const Hold alive(this);
            if (!effect)
                return E_POINTER;
            const DWORD offered = referenceEffect(*effect);
            *effect = DROPEFFECT_NONE;
            if (!offered || !active_ || offeredPaths_.isEmpty()){
                highlight(false);
                return S_OK;
            }

            try {
                // Keep DragOver O(1) for a large selection. Drop re-reads and
                // validates every item, even if Explorer replaced the data object.
                const auto paths = offeredPaths_;
                if (paths.size() > 1 || canAccept(paths))
                    *effect = offered;
            } catch (...) {
            }
            highlight(*effect!=DROPEFFECT_NONE);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DragLeave() override
        {
            const Hold alive(this);
            offeredPaths_.clear();
            highlight(false);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD, POINTL, DWORD *effect) override
        {
            const Hold alive(this);
            offeredPaths_.clear();
            highlight(false);
            if (!effect)
                return E_POINTER;
            const DWORD offered = referenceEffect(*effect);
            *effect = DROPEFFECT_NONE;
            if (!offered || !active_)
                return S_OK;

            try {
                const auto paths = readPaths(data);
                // Validate the actual drop payload again. A successful COPY or LINK
                // means only that the app accepted references for processing.
                const auto acceptable=canAccept(paths);
                if (acceptable) {
                    const auto add = add_;
                    if (add && add(paths))
                        *effect = offered;
                }
                if(diagnostic_)std::fprintf(stderr,"OLE_DROP_PATHS=%d ACCEPTABLE=%d QUEUED=%d\n",
                    int(paths.size()),int(acceptable),int(*effect!=DROPEFFECT_NONE));
            } catch (...) {
                // Don't propagate a C++ exception across the COM boundary.
            }
            return S_OK;
        }

    private:
        struct Hold {
            explicit Hold(Target *target) noexcept : p(target) { p->AddRef(); }
            ~Hold() { p->Release(); }
            Target *p;
        };

        struct Storage {
            STGMEDIUM medium{};
            bool acquired = false;
            ~Storage() { if (acquired) ReleaseStgMedium(&medium); }
        };

        struct LockedGlobal {
            explicit LockedGlobal(HGLOBAL handle) noexcept
                : handle(handle), bytes(static_cast<const unsigned char*>(GlobalLock(handle))) {}
            ~LockedGlobal() { if (bytes) GlobalUnlock(handle); }
            HGLOBAL handle;
            const unsigned char *bytes;
        };

        bool canAccept(const QStringList& paths)
        {
            if (!active_ || paths.isEmpty())
                return false;
            const auto validate = canAdd_;
            return validate && validate(paths) && active_;
        }

        // CF_HDROP is a bounded double-NUL-terminated list, not a single filename.
        // Check the complete allocation before handing it to shell32, including
        // per-path and total byte budgets. Do not accept a prefix.
        static UINT boundedCount(HGLOBAL block)
        {
            const size_t bytes = GlobalSize(block);
            if (bytes < sizeof(DROPFILES) || bytes > DropBytes)
                return 0;
            const LockedGlobal locked(block);
            if (!locked.bytes)
                return 0;
            DROPFILES header{};
            std::memcpy(&header, locked.bytes, sizeof header);
            const size_t offset = header.pFiles;
            const size_t unit = header.fWide ? sizeof(wchar_t) : 1;
            if (offset < sizeof header || offset > bytes || offset % unit != 0)
                return 0;
            const size_t units = (bytes - offset) / unit;
            const auto nul = [&](size_t pos) {
                const auto *p = locked.bytes + offset + pos * unit;
                return p[0] == 0 && (unit == 1 || p[1] == 0);
            };
            UINT count = 0;
            size_t first = 0;
            for (size_t i = 0; i + 1 < units; ++i) {
                if (i - first > 32767u)
                    return 0;
                if (!nul(i))
                    continue;
                if (i == first)
                    return 0;
                ++count;
                if (nul(i + 1))
                    return count;
                first = i + 1;
            }
            return 0;
        }

        static QStringList readFilePaths(IDataObject* data)
        {
            if (!data)
                return {};
            FORMATETC fmt{static_cast<CLIPFORMAT>(CF_HDROP), nullptr,
                          DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            Storage storage;
            if (FAILED(data->GetData(&fmt, &storage.medium)))
                return {};
            storage.acquired = true;
            if (storage.medium.tymed != TYMED_HGLOBAL || !storage.medium.hGlobal)
                return {};
            const UINT count = boundedCount(storage.medium.hGlobal);
            const auto drop = reinterpret_cast<HDROP>(storage.medium.hGlobal);
            if (!count || DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0) != count)
                return {};
            QStringList result;
            result.reserve(count);
            std::vector<wchar_t> path;
            for (UINT i = 0; i < count; ++i) {
                const UINT length = DragQueryFileW(drop, i, nullptr, 0);
                if (!length || length > 32767u)
                    return {};
                path.resize(length + 1);
                if (DragQueryFileW(drop, i, path.data(), length + 1) != length || path[length] != L'\0')
                    return {};
                result.push_back(QString::fromWCharArray(path.data(), length));
            }
            return result;
        }

        // A reference is never a move. Explorer may offer LINK only when
        // a selection includes a virtual desktop item (e.g. This PC).
        static DWORD referenceEffect(DWORD mask) noexcept
        {
            if (mask & DROPEFFECT_COPY) return DROPEFFECT_COPY;
            return mask & DROPEFFECT_LINK;
        }

        static QString shellName(IShellItem* item, SIGDN type)
        {
            CComHeapPtr<wchar_t> name;
            if (FAILED(item->GetDisplayName(type, &name)) || !name)
                return {};
            const size_t length = wcsnlen_s(name, 32768);
            return length && length < 32768 ? QString::fromWCharArray(name, int(length)) : QString{};
        }

        static QStringList readPaths(IDataObject* data)
        {
            if (!data) return {};
            auto paths = readFilePaths(data);
            static const auto shellIdList = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"Shell IDList Array"));
            FORMATETC shell{shellIdList, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            if (!shellIdList || data->QueryGetData(&shell) != S_OK)
                return paths;

            // Ctrl+A on the desktop can mix files with non-file objects. In
            // that case HDROP may be absent or contain just the file subset.
            CComPtr<IShellItemArray> selection;
            DWORD count = 0;
            if (FAILED(SHCreateShellItemArrayFromDataObject(data, IID_PPV_ARGS(&selection))) ||
                !selection || FAILED(selection->GetCount(&count)) || !count ||
                count > DropBytes / (2 * sizeof(wchar_t)))
                return {};
            if (paths.size() == qsizetype(count)) return paths;
            if (paths.size() > qsizetype(count)) return {};
            paths.clear();
            size_t used = sizeof(wchar_t);
            for (DWORD i = 0; i < count; ++i) {
                CComPtr<IShellItem> item;
                if (FAILED(selection->GetItemAt(i, &item)) || !item)
                    return {};
                // Use the same identity as Worker::enumerate. Never resolve a
                // .lnk to its target or split the batch by file extension.
                auto ref = shellName(item, SIGDN_FILESYSPATH);
                if (ref.isEmpty()) ref = shellName(item, SIGDN_DESKTOPABSOLUTEPARSING);
                used += (size_t(ref.size()) + 1) * sizeof(wchar_t);
                if (ref.isEmpty() || used > DropBytes) return {};
                paths.append(std::move(ref));
            }
            return paths;
        }

        volatile LONG refs_ = 1;
        bool active_ = true;
        Callback canAdd_;
        Callback add_;
        QStringList offeredPaths_;
        const bool diagnostic_;
        Feedback feedback_;
        bool highlighted_=false;
        void highlight(bool on) noexcept {
            if(highlighted_==on||!active_)return;
            highlighted_=on;
            // Feedback is advisory: never let paint scheduling affect OLE.
            try{if(feedback_)feedback_(on);}catch(...){}
        }
    };

    HWND hwnd_ = nullptr;
    Target *target_ = nullptr;
};

