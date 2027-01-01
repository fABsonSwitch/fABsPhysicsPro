#pragma once
#include "ReplayOcean.h"
#include "RippleRelay.h"
#include "PlaybackClient.h"
#include "BlockDebrisParticles.h"
#include <atomic>

namespace physics_pro::replay::water {
struct Frame {
    uintptr_t level;
    OceanSample sample;
    std::weak_ptr<::ActorResourceDefinition> resource;
};
inline std::atomic<std::shared_ptr<Frame const>> latest;
inline std::atomic_uintptr_t active{};
inline std::atomic_uint64_t sent{},missed{},alphaFrames{};
inline void clear() {
    if(active.exchange(0))latest.store({});
}
inline void publish(uintptr_t level,OceanSample time) {
    latest.store(std::make_shared<Frame>(level,time,debris::particles::lastDefinition));
    active.store(level);
}

// Use the world particle pass so every exported frame has the Playback
// sub-tick from that draw, including frames with no rain or broken blocks.
inline void draw(ScreenContext& screen,Vec3 const& target,Vec3 const& camera,
                 mce::TexturePtr const& atlas,uintptr_t level,float partial,ReplayDrawClock& clock) {
    auto frame=latest.load();
    if(!frame || frame->level!=level)return;
    auto const& state=clock.get();
    auto p=frame->sample.signal(state,partial);
    auto resource=frame->resource.lock();
    auto& view=screen.camera.viewMatrixStack.get();
    if(!p || !resource || view.stack->empty()){++missed;return;}
    auto const v=*view.top()._m;
    auto const s=ripple::carrier({camera.x,camera.y,camera.z},{-v[0][2],-v[1][2],-v[2][2]});
    if(!s){++missed;return;}
    debris::particles::Build built;
    built.faces.push_back({{s->x,s->y,s->z},{1,0,0},{0,1,0},{0,0,1},{p->r,p->g,p->b},
                           .0001,.0001,.999,{p->u/2048.,p->v/2048.},{(p->u+1.)/2048.,(p->v+1.)/2048.},
                           {251,140,uint8_t(std::lround(p->b*255)),uint8_t(std::lround(p->a*255))}});
    if(debris::particles::submit(screen,target,camera,atlas,resource,built).result==debris::particles::Result::Submitted) {
        ++sent;
        if(state.flags&PLAYBACK_STATE_HAS_TICK_ALPHA)++alphaFrames;
    } else ++missed;
}
}
