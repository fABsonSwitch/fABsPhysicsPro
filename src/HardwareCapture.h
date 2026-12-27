#pragma once
#include "VegetationMesh.h"

namespace physics_pro::hardware::capture {
using vegetation::Model;
using vegetation::Sample;
// Bedrock's direction enums vary by block and version. Resolve a hinge
// against the observed local geometry instead of guessing a cardinal ID.
inline Box expected(LeafState state) {
    auto const h=hinge(state);
    Vec center=h.pivot;
    Vec extent{};
    if(state.kind==Leaf::Door) {
        center.y=1.;
        if(state.facing==Facing::North || state.facing==Facing::South) {
            center.x=.5;extent={1,2,.1875};
        } else {center.z=.5;extent={.1875,2,1};}
    } else {center.x=center.z=.5;extent={1,.1875,1};}
    if(state.open) {
        auto const q=rotation(h.axis,h.opening);
        center=h.pivot+q.apply(center-h.pivot);
        extent=dyn::absolute(q.apply(extent));
    }
    return {center-extent*.5,center+extent*.5};
}
inline bool matches(Box const& actual,Box const& reference) {
    if(!actual.valid() || !reference.valid()) return false;
    for(int i=0;i<3;++i)
        if(std::abs(actual.min[i]-reference.min[i])>.024 ||
           std::abs(actual.max[i]-reference.max[i])>.024) return false;
    return true;
}
inline std::optional<Box> bounds(std::span<Model const> meshes) {
    if(meshes.empty() || meshes.size()>2) return {};
    std::optional<Box> result;
    for(size_t i=0;i<meshes.size();++i) {
        if(!meshes[i] || meshes[i]->quads.empty()) return {};
        std::optional<Box> part;
        for(auto const& q:meshes[i]->quads) {
            auto const a=q.right*q.halfWidth,b=q.up*q.halfHeight;
            if(!part) part=Box{q.center,q.center};
            for(int k:{-1,1}) for(int j:{-1,1}) part->include(q.center+a*k+b*j);
        }
        if(!part || !part->valid()) return {};
        if(meshes.size()==2 && (std::abs(part->min.y)>.024 || std::abs(part->max.y-1.)>.024)) return {};
        if(!result) result=*part;
        else {
            for(int k:{0,2}) if(std::abs(result->min[k]-part->min[k])>.024 ||
                                std::abs(result->max[k]-part->max[k])>.024) return {};
            result->include(part->max+Vec{0,1,0});
        }
    }
    return result;
}
inline std::optional<LeafState> resolve(Leaf kind,bool open,bool right,bool top,Box observed,
                                       std::optional<Box> verticalTrapdoor={}) {
    if(kind==Leaf::Door && top) return {};
    std::optional<LeafState> found;
    for(auto facing:{Facing::North,Facing::South,Facing::West,Facing::East}) {
        LeafState const state{kind,facing,open,right,top};
        if(!matches(observed,expected(state))) continue;
        if(kind==Leaf::Trapdoor && !open) {
            auto upright=state;
            upright.open=true;
            if(!verticalTrapdoor || !matches(*verticalTrapdoor,expected(upright))) continue;
        }
        if(found) return {};
        found=state;
    }
    return found;
}
// A fresh Bedrock capture is already in its new open or closed orientation.
// Undo that change around the same hinge before applying the live rotation,
// so animated upper and lower halves do not receive a second quarter turn.
inline Pose relative(Pose physical,LeafState bind,bool open,Vec originalCenter,Vec partCenter,double scale=1.) {
    auto const h=hinge(bind);
    auto const delta=rotation(h.axis,h.opening*(int(open)-int(bind.open)));
    Vec const local=h.pivot+dyn::inverse(delta).apply(partCenter-h.pivot);
    return {physical.position+physical.rotation.apply((local-originalCenter)*scale),
            dyn::product(physical.rotation,dyn::inverse(delta))};
}
inline std::optional<int> signRotation(float degrees) {
    if(!std::isfinite(degrees)) return {};
    double const normalized=std::remainder(double(degrees),360.)/22.5;
    int const step=int(std::round(normalized));
    if(std::abs(normalized-step)>.01) return {};
    return (step+16)%16;
}
struct SignDraw {
    uint64_t state{};
    Vec center;
    Pose before,after;
};
struct SignTransform {Vec translation;Rotation rotation;};
inline std::optional<SignTransform> transform(SignDraw const& draw,uint64_t state,double t,Vec camera) {
    if(state!=draw.state || !(t>=0. && t<=1.) || !camera.valid()) return {};
    auto q=dyn::blend(draw.before.rotation,draw.after.rotation,t);
    auto predicted=draw.before.position*(1.-t)+draw.after.position*t;
    if(!((draw.center-camera).sq()<512.*512.) || !((predicted-draw.center).sq()<128.*128.)) return {};
    auto translation=predicted-camera-q.apply(draw.center-camera);
    if(!translation.valid()) return {};
    return SignTransform{translation,q};
}
} // namespace physics_pro::hardware::capture
