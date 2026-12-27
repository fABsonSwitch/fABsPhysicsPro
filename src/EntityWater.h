#pragma once
#include "Waterline.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <shared_mutex>

namespace physics_pro::waterline {

struct EntityFrame {
    Heave heave;
    bool airborne{};
    bool displaced() const { return heave.previous!=0. || heave.current!=0.; }
};

// One simulation writer. Draw/camera readers see the complete preceding
// publication until finish(), never a partial actor list. No actor pointers,
// world reads or renderer calls are allowed inside the publication lock.
template<std::size_t Capacity=256>
class EntityWater {
    static_assert(Capacity>0);
    using Id=std::uint64_t;
    using World=std::uintptr_t;
    struct Entry { Id id{}; EntityMotion state{}; };
    struct Bank {
        std::array<Entry,Capacity> rows{};
        std::size_t count{};
        auto lower(Id id) const {
            return std::lower_bound(rows.begin(),rows.begin()+count,id,
                                    [](Entry const& e,Id value){return e.id<value;});
        }
        Entry const* find(Id id) const {
            auto it=lower(id);
            return it!=rows.begin()+count && it->id==id ? &*it : nullptr;
        }
        bool insert(Id id,EntityMotion const& state) {
            if(count==Capacity) return false;
            auto const index=lower(id)-rows.begin();
            auto it=rows.begin()+index;
            auto end=rows.begin()+count;
            if(it!=end && it->id==id) return false;
            std::move_backward(it,end,end+1);
            *it={id,state};
            ++count;
            return true;
        }
    };
    std::array<Bank,2> banks{};
    mutable std::shared_mutex guard;
    World world{};
    unsigned published{};
    bool collecting{},sticky{};
public:
    // Use a nonzero dimension/session token shared by render and tick.
    // A discontinuity drops the old view before any new actor can reuse an ID.
    void begin(World dimension,bool stickyEntities=false) {
        std::unique_lock lock(guard);
        if(!dimension || dimension!=world) banks[published].count=0;
        banks[1-published].count=0;
        world=dimension;
        sticky=stickyEntities;
        collecting=world!=0;
    }

    // Sample this actor's own feet once per tick, including while mounted.
    // A known out-of-range result relaxes existing motion toward zero.
    // Omit an unloaded or unknown actor to forget it on the next publication.
    // Observe the local camera and any nonboat mounts before remote actors.
    bool observe(Id id,Result const& sample) {
        auto& next=banks[1-published];
        if(!collecting || !id || next.count==Capacity || !std::isfinite(sample.offset)) return false;
        auto const* prior=banks[published].find(id);
        double const target=sample.inRange ? sample.offset : 0.;
        if(!prior && target==0.) return false;
        EntityMotion state=prior ? prior->state : EntityMotion{};
        if(!state.tick(target,sticky)) return false;
        // Bound retention of a damped tail once it falls below the precision
        // of a one-block float draw translation. No in-range motion is culled.
        if(!sample.inRange) {
            constexpr double epsilon=std::numeric_limits<float>::epsilon();
            if(std::abs(state.previous)<epsilon && std::abs(state.motion.offset)<epsilon &&
               std::abs(state.motion.velocity)<epsilon) return false;
        }
        return next.insert(id,state);
    }

    std::size_t finish() {
        std::unique_lock lock(guard);
        if(collecting) {
            published=1-published;
            collecting=false;
        }
        return banks[published].count;
    }

    // Pass the root mount ID for a rider. Boats are owned by BoatWater and
    // must instead use the existing boat pose path, without adding this shift.
    std::optional<EntityFrame> read(World dimension,Id id) const {
        std::shared_lock lock(guard);
        if(!dimension || dimension!=world || !id) return {};
        auto const* row=banks[published].find(id);
        if(!row) return {};
        return EntityFrame{row->state.heave(),row->state.motion.airborne};
    }

    void clear() { begin(0); }
};
} // namespace physics_pro::waterline
