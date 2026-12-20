#pragma once
#include <windows.h>
#include <shlobj.h>
#include <map>
#include <vector>

// Owner-thread only. A lookup is an optional hint, never an identity receipt.
// Use the folder's canonical comparison, not the display text or a link's
// destination. If ordering fails, two rows alias, or a query misses, retain
// the original checked scan. Clients must recheck the returned candidate.
namespace native_v3 {
template<class Value>
class CanonicalLookup {
    using Bytes=std::vector<BYTE>;
    struct CannotCompare {};
    struct Less {
        using is_transparent=void;
        IShellFolder* folder=nullptr;
        static PCUIDLIST_RELATIVE id(const Bytes& b) {
            return reinterpret_cast<PCUIDLIST_RELATIVE>(b.data());
        }
        static PCUIDLIST_RELATIVE id(PCUIDLIST_RELATIVE p) {return p;}
        template<class A,class B>
        bool operator()(const A& a,const B& b)const {
            const auto hr=folder->CompareIDs(SHCIDS_CANONICALONLY,id(a),id(b));
            if(FAILED(hr))throw CannotCompare{};
            return short(HRESULT_CODE(hr))<0;
        }
    };
    std::map<Bytes,Value,Less> index_;
public:
    explicit CanonicalLookup(IShellFolder* folder):index_(Less{folder}){}
    static constexpr size_t threshold=64;
    bool insert(const Bytes& id,const Value& value)noexcept {
        try{
            if(!id.empty()&&index_.emplace(id,value).second)return true;
        }catch(...){}
        clear();
        return false;
    }
    void clear()noexcept {index_.clear();}
    const Value* hint(PCUIDLIST_RELATIVE id)const noexcept {
        if(!id||index_.empty())return nullptr;
        try{
            const auto found=index_.find(id);
            if(found!=index_.end())return &found->second;
        }catch(...){}
        return nullptr;
    }
};
} // namespace native_v3
