#pragma once
#include "RagdollDynamics.h"
#include "RagdollPolicy.h"
#include "WeatherField.h"

namespace physics_pro::vines {
using Vec=debris::Vec;
using Box=debris::Bounds;
using Pose=ragdoll::Pose;
enum class Kind : uint8_t {Vine,Cave,Weeping,Twisting,PaleMoss};
inline std::optional<Kind> classify(std::string_view id) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(id=="vine") return Kind::Vine;
    if(id=="cave_vines" || id=="cave_vines_plant" || id=="cave_vines_head_with_berries" ||
       id=="cave_vines_body_with_berries") return Kind::Cave;
    if(id=="weeping_vines" || id=="weeping_vines_plant") return Kind::Weeping;
    if(id=="twisting_vines" || id=="twisting_vines_plant") return Kind::Twisting;
    if(id=="pale_hanging_moss") return Kind::PaleMoss;
    return {};
}
struct Cell {
    int x{},y{},z{};
    bool operator==(Cell const&) const=default;
    Vec position() const {return {double(x),double(y),double(z)};}
    bool valid() const {
        return x>=-30000000 && x<=30000000 && z>=-30000000 && z<=30000000 && y>=-65536 && y<=65536;
    }
};
struct Block {
    Cell cell;
    Kind kind{};
    Vec offset{.5,.5,.5}; // block-local mean of unrolled mesh positions
    Vec size{1,1,1};      // block-local mesh bounds, prior to hitbox scaling
    uint32_t model{};     // caller's geometry/state key
    bool valid() const {
        if(!cell.valid() || unsigned(kind)>unsigned(Kind::PaleMoss) || !(offset.sq()<100.)) return false;
        for(int k=0;k<3;++k) if(!(size[k]>=0. && size[k]<=8.)) return false;
        return true;
    }
};
// BoxRigidBody.createFromConvexWithOffset widens a thin axis by 0.02 on each
// side and keeps the others. Only a missing mesh becomes a full block.
inline Vec collisionSize(Vec size) {
    if(!size.x && !size.y && !size.z) return {1,1,1};
    for(int k=0;k<3;++k) if(size[k]<.02) size[k]+=.04;
    return size;
}
inline bool follows(Block const& low,Block const& high) {
    return low.kind==high.kind && low.cell.x==high.cell.x && low.cell.z==high.cell.z &&
           int64_t(high.cell.y)-low.cell.y==1;
}
struct Rules {
    bool linkedPhysics=true,bottomFixed=false,noGravity=false,sideConnection=false;
    Vec hitboxScale{1,1,1};
    float stiffness=45.f,damping=45.f;
    bool valid() const {
        for(int k=0;k<3;++k) if(!(hitboxScale[k]>0. && hitboxScale[k]<=8.)) return false;
        return stiffness>=0 && stiffness<=1.e6f && damping>=0 && damping<=1.e6f;
    }
};
inline constexpr Rules defaults(Kind kind) {
    Rules rule;
    rule.sideConnection=kind==Kind::Vine;
    if(kind==Kind::Twisting) {
        rule.noGravity=rule.bottomFixed=true;
        rule.stiffness=2400.f;
        rule.damping=10.f;
    }
    return rule;
}
struct Settings {
    bool enabled=true;
    double range=32.;
    size_t maxLoadedDynamicBlocks=20;
    double lifetime=4.,variance=3.;
    ragdoll::policy::Animation animation{};
};
// Supply signed chunk indices. The gate uses the horizontal chunk center,
// not the individual vine's position, eye position or vertical distance.
inline bool inRange(Cell player,int chunkX,int chunkZ,Settings const& settings={}) {
    double const dx=double(player.x)-(double(chunkX)*16.+8.);
    double const dz=double(player.z)-(double(chunkZ)*16.+8.);
    return settings.enabled && player.valid() && settings.range>0. && std::isfinite(settings.range) &&
           dx*dx+dz*dz<settings.range*settings.range;
}
struct Candidate {size_t index{};Box bounds;};
inline double distanceSquared(Vec camera,Box const& box) {
    if(!box.valid() || !camera.valid()) return std::numeric_limits<double>::infinity();
    Vec nearest;
    for(int k=0;k<3;++k) nearest[k]=std::clamp(camera[k],box.min[k],box.max[k]);
    return (nearest-camera).sq();
}
// The returned prefix is shared by all eligible dynamic block types.
inline size_t select(std::span<Candidate> candidates,Vec camera,Settings const& settings={}) {
    if(!settings.enabled || !camera.valid()) return 0;
    size_t n=std::min(candidates.size(),settings.maxLoadedDynamicBlocks);
    if(!n) return 0;
    std::partial_sort(candidates.begin(),candidates.begin()+n,candidates.end(),[&](auto const& a,auto const& b){
        auto const x=distanceSquared(camera,a.bounds),y=distanceSquared(camera,b.bounds);
        return x==y?a.index<b.index:x<y;
    });
    while(n && !candidates[n-1].bounds.valid()) --n;
    return n;
}
struct Wind {Vector direction{};float strength{};};
struct MovingBox {Box bounds;Vec velocity{};};
struct Cut {
    float lifeSample{};
    Vec velocitySamples{.5,.5,.5};
};
} // namespace physics_pro::vines
