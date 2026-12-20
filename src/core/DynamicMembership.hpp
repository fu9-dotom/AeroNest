#pragma once

#include "CardIdentity.h"
#include <unordered_map>
#ifdef near
#undef near
#endif
// Reuse the staged v3 domain's public protocol types, not the older standalone
// Membership.hpp beside this file. The two legacy headers define the same names.
#include "Membership.hpp"

namespace card_membership::dynamic {
using card_identity::Id;
using card_identity::Owner;
using card_membership::Outcome;
using card_membership::Point;
using card_membership::Positions;
using card_membership::Readback;
using card_membership::Ticket;

struct Snapshot {
    std::map<Id,std::vector<std::string>> rows; // includes a row for every empty card
    Positions positions;
    std::uint64_t revision = 0;

    void swap(Snapshot& other) noexcept {
        rows.swap(other.rows);
        positions.swap(other.positions);
        std::swap(revision,other.revision);
    }
};

inline bool operator==(const Snapshot& a,const Snapshot& b) {
    return a.rows == b.rows && a.positions == b.positions && a.revision == b.revision;
}

namespace detail {
inline bool validPoint(Point p) noexcept {
    return p.x >= -Coord && p.x <= Coord && p.y >= -Coord && p.y <= Coord;
}
// Native inventory supplies canonical IDs; no path/shortcut normalization here.
inline bool validItem(const std::string& id) noexcept {
    return id.size() <= MaxIdBytes && id.find('\0') == id.npos &&
           ((id.size() > 5 && id.rfind("file:",0) == 0) ||
            (id.size() > 6 && id.rfind("shell:",0) == 0));
}
inline bool agrees(Point wanted,Point actual,Point spacing) noexcept {
    if (spacing.x < 0 || spacing.y < 0 || spacing.x > Coord || spacing.y > Coord ||
        (spacing.x == 0) != (spacing.y == 0)) return false;
    if (actual == wanted) return true;
    if (spacing.x == 0) return false;
    const auto within = [](int a,int b,int pitch) {
        const auto delta = std::int64_t(a) - b;
        const int tolerance = pitch / 2 + 1;
        return delta >= -tolerance && delta <= tolerance;
    };
    return within(wanted.x,actual.x,spacing.x) && within(wanted.y,actual.y,spacing.y);
}
} // namespace detail

inline bool validSnapshot(const Snapshot& value) {
    if (value.rows.size() > card_identity::MaxCards) return false;
    std::set<std::string_view> members;
    for (const auto& row : value.rows) {
        if (!card_identity::validId(row.first)) return false;
        for (const auto& item : row.second)
            if (!detail::validItem(item) || !members.insert(item).second) return false;
    }
    return std::all_of(value.positions.begin(),value.positions.end(),[](const auto& entry) {
        return detail::validItem(entry.first) && detail::validPoint(entry.second);
    });
}

class Store {
    struct Pending {
        Ticket ticket;
        std::string item;
        Id source;
        Point requested, accepted;
    };
    const std::uint64_t session_;
    std::uint64_t serial_ = 0;
    Snapshot state_;
    // Views into immutable row storage: a snapshot and its index are swapped
    // together, only after the durable commit. Avoid quadratic multi-selects.
    using Owners=std::unordered_map<std::string_view,const Id*>;
    Owners owners_;
    static Owners indexRows(const Snapshot& s) {
        Owners index;
        for (const auto& row:s.rows)
            for (const auto& key:row.second) index.emplace(key,&row.first);
        return index;
    }
    std::set<std::string> live_;
    std::optional<Pending> pending_;
    bool publishing_ = false;

    static void remove(std::vector<std::string>& row,const std::string& item) {
        row.erase(std::find(row.begin(),row.end(),item)); // callers have checked ownership
    }
    template<class Save> Outcome publish(Snapshot next,Save&& save) {
        if (state_.revision == std::numeric_limits<std::uint64_t>::max() || !validSnapshot(next))
            return Invalid;
        auto owners=indexRows(next);
        next.revision = state_.revision + 1;
        struct PublishingGuard { bool& flag; ~PublishingGuard() { flag = false; } } guard{publishing_};
        publishing_ = true;
        try {
            if (!std::forward<Save>(save)(std::as_const(next))) return SaveFailed;
        } catch (...) {
            return SaveFailed;
        }
        state_.swap(next);
        owners_.swap(owners);
        return Changed;
    }

public:
    Store(std::uint64_t session,Snapshot initial,std::set<std::string> live)
        : session_(session),state_(std::move(initial)),live_(std::move(live)) {
        if (!session_ || !validSnapshot(state_) ||
            !std::all_of(live_.begin(),live_.end(),detail::validItem))
            throw std::invalid_argument("invalid inventory, membership, placement or session");
        owners_=indexRows(state_);
    }
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    const Snapshot& state() const noexcept { return state_; }
    Owner owner(const std::string& item) const {
        const auto it=owners_.find(item);
        return it==owners_.end()?Owner{}:Owner{*it->second};
    }

