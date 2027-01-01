#pragma once
#include "ClothAssignments.h"
#include <glm/mat4x4.hpp>

namespace physics_pro::wearables::masking {
namespace a=cloth::assignments;
inline constexpr size_t layerLimit=16;
// Use the level's live player, never a camera proxy or a stale world pointer.
// Account for the local outfit before remote wearers, exactly once.
template<class Player,class Visit,class Enumerate>
void visitWearers(Player* local,Visit&& visit,Enumerate&& enumerate) {
    if(local)visit(*local);
    enumerate([&](Player& wearer){
        if(&wearer!=local)visit(wearer);
        return true;
    });
}
inline void includeSkinCape(a::Plan& plan) {
    if(plan.cape==cloth::Route::DynamicCape || plan.cape==cloth::Route::StaticCape)
        plan.layers.insert(plan.layers.begin(),a::Layer{"body","",plan.cape==cloth::Route::DynamicCape});
}
// Camera ownership is a per-viewport decision. Other wearers stay visible.
template<class Query> bool hideDraw(bool local,int view,uint32_t slot,uint64_t actor,int32_t tick,Query&& query) {
    return local && (view==0 || (view==1 && query(slot,actor,tick)==1u));
}
inline size_t anchor(std::string_view name) {
    if(name=="head")return 0;
    if(name=="body")return 1;
    if(name=="right_arm")return 2;
    if(name=="left_arm")return 3;
    if(name=="right_leg")return 4;
    if(name=="left_leg")return 5;
    return 6;
}
inline int drawPriority(bool controller,bool live,bool requested) {
    return 4*int(controller)+2*int(live)+int(requested);
}
inline bool recentDraw(bool same,uint64_t tick,uint64_t now,int64_t frame,int64_t current) {
    return same && now>=tick && now-tick<=1 && current>=frame;
}
// Only the cape leaf is replaced. Never hide the body or a wing mount.
inline bool capeBone(std::string_view name) {
    return name=="cape" || name=="Cape";
}
inline bool replacesCape(cloth::Route route) {
    return route==cloth::Route::AssignedBack;
}
// The client owns these maps. Walk the few active rigs by key so restoration
// does not depend on the client's bucket layout or keep a stale iterator.
template<class Rigs,class Key> auto findRig(Rigs& rigs,Key key) {
    return std::find_if(rigs.begin(),rigs.end(),[key](auto const& rig){return rig.first==key;});
}
// Equipment and unused model variants can expose the same joint names as
// the player. Ignore identity matrices with coincident hip pivots. Do not
// use the knee for this check: a replacement leg collapses it onto the hip.
template<class Rig,class Name,class Origin> int playerRig(Rig const& bones,Name name,Origin origin) {
    unsigned seen=0;
    glm::vec3 left{},right{};
    bool split=false;
    for(auto const& b:bones) {
        auto const& raw=name(b);
        auto const part=a::playerPart(raw);
        if(part=="head")seen|=1;
        if(part=="body")seen|=2;
        if(part=="left_leg"){seen|=4;left=origin(b);}
        if(part=="right_leg"){seen|=8;right=origin(b);}
        if(raw=="rightForearm" || raw=="rightforearm")split=true;
        if(part=="left_arm")seen|=16;
        if(part=="right_arm")seen|=32;
    }
    auto const d=left-right;
    return seen==63 && glm::dot(d,d)>.01f ? (split?2:1) : 0;
}
// The articulated resource pack also uses secondary joints. Only normalize
// their names for visibility. A peg still pins to the original upper leg.
inline std::string_view part(std::string_view name) {
    if(capeBone(name))return "cape";
    auto mapped=a::visibilityPart(name);
    if(mapped!=name)return mapped;
    bool left=name.starts_with("left");
    if(!left && !name.starts_with("right"))return name;
    auto suffix=name.substr(left?4:5);
    if(suffix.starts_with('_'))suffix.remove_prefix(1);
    if(suffix=="shin" || suffix=="knee" || suffix=="kneefront" || suffix=="knee_front" || suffix=="hip")
        return left?"left_leg":"right_leg";
    if(suffix=="lowerpants" || suffix=="lower_pants" || suffix=="kneepants" || suffix=="knee_pants" ||
       suffix=="kneefrontpants" || suffix=="knee_front_pants" || suffix=="hippants" ||
       suffix=="hip_pants" || suffix=="pantsleg") return left?"left_pants":"right_pants";
    return mapped;
}

// Local scale is consumed when V2 rebuilds the render matrices. Use a power
// of two to recover a newly animated pin without normalizing away its scale.
// A zero scale would make that recovery impossible.
struct DrawScale {
    static constexpr float factor=1.f/16384.f;
    glm::vec3 original{},hidden{};
    bool active{};
    template<class V> bool shrink(V& v) {
        original={v.x,v.y,v.z};
        for(int i=0;i<3;++i)
            if(!(std::abs(original[i])>=.01f && std::abs(original[i])<=32.f))return false;
        hidden=original*factor;
        v.x=hidden.x;v.y=hidden.y;v.z=hidden.z;
        return active=true;
    }
    template<class V> bool restore(V& v) const {
        if(!active || glm::vec3{v.x,v.y,v.z}!=hidden)return false;
        v.x=original.x;v.y=original.y;v.z=original.z;
        return true;
    }
    static float basis(glm::mat4 const& m) {
        float result=0;
        for(int i=0;i<3;++i)for(int j=0;j<3;++j)
            result=std::max(result,std::abs(m[i][j]));
        return result;
    }
    glm::mat4 pin(glm::mat4 const& saved,glm::mat4 const& current) const {
        if(!active || current==saved)return current;
        float size=basis(current);
        if(size>factor*32.f)return current; // an unrelated fresh pose
        if(size<factor*.005f)return saved; // hidden parent too, or singular
        auto live=current;
        for(int i=0;i<3;++i)live[i]*=1.f/factor;
        return live;
    }
};

// Every frame the animator first resets each bone's transform from the rest
// transform kept in the same player's rig. A scale written only to the live
// transform is lost there, so hide both. The factor is a power of two and
// comes back out of an animated scale without rounding.
struct RestScale {
    static constexpr float factor=1.f/4096.f;
    glm::vec3 rest{};
    bool active{};
    template<class V> static bool usable(V const& v) {
        for(float x:{v.x,v.y,v.z})if(!(std::abs(x)>=.01f && std::abs(x)<=32.f))return false;
        return true;
    }
    template<class V> static void times(V& v,float by) {v.x*=by;v.y*=by;v.z*=by;}
    static bool hidden(glm::mat4 const& m) {
        float const size=DrawScale::basis(m);
        return size>0.f && size<=factor*32.f;
    }
    template<class V> bool hide(V& stored,V& live) {
        if(!usable(stored) || !usable(live))return false;
        rest={stored.x,stored.y,stored.z};
        times(stored,factor);times(live,factor);
        return active=true;
    }
    // False when the rig was rebuilt meanwhile and already holds fresh values.
    template<class V> bool restore(V& stored,V& live) const {
        if(!active)return false;
        glm::vec3 const small=rest*factor;
        if(stored.x!=small.x || stored.y!=small.y || stored.z!=small.z)return false;
        float const size=std::max({std::abs(live.x),std::abs(live.y),std::abs(live.z)});
        if(size>0.f && size<=factor*32.f)times(live,1.f/factor);
        stored.x=rest.x;stored.y=rest.y;stored.z=rest.z;
        return true;
    }
    // Bone matrices are relative to the bone's own pivot, so scaling the
    // topmost hidden bone leaves its position alone.
    static glm::mat4 pin(glm::mat4 m) {
        if(hidden(m))for(int i=0;i<3;++i)m[i]*=1.f/factor;
        return m;
    }
    // Bones below it inherit the scale and collapse towards it.
    static glm::mat4 follow(glm::mat4 const& root,glm::mat4 const& child) {
        if(!hidden(root) || !hidden(child))return child;
        glm::dmat4 const from(root);
        return glm::mat4(glm::dmat4(pin(root))*glm::inverse(from)*glm::dmat4(child));
    }
};
// The topmost masked bone at or above index, or -1. Scaling a bone and its
// parent would multiply, so only this one is changed.
template<class Parent,class Masked> int hiddenRoot(int index,int count,Parent&& parent,Masked&& masked) {
    int root=-1;
    for(int i=index,steps=0;i>=0 && i<count && steps<count;i=parent(i),++steps)
        if(masked(i))root=i;
    return root;
}
// Armour is posed by the wearer's own leg bones and would shrink with them.
// Bits follow head, chest, legs, feet.
inline bool legHideable(unsigned worn,unsigned hiddenArmor) {
    return !(worn & ~hiddenArmor & 0b1100u);
}
}
