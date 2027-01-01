#pragma once
#include "PhysicsMenuApi.h"
#include "BreakDefaults.h"
#include <array>
#include <optional>

namespace physics_pro::menu::quick {
enum class Topic : size_t { Mobs,Blocks,Weather,Ocean,Snow,Dynamic,Smoke,Liquids,Cape,Count };
struct Card {
    char const* id;
    char const* name;
    char const* tip;
    char const* labels;
    int64_t last;
};
inline constexpr std::array<Card,size_t(Topic::Count)> cards{{
    {"quick_mobs","Mob deaths",
     "Choose cubes, jointed bodies or shards. Imported defaults use a 4 s lifetime plus up to 3 s variation. Mob overrides remain.",
     "Keep current\0Off\0Blocky (low)\0Ragdoll (low)\0Fractured (low)\0",4},
    {"quick_blocks","Default block debris",
     "Choose cubes, particles, crumbled pieces or shards. Resets default lifetime to 4 s, variation to 3 s and scale to 1. Block overrides remain.",
     "Keep current\0Off\0Blocky (low)\0Particles (low)\0Crumbled (low)\0Fractured (low)\0",5},
    {"quick_weather","Weather and wind",
     "Toggle precipitation physics and wind together. Your renderer and replacement settings stay as they are.",
     "Keep current\0Off\0Particles and wind (low)\0",2},
    {"quick_ocean","Ocean",
     "Waves follow the active shader. Subdivision adds geometry for smoother surfaces. Requires a compatible Arke pack.",
     "Keep current\0Off\0Waves (medium)\0Subdivided (high)\0",3},
    {"quick_snow","Snow terrain",
     "Enable experimental terrain rendering with cubic or smoothly shaded snow. Track preferences stay as they are.",
     "Keep current\0Off\0Cubic (low)\0Rounded (low)\0",3},
    {"quick_dynamic","Dynamic blocks",
     "Toggle moving plants and hanging objects. Keeps all custom block mappings.",
     "Keep current\0Off\0On (low)\0",2},
    {"quick_smoke","Fire and smoke",
     "Toggle block and actor flames. Add pixelated wisps or CPU volume shading. Pixelated turns off extra fire puffs. Requires the effects pack.",
     "Keep current\0Off\0Fire (low)\0Fire and pixel smoke (medium)\0Fire and volume smoke (high)\0",4},
    {"quick_liquids","Liquid streams",
     "Toggle locally simulated streams. Use a stick while crouching. The existing particle budget is preserved.",
     "Keep current\0Off\0On (high)\0",2},
    {"quick_cape","Cape cloth",
     "Toggle cape physics and custom wearable cloth together. Banner, leash and fishing line settings stay as they are.",
     "Keep current\0Off\0On (low)\0",2}
}};

inline constexpr size_t count=std::size(options);
using Preview=std::array<std::optional<double>,count>;
inline size_t index(std::string_view file,std::string_view path) {
    for(size_t i=0;i<count;++i) if(options[i].file==file && options[i].path==path) return i;
    return count;
}

// Build an all-or-nothing list of supported control changes for a card.
// Numbers are UI indices. The normal menu store handles Java ordinal holes.
template<class Fields>
bool plan(Fields const& fields,Topic topic,int64_t choice,Preview& changes) {
    if(size_t(topic)>=cards.size() || choice<0 || choice>cards[size_t(topic)].last) return false;
    if(!choice) return true;
    auto const visible=[&](size_t i){return i<count && fields[i].visible;};
    auto next=changes;
    auto set=[&](char const* file,char const* key,double value){
        size_t const i=index(file,key);
        if(!visible(i) || !options[i].control.accepts(value)) return false;
        next[i]=value;
        return true;
    };
    bool const on=choice!=1;
    bool ok=false;
    switch(topic) {
    case Topic::Mobs: {
        constexpr double codes[]{0,4,1,0,2};
        ok=set("mobs.json","/ragdolls",on);
        if(visible(index("mob-rules.json","/client/mobSettings/Physics Type")))
            ok=ok && set("mob-rules.json","/client/mobSettings/Physics Type",codes[choice]) &&
                set("mob-rules.json","/client/mobSettings/Lifetime",4) &&
                set("mob-rules.json","/client/mobSettings/Lifetime Variance",3);
        else ok=ok && set("mobs.json","/mobPhysicsType",codes[choice]);
        break;
    }
    case Topic::Blocks: {
        constexpr double codes[]{0,3,1,2,4,0};
        ok=set("block-debris.json","/client/blockSettings/Physics Type",codes[choice]) &&
           set("block-debris.json","/client/blockSettings/Lifetime",debris::compact::lifetime) &&
           set("block-debris.json","/client/blockSettings/Lifetime Variance",debris::compact::variance) &&
           set("block-debris.json","/client/blockSettings/Scale",debris::compact::scale);
        break;
    }
    case Topic::Weather:
        ok=set("weather.json","/weatherParticles",on) && set("weather.json","/windPhysics",on);
        break;
    case Topic::Ocean:
        ok=set("config.json","/oceanPhysics",on) && set("ocean-detail.json","/oceanTessellation",choice==3);
        break;
    case Topic::Snow:
        ok=set("snow.json","/snowPhysics",on) && set("snow-render.json","/renderSnow",on) &&
           set("snow-shapes.json","/snowType",choice==2) && set("snow-shapes.json","/snowSmoothShading",choice!=2);
        break;
    case Topic::Dynamic:ok=set("dynamic-blocks.json","/client/vinePhysics",on);break;
    case Topic::Smoke:
        ok=set("fire.json","/fireVfx",on) && set("fire.json","/mobFireVfx",on) &&
           set("smoke.json","/smokeMode",choice>2?double(choice-2):0) &&
           (choice!=3 || set("fire.json","/fireSmokeParticles",0));
        break;
    case Topic::Liquids:ok=set("liquids.json","/liquidPhysics",on);break;
    case Topic::Cape:ok=set("cloth.json","/capePhysics",on);break;
    default:break;
    }
    if(ok) changes=next;
    return ok;
}

enum class Action : int64_t { Apply, Skip, ResetProgress };
struct Draft {
    std::array<int64_t,cards.size()> selection{};
    Action action{};
    bool pendingComplete=true;
    bool finishPending{};
    bool choose(Topic topic,int64_t value) {
        if(size_t(topic)>=cards.size() || value<0 || value>cards[size_t(topic)].last) return false;
        selection[size_t(topic)]=value;
        return true;
    }
    void reset() {selection={};action=Action::Apply;}
    template<class Fields>
    bool preview(Fields const& fields,Preview& result) const {
        result={};
        if(action!=Action::Apply) return action==Action::Skip || action==Action::ResetProgress;
        Preview next{};
        for(size_t i=0;i<cards.size();++i)
            if(!plan(fields,Topic(i),selection[i],next)) return false;
        result=next;
        return true;
    }
    template<class Fields,class Queue>
    bool confirm(Fields& fields,Queue queue) {
        Preview targets{};
        if(!preview(fields,targets)) return false;
        for(size_t i=0;i<count;++i) if(targets[i] && fields[i].value!=*targets[i]) {
            fields[i].value=*targets[i];
            queue(i,fields[i].value);
        }
        pendingComplete=action!=Action::ResetProgress;
        reset();
        finishPending=true;
        return true;
    }
};
}
