#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <process.h>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>

// Shell parsing and execution may synchronously enter slow Shell extensions.
// One bounded, independent STA worker owns all such calls. No GUI object,
// window pointer, PIDL or COM interface is transferred between apartments.
namespace async_shell {
enum class RequestStatus { Queued, Duplicate, Full, Closed, Invalid, WorkerStartFailed };
enum class Stage { ComReady, ComFailed, ParseBegin, ParseEnd, ExecuteBegin, ExecuteEnd, Cancelled, Exception };
struct Event { Stage stage; std::uint64_t id=0; HRESULT hr=S_OK; DWORD error=0; };
struct ExecutionResult { bool ok=false; DWORD error=0; };

inline const char* stageName(Stage stage) noexcept {
    switch(stage){
    case Stage::ComReady:return "COM_READY";case Stage::ComFailed:return "COM_FAILED";
    case Stage::ParseBegin:return "PARSE_BEGIN";case Stage::ParseEnd:return "PARSE_END";
    case Stage::ExecuteBegin:return "EXECUTE_BEGIN";case Stage::ExecuteEnd:return "EXECUTE_END";
    case Stage::Cancelled:return "CANCELLED";default:return "EXCEPTION";
    }
}
inline const char* statusName(RequestStatus status) noexcept {
    switch(status){
    case RequestStatus::Queued:return "QUEUED";case RequestStatus::Duplicate:return "DUPLICATE";
    case RequestStatus::Full:return "FULL";case RequestStatus::Closed:return "CLOSED";
    case RequestStatus::Invalid:return "INVALID";default:return "WORKER_START_FAILED";
    }
}
inline void log(const Event& event) noexcept {
    // Deliberately omit target strings: a stage ID is enough to correlate work.
    std::fprintf(stderr,"ASYNC_SHELL_STAGE=%s ID=%llu HRESULT=0x%08lX WIN32=%lu\n",
        stageName(event.stage),static_cast<unsigned long long>(event.id),
        static_cast<unsigned long>(event.hr),static_cast<unsigned long>(event.error));
}

// STA API boundary. Production uses the defaults below; callbacks must not
// reference GUI objects.
struct Hooks {
    std::function<HRESULT()> initialize;
    std::function<void()> uninitialize;
    std::function<HRESULT(const std::wstring&,PIDLIST_ABSOLUTE&)> parse;
    std::function<ExecutionResult(PIDLIST_ABSOLUTE)> execute;
    std::function<void(PIDLIST_ABSOLUTE)> free;
    // A successful scheduler must run the callback asynchronously exactly once.
    std::function<bool(std::function<void()>)> start;
    std::function<void(const Event&)> observe;
};
inline unsigned __stdcall threadEntry(void* raw) noexcept {
    std::unique_ptr<std::function<void()>> work(static_cast<std::function<void()>*>(raw));
    try{(*work)();}catch(...){}
    return 0;
}
inline Hooks defaultHooks() {
    Hooks hooks;
    hooks.initialize=[]{return CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);};
    hooks.uninitialize=[]{CoUninitialize();};
    hooks.parse=[](const std::wstring& target,PIDLIST_ABSOLUTE& pidl){
        return SHParseDisplayName(target.c_str(),nullptr,&pidl,0,nullptr);
    };
    hooks.execute=[](PIDLIST_ABSOLUTE pidl){
        SHELLEXECUTEINFOW info{};info.cbSize=sizeof(info);
        // Complete the asynchronous file-launch hand-off before freeing its
        // PIDL. URI/namespace handlers may ignore NOASYNC, so the worker also
        // keeps an STA message pump alive between jobs. This never waits for
        // the launched application's eventual exit.
        info.fMask=SEE_MASK_IDLIST|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
        info.lpIDList=pidl;info.nShow=SW_SHOWNORMAL;
        SetLastError(ERROR_SUCCESS);
        const bool ok=ShellExecuteExW(&info)!=FALSE;
        return ExecutionResult{ok,ok?ERROR_SUCCESS:GetLastError()};
    };
    hooks.free=[](PIDLIST_ABSOLUTE pidl){CoTaskMemFree(pidl);};
    hooks.start=[](std::function<void()> callback){
        auto work=std::make_unique<std::function<void()>>(std::move(callback));
        const auto raw=_beginthreadex(nullptr,0,&threadEntry,work.get(),0,nullptr);
        if(!raw)return false;
        work.release();
        CloseHandle(reinterpret_cast<HANDLE>(raw));
        return true;
    };
    hooks.observe=[](const Event& event){log(event);};
    return hooks;
}

