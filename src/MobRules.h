#pragma once
#include "RagdollPolicy.h"
#include "RagdollRoles.h"
#include "BlockDebrisRules.h"
#include <map>
#include <stdexcept>
#include <string>

namespace physics_pro::ragdoll::rules {
// Keep the Java ordinals together. ragdoll::Mode intentionally represents
// only the three articulated branches and must not be used for fragments.
struct Rule {
    unsigned type=5;
    double lifetime=100.,variance=30.;
    int64_t animation=-1;
    bool valid() const {
        return type<=7 && lifetime>=0. && lifetime<=100. && variance>=0. && variance<=30.;
    }
};
struct Choice {
    unsigned type=4;
    Settings settings{};
    policy::Animation animation{};
    debris::Curve curve=debris::Curve::Linear;
    std::optional<roles::Family> family;
    bool enabled() const {return type!=4;}
    bool loose() const {return type>=1 && type<=3;}
    bool articulated() const {return type==0 || type==6 || type==7;}
    bool fractures() const {return type==2 || type==3;}
    policy::Appearance appearance(float remaining) const {
        return policy::appearance(remaining,animation,[&](float t){return debris::progress(curve,t);});
    }
    std::optional<float> duration(float unit) const {
        return enabled()?sampleLifetime(settings,unit,animation.speed):std::nullopt;
    }
    // Java falls back to independent cuboids if no hook supplied a rig.
    // Call only with a complete, drawable capture. Otherwise keep vanilla.
    unsigned effectiveType(bool mapped) const {return articulated() && !mapped?1u:type;}
};

inline bool validKey(std::string_view id) {
    auto const sep=id.find(':');
    return id.size()<=512 && sep!=id.npos && sep>0 && sep+1<id.size() &&
        id.find(':',sep+1)==id.npos && id.substr(0,sep).find('/')==id.npos &&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_./:-")==id.npos;
}
class Book {
    static constexpr size_t entryCap=4096;
    std::map<std::string,Rule,std::less<>> mobs;
    std::map<int64_t,debris::Animation> animations;
    std::map<std::string,roles::Family,std::less<>> mappings;
public:
    bool enabled=true;
    Rule main{0,4.,3.,-1};
    unsigned limit=16;
    float breakForce=1.f,jointBlood=1.f;
    bool valid() const {
        return main.valid() && main.type!=5 && limit>=1 && limit<=256 &&
               breakForce>=0.f && breakForce<=4.f && jointBlood>=0.f && jointBlood<=5.f;
    }
    bool set(std::string_view id,Rule rule) {
        if(!validKey(id) || !rule.valid() || (mobs.size()>=entryCap && !mobs.contains(id))) return false;
        mobs.insert_or_assign(std::string(id),rule);
        return true;
    }
    bool setAnimation(int64_t id,debris::Animation animation) {
        if(id==-1 || unsigned(animation.curve)>5 || unsigned(animation.type)>2 ||
           !(animation.speed>=0.f && animation.speed<=30.f) ||
           (animations.size()>=entryCap && !animations.contains(id))) return false;
        animations.insert_or_assign(id,animation);
        return true;
    }
    // An explicit model-family declaration still requires matching geometry.
    bool setFamily(std::string_view id,roles::Family family) {
        if(!validKey(id) || unsigned(family)>unsigned(roles::Family::Spider) ||
           (mappings.size()>=entryCap && !mappings.contains(id))) return false;
        mappings.insert_or_assign(std::string(id),family);
        return true;
    }
    void resetOverrides() {mobs.clear();}
    Choice lookup(std::string_view id) const {
        if(!enabled || !valid() || !validKey(id)) return {};
        Rule mob;
        if(auto it=mobs.find(id);it!=mobs.end()) mob=it->second;
        Choice out;
        out.type=mob.type==5?main.type:mob.type;
        if(!out.enabled()) return out;
        auto custom=mappings.find(id);
        out.family=custom==mappings.end()?roles::familyOf(id):std::optional{custom->second};
        auto& s=out.settings;
        if(out.articulated()) s.mode=Mode(out.type);
        s.lifetime=mob.lifetime==100.?main.lifetime:mob.lifetime;
        s.variance=mob.variance==30.?main.variance:mob.variance;
        s.mobRagdollLimit=limit;
        s.jointBreakForce=breakForce;
        s.jointBlood=jointBlood;
        auto anim=animations.find(mob.animation);
        if(anim==animations.end()) anim=animations.find(main.animation);
        if(anim!=animations.end()) {
            out.animation={anim->second.speed,policy::AnimationType(anim->second.type)};
            out.curve=anim->second.curve;
        }
        return out;
    }
};

// Layer classification must come from the renderer, not names like "hat".
// The Java mapper removes these feature classes before dispatching hooks.
enum class Layer {
    Base,SkinOverlay,Other,HumanoidArmor,CustomHead,Wings,ItemInHand,Arrow,
    Deadmau5Ears,Cape,SpinAttackEffect,ParrotOnShoulder,BeeStinger,SimpleEquipment
};
inline bool keep(Layer layer,bool nautilusModel=false) {
    return layer==Layer::Base || layer==Layer::SkinOverlay || layer==Layer::Other ||
           (layer==Layer::SimpleEquipment && !nautilusModel);
}

// The range must be oldest-first. A null pointer marks independent fragments,
// special DynamicRagdoll objects or unrelated effects. Retire expired rigs
// first. Java counts active rigs then shortens the first excess entries,
// including an already fading entry at the front.
struct Resident {
    float* remaining{};
    policy::Animation animation{};
    bool kinematic=false;
};
template<class Range,class Project>
size_t fadeExcess(Range& range,unsigned limit,Project project) {
    if(limit<1 || limit>256) return 0;
    size_t active=0;
    for(auto& item:range) {
        Resident const slot=project(item);
        if(slot.remaining && !slot.kinematic && !policy::despawning(*slot.remaining,slot.animation)) ++active;
    }
    size_t changed=0;
    if(active>limit) for(auto& item:range) {
        Resident const slot=project(item);
        if(!slot.remaining) continue;
        auto& value=*slot.remaining;
        float const next=policy::startDespawn(value,slot.animation);
        if(value>next) {value=next;++changed;}
        if(--active==limit) break;
    }
    return changed;
}

// Accept the same parsed nlohmann JSON values as the block settings reader.
// No I/O or JSON dependency in the portable simulation. The caller bounds
// file size/depth before parsing. Reject a malformed set transactionally.
template<class Json>
std::optional<Book> fromJava(Json const& client,Json const& mobs,Json const& animations) {
    try {
        auto integer=[](Json const& v)->int64_t {
            if(!v.is_number_integer() || (v.is_number_unsigned() &&
               v.template get<uint64_t>()>uint64_t(std::numeric_limits<int64_t>::max())))
                throw std::invalid_argument("integer");
            return v.template get<int64_t>();
        };
        auto ordinal=[&](Json const& v,int max)->unsigned {
            auto n=integer(v);
            if(n<0 || n>max) throw std::invalid_argument("ordinal");
            return unsigned(n);
        };
        auto number=[](Json const& v) {
            if(!v.is_number()) throw std::invalid_argument("number");
            return v.template get<double>();
        };
        auto readRule=[&](Json const& obj) {
            return Rule{ordinal(obj.at("Physics Type"),7),number(obj.at("Lifetime")),
                number(obj.at("Lifetime Variance")),integer(obj.at("Animation"))};
        };
        Book book;
        book.main=readRule(client.at("mobSettings"));
        book.limit=ordinal(client.at("mobRagdollLimit"),256);
        book.breakForce=float(number(client.at("jointBreakForce")));
        book.jointBlood=float(number(client.at("jointBlood")));
        auto const& entries=mobs.at("customizedMobs");
        auto const& curves=animations.at("customizedAnimations");
        if(!book.valid() || !entries.is_array() || !curves.is_array() ||
           entries.size()>4096 || curves.size()>4096) return {};
        for(auto const& a:curves) {
            debris::Animation animation{debris::Curve(ordinal(a.at("Animation Curve"),5)),
                float(number(a.at("Despawn Speed"))),debris::Despawn(ordinal(a.at("Type"),2))};
            if(!book.setAnimation(integer(a.at("identifier")),animation)) return {};
        }
        for(auto const& m:entries)
            if(!book.set(m.at("identifier").template get<std::string>(),readRule(m))) return {};
        return book;
    } catch(std::exception const&) {return {};}
}
} // namespace physics_pro::ragdoll::rules
