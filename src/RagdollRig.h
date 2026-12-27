#pragma once
#include "BlockDebrisMesh.h"
#include <numbers>
#include <optional>
#include <span>
#include <string_view>

namespace physics_pro::ragdoll {
using Vec=debris::Vec;

// Ordinals from the v190b MobPhysicsType enum. Other death modes never
// enter this loader. The live-ragdoll count is a separate world policy.
enum class Mode : uint8_t {Articulated=0,Breakable=6,BreakableBlood=7};
struct Settings {
    Mode mode=Mode::Articulated;
    float jointBreakForce=1.f;
    float jointBlood=1.f;
    unsigned mobRagdollLimit=16;
    double lifetime=4.,variance=3.;
    bool valid() const {
        return (mode==Mode::Articulated || mode==Mode::Breakable || mode==Mode::BreakableBlood) &&
               std::isfinite(jointBreakForce) && std::isfinite(jointBlood) &&
               std::isfinite(lifetime) && lifetime>=0. && std::isfinite(variance) && variance>=0.;
    }
};
struct Part {
    // Pose-local pivot and arithmetic mesh mean in the same frame, in blocks.
    Vec pivot{},offset{},scale{1,1,1};
};
struct Connection {
    size_t first,second;
    bool fixed=false,onlyVisual=false,stopCollision=false;
};
struct Limits {
    static constexpr float halfPi=std::numbers::pi_v<float>*.5f;
    float swing1=halfPi,swing2=halfPi,twistLow=-halfPi,twistHigh=halfPi;
    float stiffness=1.f,damping=1.f;
    // Absent means no setBreakForce call. Both arguments have the same value.
    std::optional<float> breakForce;
};
struct Joint {
    size_t parent,child;
    Vec parentAnchor,childAnchor;
    bool stopCollision;
    // Apply these to the child only when stopCollision is true.
    static constexpr uint8_t stoppedGroup=2,stoppedMask=21;
};
struct Attachment {
    size_t parent,child;
    Vec shift;
    bool onlyVisual;
};
struct Rig {
    Settings settings;
    Limits limits;
    std::vector<size_t> roots,bodies;
    std::vector<Joint> joints;
    std::vector<Attachment> attachments;
};

inline Vec narrowed(Vec v) {return {float(v.x),float(v.y),float(v.z)};}
// BreakableRagdoll.add samples once from its first live root and reuses
// the same time for every attached dynamic part, including other roots.
inline std::optional<float> sampleLifetime(Settings const& s,float randomUnit,double despawnSpeed) {
    if(!s.valid() || !(randomUnit>=0.f && randomUnit<1.f) ||
       !std::isfinite(despawnSpeed) || despawnSpeed<0.) return {};
    float const sampled=float(s.lifetime)+randomUnit*float(s.variance);
    float const time=float(std::max(despawnSpeed,double(sampled)));
    if(!std::isfinite(sampled) || !std::isfinite(time)) return {};
    return time;
}
inline bool valid(Part const& part) {
    return narrowed(part.pivot).valid() && narrowed(part.offset).valid() &&
           part.scale.valid() && part.scale.x>0 && part.scale.y>0 && part.scale.z>0;
}
// Use all transformed face vertices in draw order, including duplicates.
// PhysicsMod computes this mean before subtracting it from the mesh.
inline std::optional<Part> capture(Vec pivot,std::span<Vec const> vertices,Vec scale={1,1,1}) {
    if(vertices.empty()) return {};
    float x=0,y=0,z=0;
    for(auto const& p:vertices) {x+=float(p.x);y+=float(p.y);z+=float(p.z);}
    float const inverse=1.f/float(vertices.size());
    Part result{narrowed(pivot),{x*inverse,y*inverse,z*inverse},scale};
    if(!valid(result)) return {};
    return result;
}

// The Java mesh and pivot use floats. Scale multiplication takes place
// in double precision before conversion to a float PhysX translation.
inline Vec anchor(Vec pivot,Vec center,Vec scale) {
    auto delta=narrowed(narrowed(pivot)-narrowed(center));
    return narrowed(delta.times(scale));
}

// Bounded traversal. All output indices refer to the caller's
// source order. The result retains no mesh, string or native object pointers.
inline constexpr size_t partCap=256;
inline std::optional<Rig> load(std::span<Part const> parts,std::span<Connection const> edges,
                               Settings settings={}) {
    if(!settings.valid() || parts.empty() || parts.size()>partCap ||
       edges.empty() || edges.size()>=parts.size()) return {};
    for(auto const& part:parts) if(!valid(part)) return {};
    std::array<size_t,partCap> owner{};
    std::array<unsigned,partCap> degree{};
    for(size_t i=0;i<parts.size();++i) owner[i]=i;
    auto root=[&](size_t i){while(i!=owner[i]) i=owner[i];return i;};
    for(auto const& e:edges) {
        if(e.first>=parts.size() || e.second>=parts.size() || root(e.first)==root(e.second) ||
           (e.onlyVisual && !e.fixed) || (e.stopCollision && e.fixed)) return {};
        owner[root(e.first)]=root(e.second);
        ++degree[e.first];++degree[e.second];
    }
    // A fixed overlay belongs to a dynamic parent. Reject unsupported
    // nested attachments instead of silently discarding their children.
    for(auto const& e:edges) if(e.fixed && degree[e.first]!=1) return {};
    Rig result;
    result.settings=settings;
    if(settings.mode!=Mode::Articulated && settings.jointBreakForce>0.f)
        result.limits.breakForce=settings.jointBreakForce;
    std::array<bool,partCap> used{};
    auto visit=[&](auto&& self,size_t parent)->bool {
        used[parent]=true;
        result.bodies.push_back(parent);
        for(auto const& e:edges) {
            if(parent!=e.first && parent!=e.second) continue;
            auto const child=parent==e.first ? e.second : e.first;
            if(used[child]) continue;
            auto const& a=parts[e.first];
            auto const& b=parts[e.second];
            if(e.fixed) {
                if(child!=e.first) return false;
                auto const shift=narrowed(narrowed(a.offset)-narrowed(b.offset));
                if(!shift.valid()) return false;
                result.attachments.push_back({parent,child,shift,e.onlyVisual});
                used[child]=true;
                continue;
            }
            // Both anchors use the first endpoint's pivot. Each delta is
            // multiplied by the opposite endpoint's scale in addConnection.
            Vec p1=anchor(a.pivot,a.offset,b.scale);
            Vec p2=anchor(a.pivot,b.offset,a.scale);
            if(!p1.valid() || !p2.valid()) return false;
            if(child==e.first) std::swap(p1,p2);
            result.joints.push_back({parent,child,p1,p2,e.stopCollision});
            if(!self(self,child)) return false;
        }
        return true;
    };
    // generateTree starts each connected component at the second endpoint
    // of its earliest link. Unconnected captured parts become separate roots.
    for(auto const& e:edges) if(!used[e.second]) {
        result.roots.push_back(e.second);
        if(!visit(visit,e.second)) return {};
    }
    for(size_t i=0;i<parts.size();++i) if(!used[i]) {
        result.roots.push_back(i);
        result.bodies.push_back(i);
    }
    return result;
}

enum class Layout {Humanoid,Player,Quadruped,Creeper};
struct Bone {
    std::string_view role;
    Part pose;
    // Extra cuboids of a model part are fixed to its first cuboid.
    unsigned cube=0;
};
inline std::optional<Rig> loadNamed(Layout layout,std::span<Bone const> bones,Settings settings={}) {
    if(bones.size()<6 || bones.size()>partCap) return {};
    bool const humanoid=layout==Layout::Humanoid || layout==Layout::Player;
    if(!humanoid && layout!=Layout::Quadruped && layout!=Layout::Creeper) return {};
    using Names=std::array<std::string_view,6>;
    constexpr Names human{"head","body","right_arm","left_arm","right_leg","left_leg"};
    constexpr Names four{"head","body","right_front_leg","left_front_leg","right_hind_leg","left_hind_leg"};
    constexpr Names overlays{"left_pants","right_pants","left_sleeve","right_sleeve","jacket","hat"};
    auto const& names=humanoid ? human : four;
    std::array<Part,partCap> parts{};
    std::vector<Connection> edges;
    auto find=[&](std::string_view name,unsigned cube=0u) {
        for(size_t i=0;i<bones.size();++i) if(bones[i].role==name && bones[i].cube==cube) return i;
        return bones.size();
    };
    for(size_t i=0;i<bones.size();++i) {
        auto const& b=bones[i];
        bool const base=std::find(names.begin(),names.end(),b.role)!=names.end();
        bool const overlay=layout==Layout::Player && !b.cube &&
                           std::find(overlays.begin(),overlays.end(),b.role)!=overlays.end();
        if((!base && !overlay) || find(b.role,b.cube)!=i ||
           (b.cube && find(b.role,b.cube-1)==bones.size())) return {};
        parts[i]=b.pose;
    }
    auto body=find("body");
    for(auto role:names) if(role!="body") edges.push_back({find(role),body});
    if(layout==Layout::Player) {
        constexpr Names targets{"left_leg","right_leg","left_arm","right_arm","body","head"};
        for(size_t i=0;i<overlays.size();++i) {
            auto const index=find(overlays[i]);
            if(index<bones.size()) edges.push_back({index,find(targets[i]),true,true});
        }
    }
    for(size_t i=0;i<bones.size();++i)
        if(bones[i].cube) edges.push_back({i,find(bones[i].role),true});
    return load(std::span<Part const>{parts.data(),bones.size()},edges,settings);
}

// The spider mapping uses Java's filtered cuboid indices, not bone names.
// Do not apply it to an arbitrary Bedrock part array.
inline std::optional<Rig> loadJavaSpider(std::span<Part const> parts,Settings settings={}) {
    if(parts.size()!=11) return {};
    constexpr Connection links[]{{0,4},{5,4},{1,4,false,false,true},{2,4,false,false,true},
        {3,4,false,false,true},{6,4,false,false,true},{7,4,false,false,true},
        {8,4,false,false,true},{9,4,false,false,true},{10,4,false,false,true}};
    return load(parts,links,settings);
}

struct Launch {Vec linear,angular;};
inline std::optional<Launch> launch(Vec velocity,Vec randomUnit) {
    if(!velocity.valid() || velocity.sq()<=.01 || !narrowed(velocity).valid()) return {};
    for(int i=0;i<3;++i) if(!(randomUnit[i]>=0. && randomUnit[i]<1.)) return {};
    auto spin=[](double u){return (float(u)-.5f)*10.f;};
    return Launch{narrowed(velocity),{spin(randomUnit.x),spin(randomUnit.y),spin(randomUnit.z)}};
}
}