    template<class Save> Outcome addEmptyCard(std::uint64_t revision,const Id& card,Save&& save) {
        if (publishing_ || pending_) return Busy;
        if (revision != state_.revision) return Stale;
        if (!card_identity::validNewId(card) || state_.rows.count(card) ||
            state_.rows.size() >= card_identity::MaxCards) return Invalid;
        auto next = state_;
        next.rows.emplace(card,std::vector<std::string>{});
        return publish(std::move(next),std::forward<Save>(save));
    }

    template<class Save> Outcome removeEmptyCard(std::uint64_t revision,const Id& card,Save&& save) {
        if (publishing_ || pending_) return Busy;
        if (revision != state_.revision) return Stale;
        const auto found=state_.rows.find(card);
        if (!card_identity::validId(card) || found==state_.rows.end() ||
            !found->second.empty() || state_.rows.size()<=1) return Invalid;
        auto next=state_;
        next.rows.erase(card); // keep all verified native positions
        return publish(std::move(next),std::forward<Save>(save));
    }

    // Desktop origin: call only after the native adapter has verified visibility.
    template<class Save> Outcome acceptIn(std::uint64_t revision,const std::string& item,
                                            Owner from,const Id& to,Save&& save) {
        if (publishing_ || pending_) return Busy;
        if (revision != state_.revision) return Stale;
        if (!state_.rows.count(to) || (from && !state_.rows.count(*from)) || !live_.count(item)) return Invalid;
        const auto current = owner(item);
        if (current == to) return NoChange;
        if (current != from) return Stale;
        auto next = state_;
        if (current) remove(next.rows.at(*current),item);
        next.rows.at(to).push_back(item);
        return publish(std::move(next),std::forward<Save>(save));
    }

    std::optional<Ticket> beginDrop(std::uint64_t revision,const std::string& item,
                                    const Id& from,Point desired,bool& dispatch) {
        dispatch = false;
        if (publishing_ || revision != state_.revision || revision == std::numeric_limits<std::uint64_t>::max() ||
            !detail::validPoint(desired) || !live_.count(item) || owner(item) != from) return {};
        if (pending_) {
            if (pending_->item == item && pending_->source == from && pending_->requested == desired)
                return pending_->ticket;
            return {};
        }
        if (serial_ == std::numeric_limits<std::uint64_t>::max()) return {};
        pending_.emplace(Pending{{session_,serial_+1},item,from,desired,desired});
        ++serial_;
        dispatch = true;
        return pending_->ticket;
    }

    // Caller validates the matching native view, original request and token.
    bool acceptVerifiedNativePoint(Ticket ticket,Point accepted) {
        if (publishing_ || !pending_ || ticket != pending_->ticket || !detail::validPoint(accepted)) return false;
        pending_->accepted = accepted;
        return true;
    }

    template<class Save> Outcome finish(Ticket ticket,const Readback& readback,Save&& save) {
        if (publishing_) return Busy;
        if (!pending_ || ticket != pending_->ticket) return Stale;
        if (readback.id != pending_->item) return Invalid;
        if (readback.kind == Readback::Kind::OriginalStateVerified) {
            pending_.reset();
            return UnchangedFailure;
        }
        if (readback.kind != Readback::Kind::Placed) return NeedsReconcile;
        if (!detail::validPoint(readback.nativePoint)) return Invalid;
        if (!detail::agrees(pending_->accepted,readback.nativePoint,readback.snapSpacing)) return NeedsReconcile;
        auto next = state_;
        remove(next.rows.at(pending_->source),readback.id);
        next.positions[readback.id] = readback.nativePoint;
        if (publish(std::move(next),std::forward<Save>(save)) != Changed) return NeedsReconcile;
        pending_.reset();
        return Changed;
    }

    template<class Save> Outcome orderOnce(std::uint64_t revision,const Id& card,
                                           const std::vector<std::string>& order,Save&& save) {
        if (publishing_ || pending_) return Busy;
        if (revision!=state_.revision) return Stale;
        const auto it=state_.rows.find(card);
        if (it==state_.rows.end() || order.size()!=it->second.size()) return Invalid;
        if (order==it->second) return NoChange;
        const std::set<std::string> proposed(order.begin(),order.end());
        if (proposed.size()!=order.size() || !std::all_of(it->second.begin(),it->second.end(),
            [&](const auto& id){return proposed.count(id)!=0;})) return Invalid;
        auto next=state_;next.rows.at(card)=order;
        return publish(std::move(next),std::forward<Save>(save));
    }

    template<class Save> Outcome reorder(std::uint64_t revision,const Id& card,
                                          const std::string& item,int destination,Save&& save) {
        if (publishing_ || pending_) return Busy;
        if (revision != state_.revision) return Stale;
        if (!live_.count(item) || owner(item) != card) return Invalid;
        const auto& current = state_.rows.at(card);
        const int index = std::clamp(destination,0,static_cast<int>(current.size())-1);
        if (current[static_cast<std::size_t>(index)] == item) return NoChange;
        auto next = state_;
        auto& row = next.rows.at(card);
        remove(row,item);
        row.insert(row.begin()+index,item);
        return publish(std::move(next),std::forward<Save>(save));
    }
};
} // namespace card_membership::dynamic
