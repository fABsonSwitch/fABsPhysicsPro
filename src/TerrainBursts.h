#pragma once
#include "BlockDebrisMining.h"
#include "MiningWindows.h"
#include <atomic>
#include <mutex>

namespace physics_pro::debris::mining {
// Bedrock publishes an emitter, not a Java packet. Copy the block's name
// and data during delivery. No Block or Level pointer crosses the tick.
class TerrainBursts {
    struct Burst {Break tile;Packet packet;};
    std::vector<Burst> pending,reading;
    std::mutex guard;
    Random random{0x7b77d045u};
    std::atomic_bool waiting{};
public:
    static constexpr size_t limit=64;
    TerrainBursts() {pending.reserve(limit);reading.reserve(limit);}
    bool push(probe::Group group,std::string_view name,uint32_t data,Vec p,float count,float speed,float radius) {
        // These groups already own the destruction/crack effect.
        if(group!=probe::Outside || name.empty() || name.size()>512 || !p.valid() ||
           std::abs(p.x)>30000000 || std::abs(p.z)>30000000 || std::abs(p.y)>65536 ||
           !std::isfinite(count) || count<1 || !(speed>=0 && speed<=16 && radius>=0 && radius<=16)) return false;
        std::lock_guard lock(guard);
        if(pending.size()==limit) return false;
        pending.push_back({{p,std::string(name),{},{},data},
                           {p,{radius,radius,radius},{speed,speed,speed},int(std::min(count,float(limit*3)))}});
        waiting.store(true,std::memory_order_release);
        return true;
    }
    size_t drain(World& world,RuleBook const& rules,Vec eye) {
        if(!waiting.load(std::memory_order_acquire)) return 0;
        {
            std::lock_guard lock(guard);
            pending.swap(reading);
            waiting.store(false,std::memory_order_relaxed);
        }
        size_t added=0;
        if(world.config.enabled && rules.serverParticles && rules.settings.enabled) {
            auto gaussian=[&]{
                return std::sqrt(-2.*std::log(1.-random.unit()))*std::cos(6.283185307179586*random.unit());
            };
            for(auto const& event:reading) {
                size_t const live=world.bodies().size();
                if(live>=world.config.maxObjects || added>=limit) break;
                auto const budget=std::min(limit-added,world.config.maxObjects-live);
                added+=server(event.tile,event.packet,eye,rules,random,budget,gaussian,
                    [&](Body&& b){return world.admitParticle(std::move(b));});
            }
        }
        reading.clear();
        return added;
    }
};
}