class Launcher final {
    struct Job {std::uint64_t id;std::wstring target;};
    struct State {
        State(std::size_t bound,Hooks callbacks):capacity(bound),hooks(std::move(callbacks)){
            wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
            if(!wake)throw std::runtime_error("Shell worker wake event creation failed");
        }
        ~State(){if(wake)CloseHandle(wake);}
        const std::size_t capacity;
        const Hooks hooks;
        std::mutex mutex;
        HANDLE wake=nullptr;
        std::deque<Job> queue;
        std::unordered_set<std::wstring> pending;
        std::uint64_t nextId=0;
        bool started=false,closed=false;
    };
    std::shared_ptr<State> state_;
    static void publish(const std::shared_ptr<State>& state,Event event) noexcept {
        try{if(state->hooks.observe)state->hooks.observe(event);}catch(...){}
    }
    static bool closed(const std::shared_ptr<State>& state) {
        std::lock_guard<std::mutex> lock(state->mutex);return state->closed;
    }
    static bool pumpMessages() {
        MSG message{};
        // Keep one burst bounded, then revisit the queue/close predicate.
        // These are only this worker STA's messages, never GUI-thread input.
        for(unsigned n=0;n<64&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++n){
            if(message.message==WM_QUIT)return false;
            TranslateMessage(&message);DispatchMessageW(&message);
        }
        return true;
    }
    static void perform(const std::shared_ptr<State>& state,const Job& job) noexcept {
        PIDLIST_ABSOLUTE pidl=nullptr;
        try{
            publish(state,{Stage::ParseBegin,job.id});
            HRESULT parsed=state->hooks.parse(job.target,pidl);
            if(SUCCEEDED(parsed)&&!pidl)parsed=E_UNEXPECTED;
            publish(state,{Stage::ParseEnd,job.id,parsed});
            if(SUCCEEDED(parsed)){
                if(closed(state))publish(state,{Stage::Cancelled,job.id,HRESULT_FROM_WIN32(ERROR_CANCELLED),ERROR_CANCELLED});
                else{
                    publish(state,{Stage::ExecuteBegin,job.id});
                    const auto result=state->hooks.execute(pidl);
                    publish(state,{Stage::ExecuteEnd,job.id,result.ok?S_OK:E_FAIL,result.error});
                }
            }
        }catch(...){publish(state,{Stage::Exception,job.id,E_UNEXPECTED});}
        if(pidl){try{state->hooks.free(pidl);}catch(...){publish(state,{Stage::Exception,job.id,E_UNEXPECTED});}}
    }
    static void run(const std::shared_ptr<State>& state) noexcept {
        bool initialized=false;
        try{
            const auto result=state->hooks.initialize();
            initialized=SUCCEEDED(result);
            publish(state,{initialized?Stage::ComReady:Stage::ComFailed,0,result});
            if(initialized){
                for(;;){
                    Job job;
                    bool haveJob=false;
                    {
                        std::lock_guard<std::mutex> lock(state->mutex);
                        if(state->closed)break;
                        if(!state->queue.empty()){
                            job=std::move(state->queue.front());state->queue.pop_front();haveJob=true;
                        }
                    }
                    if(haveJob){
                        perform(state,job); // No queue mutex is held in Shell/COM.
                        std::lock_guard<std::mutex> lock(state->mutex);
                        state->pending.erase(job.target);
                    }
                    if(!pumpMessages())break;
                    if(!haveJob){
                        const auto wait=MsgWaitForMultipleObjectsEx(1,&state->wake,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                        if(wait==WAIT_FAILED){
                            publish(state,{Stage::Exception,0,HRESULT_FROM_WIN32(GetLastError()),GetLastError()});
                            break;
                        }
                    }
                }
            }
        }catch(...){publish(state,{Stage::Exception,0,E_UNEXPECTED});}
        if(initialized){try{state->hooks.uninitialize();}catch(...){publish(state,{Stage::Exception,0,E_UNEXPECTED});}}
        std::lock_guard<std::mutex> lock(state->mutex);
        state->closed=true;state->queue.clear();state->pending.clear();
    }
public:
    explicit Launcher(std::size_t capacity=8,Hooks hooks=defaultHooks())
        :state_(std::make_shared<State>(capacity>0&&capacity<=64?capacity:8,std::move(hooks))){}
    Launcher(const Launcher&)=delete;
    Launcher& operator=(const Launcher&)=delete;
    ~Launcher(){close();}

    RequestStatus request(std::wstring target) noexcept {
        if(target.empty()||target.size()>32768||target.find(L'\0')!=std::wstring::npos)return RequestStatus::Invalid;
        try{
            const auto state=state_;
            std::lock_guard<std::mutex> lock(state->mutex);
            if(state->closed)return RequestStatus::Closed;
            if(state->pending.count(target))return RequestStatus::Duplicate;
            // The bound includes the active operation, not just queued work.
            if(state->pending.size()>=state->capacity)return RequestStatus::Full;
            state->pending.insert(target);
            try{state->queue.push_back({++state->nextId,target});}
            catch(...){state->pending.erase(target);throw;}
            if(!state->started){
                state->started=true;
                bool started=false;
                try{started=state->hooks.start([state]{run(state);});}catch(...){}
                if(!started){
                    state->started=false;state->pending.erase(state->queue.back().target);state->queue.pop_back();
                    return RequestStatus::WorkerStartFailed;
                }
            }
            SetEvent(state->wake);
            return RequestStatus::Queued;
        }catch(...){return RequestStatus::WorkerStartFailed;}
    }
    void close() noexcept {
        try{
            const auto state=state_;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->closed=true;
                // Discard queued requests, but let the one active Shell call
                // unwind on its own STA. The GUI never joins or waits for it.
                for(const auto& job:state->queue)state->pending.erase(job.target);
                state->queue.clear();
            }
            SetEvent(state->wake);
        }catch(...){}
    }
};

inline RequestStatus request(std::wstring target) noexcept {
    try{
        // Even first-use allocation failure stays an ordinary rejected request,
        // not an exception escaping a GUI callback or a noexcept termination.
        static Launcher launcher;
        const auto status=launcher.request(std::move(target));
        std::fprintf(stderr,"ASYNC_SHELL_REQUEST=%s\n",statusName(status));
        return status;
    }catch(...){
        std::fputs("ASYNC_SHELL_REQUEST=WORKER_START_FAILED\n",stderr);
        return RequestStatus::WorkerStartFailed;
    }
}
} // namespace async_shell
