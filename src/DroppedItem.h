#pragma once
#include "BlockDebrisMesh.h"
#include <numbers>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace physics_pro::dropped {
using Vec=debris::Vec;
struct Settings {
    bool enabled=true;
    float rotationSpeed=1.f;
};
struct Input {
    double modelDepth{}; // posed GROUND model bounding-box Z extent, in blocks
    int count{};         // actual stack count, before choosing display copies
    float bobOffset{};   // radians
    float partial{};     // partial tick supplied to this extraction
    bool grounded{},inWater{};
    std::string_view typeName{};
};
struct Pose {
    float yaw{},pitch{},spin{};
    bool block{};
    unsigned copies{};
    // Post-rotation local translations, one per visible copy.
    std::array<Vec,5> translations{};
    Vec rotate(Vec p) const {
        double const cx=std::cos(double(pitch)),sx=std::sin(double(pitch));
        double const cy=std::cos(double(yaw)),sy=std::sin(double(yaw));
        double const z=sx*p.y+cx*p.z;
        return {cy*p.x+sy*z,cx*p.y-sx*p.z,cy*z-sy*p.x};
    }
    // Valid for layer < copies. The caller supplies the render origin.
    Vec point(Vec local,unsigned layer=0) const {return rotate(local+translations.at(layer));}
};

inline unsigned displayCount(int count) {
    return count<=0?0u:count==1?1u:count<=16?2u:count<=32?3u:count<=48?4u:5u;
}
inline bool resetsOnLanding(std::string_view typeName) {
    if(typeName.starts_with("minecraft:")) typeName.remove_prefix(10);
    return typeName=="trident" || typeName=="spyglass";
}

// One invocation per Java render-state extraction. The stored float is
// equivalent to ItemEntity.flyDist; no actor, simulation or lifetime changes.
inline std::optional<Pose> extract(float& spin,Input const& input,Settings settings={}) {
    if(!settings.enabled || input.count<=0 || !std::isfinite(spin) ||
       !(input.modelDepth>=0. && std::isfinite(input.modelDepth)) ||
       !std::isfinite(input.bobOffset) || !(input.partial>=0.f && input.partial<=1.f) ||
       !std::isfinite(settings.rotationSpeed) || settings.rotationSpeed<0.f) return {};
    Pose pose;
    pose.yaw=input.bobOffset;
    pose.block=input.modelDepth>.0625;
    if(input.grounded) {
        if(!pose.block || resetsOnLanding(input.typeName)) spin=0.f;
    } else {
        float const step=input.partial/20.f*1000.f*.1f;
        double const speed=input.inWater?.002:.005*double(settings.rotationSpeed);
        float const next=float(double(spin)+double(step)*speed);
        if(!std::isfinite(next)) return {};
        spin=next;
    }
    pose.spin=spin;
    pose.pitch=std::numbers::pi_v<float>*.5f+spin;
    pose.copies=pose.block?1:displayCount(input.count);
    if(pose.block) pose.translations[0].y=-.145f;
    else {
        float z=-float(pose.copies-1)*.05f;
        for(unsigned i=0;i<pose.copies;++i) {
            pose.translations[i].z=z;
            z+=.05f;
        }
    }
    return pose;
}

// Render-side storage only. Keep one tracker per world/view of a dimension.
// Offscreen time does not advance spin or imply a dropped item was picked up.
class Tracker {
    struct Entry {int age;float bobOffset,spin;uint64_t frame;};
    std::unordered_map<uint64_t,Entry> states;
    size_t capacity;
public:
    explicit Tracker(size_t maxItems=512):capacity(std::min(maxItems,size_t(4096))) {}
    std::optional<Pose> sample(uint64_t runtimeId,int age,uint64_t frame,Input input,Settings settings={}) {
        if(!runtimeId) return {};
        if(input.count<=0) {erase(runtimeId);return {};}
        if(!(input.partial>=0.f && input.partial<=1.f)) return {};
        auto it=states.find(runtimeId);
        if(it==states.end() && states.size()>=capacity) return {};
        bool const same=it!=states.end() && age>=it->second.age && input.bobOffset==it->second.bobOffset;
        float spin=same?it->second.spin:0.f;
        // Extra passes must not advance an already extracted frame again.
        if(same && it->second.frame==frame) input.partial=0.f;
        auto result=extract(spin,input,settings);
        if(result) states.insert_or_assign(runtimeId,Entry{age,input.bobOffset,spin,frame});
        return result;
    }
    bool erase(uint64_t runtimeId) {return states.erase(runtimeId)!=0;}
    template<class Present> size_t retain(Present&& present) {
        return std::erase_if(states,[&](auto const& entry){return !present(entry.first);});
    }
    size_t size() const {return states.size();}
    void clear() {states.clear();}
};
} // namespace physics_pro::dropped
