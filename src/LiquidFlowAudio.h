#pragma once
#include "Wake.h"
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace physics_pro::liquid {
inline constexpr char eventName[]="liquid.water";
inline constexpr uint32_t pendingLimit=131072;
inline constexpr float timeStep=.025f;
struct BlockKey {
    int x{},y{},z{};
    bool operator==(BlockKey const&) const=default;
    bool valid() const {return x>=-30000000 && x<=30000000 && z>=-30000000 && z<=30000000 &&
                               y>=-100000 && y<=100000;}
    Vector center() const {return {x+.5,y+.5,z+.5};}
};
enum class Outlet { East,West,Up,Down,South,North };
struct Batch {
    BlockKey spawnCell;
    Outlet outlet;
    uint32_t count;
};
// WaterController initializes two groups of 16 per amount and then emits
// 13 per amount each fixed step from the cell opposite the outlet direction.
inline std::optional<Batch> batch(BlockKey source,Outlet direction,int amount,bool initial) {
    constexpr BlockKey normals[]{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    if(!source.valid() || unsigned(direction)>=6 || amount<=0) return {};
    auto d=normals[unsigned(direction)];
    BlockKey cell{source.x-d.x,source.y-d.y,source.z-d.z};
    if(!cell.valid()) return {};
    auto n=uint64_t(amount)*(initial?32u:13u);
    return Batch{cell,direction,uint32_t(std::min<uint64_t>(n,pendingLimit))};
}

struct FlowCue {Vector position;float volume,pitch;};
inline double flowDistance(Vector a,Vector b) {
    double const x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
    return std::sqrt(x*x+y*y+z*z);
}
inline Vector flowListener(Vector eye,Vector camera) {
    // Guard against a stale or uninitialized Bedrock camera on world entry.
    return finiteSplashVector(camera) && flowDistance(camera,eye)<=8. ? camera : eye;
}
inline bool audible(FlowCue const& cue,double distance) {
    return distance<=16.*std::max(1.f,cue.volume);
}
enum class Backend { Waiting, Ready, Unsupported, Failed };
struct FlowStats {
    uint64_t close{},delayed{},outOfRange{},movedAway{};
};
class FlowAudio {
    // Bounded client-only snapshot. One owner for source and timing changes.
    std::array<BlockKey,256> sources{};
    struct Delayed { FlowCue cue{};int ticks{}; };
    std::array<Delayed,256> scheduled{};
    size_t active=0,queued=0;
    uint32_t pending=0;
    double cooldown=0;
    bool anchored=false;
public:
    FlowStats stats{};
    size_t activeCount() const {return active;}
    std::span<BlockKey const> activeSources() const {return {sources.data(),active};}
    size_t waitingCount() const {return queued;}
    uint32_t pendingCount() const {return pending;}
    double remaining() const {return cooldown;}
    void clear() {stats={};active=queued=pending=0; cooldown=0.; anchored=false;}
    bool add(BlockKey key) {
        if(!key.valid()) return false;
        for(size_t i=0;i<active;++i) if(sources[i]==key) return true;
        if(active==sources.size()) return false;
        sources[active++]=key;
        anchored=true;
        return true;
    }
    bool remove(BlockKey key) {
        for(size_t i=0;i<active;++i) if(sources[i]==key) {
            for(size_t j=i+1;j<active;++j) sources[j-1]=sources[j];
            --active;
            return true;
        }
        return false;
    }
    // Mirror only particles actually accepted by the compute staging buffer.
    // noteSource() seeds its first cell before registration on a fresh bridge.
    uint32_t accepted(BlockKey cell,uint32_t count) {
        if(!cell.valid() || !count || pending>=pendingLimit) return 0;
        if(!anchored && !add(cell)) return 0;
        auto const n=std::min(count,pendingLimit-pending);
        pending+=n;
        return n;
    }

    // One call per compute step. The common cooldown belongs to the simulation,
    // independent of the listener distance and of individual source removals.
    template<class Unit,class Play>
    size_t advance(float seconds,Backend backend,Vector eye,float volume,Unit&& unit,Play&& play) {
        if(backend==Backend::Unsupported) {pending=0;return 0;}
        if(std::isfinite(seconds)) cooldown=std::max(0.,cooldown-std::max(0.f,seconds));
        if(backend==Backend::Waiting) return 0;
        auto const count=pending;
        pending=0;
        if(!count || backend==Backend::Failed || !active || cooldown>0. ||
           !(volume>=.01f && std::isfinite(volume)) || !finiteSplashVector(eye)) return 0;
        float const gain=(.6f+.4f*std::min(1.f,float(count)/512.f))*volume;
        size_t dispatched=0;
        for(size_t i=0;i<active;++i) {
            auto const p=sources[i].center();
            float const draw=float(unit());
            if(!(draw>=0.f && draw<=1.f)) continue;
            float const pitch=.92f+.16f*draw;
            double const distance=flowDistance(p,eye);
            FlowCue const cue{p,gain,pitch};
            if(!std::isfinite(distance) || distance>INT32_MAX || !audible(cue,distance)) {
                ++stats.outOfRange;
                continue;
            }
            if(distance<=10.) {++stats.close;play(cue);}
            else if(queued<scheduled.size()) {
                ++stats.delayed;
                scheduled[queued++]={cue,int((distance/40.)*20.)};
            }
            else continue;
            ++dispatched;
        }
        cooldown=.75;
        return dispatched;
    }
    // One call per client level tick, before admitting new simulation steps.
    template<class Play> void levelTick(Play&& play,std::optional<Vector> listener={}) {
        size_t keep=0;
        for(size_t i=0;i<queued;++i) {
            auto item=scheduled[i];
            if(--item.ticks>0) scheduled[keep++]=item;
            else if(!listener || audible(item.cue,flowDistance(item.cue.position,*listener))) play(item.cue);
            else ++stats.movedAway;
        }
        queued=keep;
    }
};
}
