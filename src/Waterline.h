#pragma once
#include "BoatWater.h"
#include "OceanMask.h"
#include <cmath>
#include <optional>

// Portable client decisions only. All positions refer to the same world,
// simulation clock and anchor. No world, entity or renderer pointers are kept.
namespace physics_pro::waterline {

struct Point {
    double x{},y{},z{};
};
inline bool finite(Point p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
struct Movement {
    Point previous,current;
    Point at(float alpha) const {
        return {previous.x+alpha*(current.x-previous.x),
                previous.y+alpha*(current.y-previous.y),
                previous.z+alpha*(current.z-previous.z)};
    }
};

enum class Fog { None,Water,Other };
struct Result {
    bool inRange=false;
    bool submerged=false;
    double offset=0.; // warped displacement, not immersion height
    void add(Result const& layer) {
        inRange|=layer.inRange;
        submerged|=layer.inRange && layer.submerged;
        // OceanWorld.calculateYOffset keeps the first layer on an absolute tie.
        if(std::abs(layer.offset)>std::abs(offset)) offset=layer.offset;
    }
    Fog fog(Fog original,bool oceanActive) const {
        if(!oceanActive || !inRange || original==Fog::Other) return original;
        return submerged?Fog::Water:Fog::None;
    }
};

// ProxyOceanLayer tests the containing column first, independently of the
// neighboring bilinear texture taps. The exposed column's original upward and
// downward limits are needed here. The swept clearance alone loses information.
inline bool contains(double deltaY,double oceanHeight,classic::OceanColumn column) {
    if(column.flowing || (!column.waterlogged && column.clearance<=0) ||
       !std::isfinite(oceanHeight) || !(std::abs(deltaY)<=oceanHeight*0.5)) return false;
    int const limit=deltaY>=0.?column.height:column.depth;
    return std::abs(deltaY)<double(limit>0?limit:column.clearance);
}

// The camera test is strict and uses the unwarped height. Wave contact codes
// are for forces; even a point above a trough can have INSIDE force contact.
inline Result classify(double y,int layerY,double height,double offset) {
    if(!std::isfinite(y) || !std::isfinite(height) || !std::isfinite(offset)) return {};
    return {true,y<(double(layerY)+8./9.)+height,offset};
}

// Pass the original OceanColumn at floor(x), floor(z) from the same snapshot
// as the mask. A mask is sufficient once update() has published its weights.
// Do not combine stale dimensions, engine modes or stale layer metadata.
inline Result sampleLayer(Point p,classic::OceanMask const& mask,classic::OceanColumn column,
                          FppWaveApiV1 const* api,FppWaveStateV1 const& state,int anchorX,int anchorZ,fft::Frame const& spectral={},
                          FppWaveSampleV1* forces=nullptr) {
    if(!api || api->version!=FPP_WAVE_ABI_V1 || api->size<sizeof(FppWaveApiV1) || !api->sample ||
       anchorX==INT32_MAX || anchorZ==INT32_MAX || !finite(p) ||
       !(std::abs(p.x)<INT32_MAX-4 && std::abs(p.z)<INT32_MAX-4) ||
       !mask.hasWater(int(std::floor(p.x)),int(std::floor(p.z)))) return {};
    int const layer=mask.layerY();
    double const dy=p.y-layer;
    if(!contains(dy,13.f*state.height_multiplier*state.height_factor,column)) return {};
    // A zero texel in a valid column still permits a flat immersion override.
    FppWavePointV1 point{p.x,p.y,p.z,anchorX,anchorZ,layer,mask.texture(p.x,p.z,dy)};
    FppWaveSampleV1 sample{};
    if(!fft::contact(spectral,point,13.f*state.height_multiplier*state.height_factor,*api,state,sample,forces!=nullptr)) return {};
    if(forces) *forces=sample;
    return classify(p.y,layer,sample.height,sample.offset);
}

// For mounted entities use the root vehicle's previous/current offsets.
// Pass published heave directly for boats already simulated by BoatWater.
struct Heave {
    double previous{},current{};
    double interpolated(float alpha,bool stopDisplacement=false) const {
        if(stopDisplacement) return 0.;
        double const offset=previous+alpha*(current-previous);
        return std::isfinite(offset)?offset:0.;
    }
    Point align(Point eye,float alpha,bool oceanActive,bool stopDisplacement=false,
                bool separateShipCamera=false) const {
        if(!oceanActive || separateShipCamera) return eye;
        double const y=eye.y+interpolated(alpha,stopDisplacement);
        if(std::isfinite(y)) eye.y=y;
        return eye;
    }
    // Only the render culling bounds use this current-tick translation.
    // Never change collision boxes or server-authoritative positions.
    double cullingOffset() const {return std::isfinite(current)?current:0.;}
};

// MixinEntity.tick updates heave for ordinary entities as well as boats.
// A sticky tick still advances velocity, then overrides offset and air state.
struct EntityMotion {
    BoatHeave motion{};
    double previous{};
    bool tick(double target,bool sticky=false) {
        if(!std::isfinite(target)) return false;
        auto next=motion;
        next.step(target);
        if(sticky) {next.offset=target; next.airborne=false;}
        if(!std::isfinite(next.offset) || !std::isfinite(next.velocity)) return false;
        previous=motion.offset;
        motion=next;
        return true;
    }
    Heave heave() const {return {previous,motion.offset};}
};

struct Pick {
    Point eye,view; // unmodified interpolated eye and view vector at alpha
    Movement actor;
    double reach{};
    float alpha{};
    bool includeFluids=false;
    bool adjustHitbox=false;
    std::optional<Movement> vehicle; // direct mount only
    std::optional<Point> shipOffset; // optional external 3D mount transform
};
struct OutlineRay {
    Point from,to;
    bool includeFluids;
};

// Nullopt means preserve the original pick. Query the raw warped offset at
// the interpolated body position, never at the eye or the rendered heave.
// The caller retains native outline clipping, fluid mode and range validation.
template<class Query>
std::optional<OutlineRay> blockRay(Pick const& pick,bool oceanActive,Query&& query) {
    if(!oceanActive || !pick.adjustHitbox || !finite(pick.eye) || !finite(pick.view) ||
       !std::isfinite(pick.alpha) || !(pick.reach>=0.) || !std::isfinite(pick.reach)) return {};
    Point shift{};
    if(!pick.vehicle && pick.shipOffset) shift=*pick.shipOffset;
    else {
        auto const body=(pick.vehicle?*pick.vehicle:pick.actor).at(pick.alpha);
        if(!finite(body)) return {};
        auto const value=query(body);
        if(!value.inRange) return {};
        shift.y=value.offset;
    }
    Point const start{pick.eye.x+shift.x,pick.eye.y+shift.y,pick.eye.z+shift.z};
    Point const end{start.x+pick.view.x*pick.reach,start.y+pick.view.y*pick.reach,
                    start.z+pick.view.z*pick.reach};
    if(!finite(start) || !finite(end)) return {};
    return OutlineRay{start,end,pick.includeFluids};
}
} // namespace physics_pro::waterline
