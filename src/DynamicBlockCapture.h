#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace physics_pro::dynamic_blocks {
// Pack blocks may be drawn by a terrain path that never offers their faces
// for capture. Vanilla families always use the known path and skip this check.
inline bool packBlock(std::string_view id) {
    return id.find(':')!=id.npos && !id.starts_with("minecraft:");
}

// Tracks which pack block states have supplied a model in this world. The
// tick thread owns the ledger. Break events read only the published set.
class CaptureLedger {
    struct Entry {
        bool proven{};
        unsigned misses{};
        uint64_t until{};
    };
    std::map<uint64_t,Entry> entries;
    std::atomic<std::shared_ptr<std::set<uint64_t> const>> published;
public:
    static constexpr uint64_t firstDelay=220,longestDelay=1760;
    static constexpr unsigned reportAfter=3;

    void captured(uint64_t state) {
        auto& entry=entries[state];
        if(entry.proven) return;
        entry={true};
        auto const old=published.load();
        auto next=old?std::make_shared<std::set<uint64_t>>(*old):std::make_shared<std::set<uint64_t>>();
        next->insert(state);
        published.store(std::move(next));
    }
    // A selected column ended before every part had a usable model.
    // Returns true once per state, when it is worth telling the player.
    bool missed(uint64_t state,uint64_t tick) {
        auto& entry=entries[state];
        // A proven block was probably just out of view. Columns of the same
        // state that end during a delay belong to the attempt already counted.
        if(entry.proven || tick<entry.until) return false;
        entry.until=tick+std::min(firstDelay<<std::min(entry.misses,8u),longestDelay);
        return ++entry.misses==reportAfter;
    }
    bool proven(uint64_t state) const {
        auto const i=entries.find(state);
        return i!=entries.end() && i->second.proven;
    }
    // A model probe may use idle capacity, never the last slot of a
    // supported plant, door, sign or other already drawable block.
    bool needsModel(std::optional<uint64_t> state) const {
        return state && !proven(*state);
    }
    bool ready(uint64_t state,uint64_t tick) const {
        auto const i=entries.find(state);
        return i==entries.end() || i->second.proven || tick>=i->second.until;
    }
    size_t waiting() const {
        return size_t(std::count_if(entries.begin(),entries.end(),[](auto const& e){return !e.second.proven;}));
    }
    size_t supported() const {return entries.size()-waiting();}
    // Safe on any thread. Without a proven model there is no moving
    // replacement, so the ordinary break effect must remain available.
    bool ownsBreak(std::string_view id,uint64_t state) const {
        if(!packBlock(id)) return true;
        auto const known=published.load();
        return known && known->contains(state);
    }
    void clear() {entries.clear();published.store({});}
};

template<class Key>
inline bool preferBlock(bool trialA,double distanceA,Key const& keyA,
                        bool trialB,double distanceB,Key const& keyB) {
    if(distanceA!=distanceB)return distanceA<distanceB;
    if(trialA!=trialB)return !trialA;
    return keyA<keyB;
}

// Charge a slot only after a candidate is accepted. Usually the first prefix
// fills the budget. If an unloaded or invalid column is encountered, rank
// more of the remaining suffix without retrying any item this tick.
template<class List,class Less,class Accept>
size_t nearestEligible(List& items,size_t limit,Less less,Accept accept) {
    size_t used=0,first=0,window=std::min(limit,items.size());
    while(used<limit && first<items.size()) {
        auto stop=first+std::min(window,items.size()-first);
        std::partial_sort(items.begin()+first,items.begin()+stop,items.end(),less);
        for(;first<stop && used<limit;++first)if(accept(items[first]))++used;
        window=std::min(items.size(),window*2);
    }
    return used;
}

// Remove columns that are waiting for another attempt. Until a pack state has
// supplied a model, keep only one trial column so vanilla plants keep the rest
// of the budget. state(item) is empty for vanilla. A running trial goes first,
// then the smallest distance.
template<class Item,class State,class Running,class Distance>
void limitTrials(std::vector<Item*>& items,CaptureLedger const& ledger,uint64_t tick,
                 State const& state,Running const& running,Distance const& distance) {
    std::map<uint64_t,Item*> trials;
    for(auto* item:items) {
        std::optional<uint64_t> const id=state(*item);
        if(!id || ledger.proven(*id) || !ledger.ready(*id,tick)) continue;
        auto& best=trials[*id];
        if(!best) {best=item;continue;}
        bool const now=running(*item),before=running(*best);
        if(now!=before ? now : distance(*item)<distance(*best)) best=item;
    }
    std::erase_if(items,[&](Item* item) {
        std::optional<uint64_t> const id=state(*item);
        if(!id || ledger.proven(*id)) return false;
        auto const i=trials.find(*id);
        return i==trials.end() || i->second!=item;
    });
}
}
