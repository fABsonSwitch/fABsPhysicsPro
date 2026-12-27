#pragma once
#include "RagdollMesh.h"

namespace physics_pro::ragdoll::roles {
enum class Family {Humanoid,Player,Quadruped,Creeper,Spider};

// Canonical names have static storage. Source.faces still borrows the capture
// until Mesh::bind copies it. Indices always refer to the caller's order.
struct Binding {
    Family family{};
    std::vector<mesh::Source> sources;
    std::vector<Connection> edges;
    bool bind(mesh::Mesh& model,Settings settings={}) const {
        if(family==Family::Spider) return model.bind(edges,sources,settings);
        Layout layout=Layout::Humanoid;
        if(family==Family::Quadruped) layout=Layout::Quadruped;
        if(family==Family::Creeper) layout=Layout::Creeper;
        if(family==Family::Player) layout=Layout::Player;
        // A visible hat is also a fixed visual in the skeleton branch.
        if(family==Family::Humanoid)
            for(auto const& s:sources) if(s.role=="hat") layout=Layout::Player;
        return model.bind(layout,sources,settings);
    }
};

inline std::optional<Family> familyOf(std::string_view id) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(id=="husk" || id=="zombie" || id=="skeleton" || id=="wither_skeleton" ||
       id=="stray" || id=="enderman") return Family::Humanoid;
    if(id=="player") return Family::Player;
    if(id=="pig" || id=="cow" || id=="mooshroom" || id=="sheep") return Family::Quadruped;
    if(id=="creeper") return Family::Creeper;
    if(id=="spider" || id=="cave_spider") return Family::Spider;
    return {};
}

namespace detail {
using Name=std::string_view;
inline constexpr std::array<Name,6> human{"head","body","right_arm","left_arm","right_leg","left_leg"};
inline constexpr std::array<Name,6> four{"head","body","right_front_leg","left_front_leg","right_hind_leg","left_hind_leg"};
inline constexpr std::array<Name,6> layer{"hat","jacket","left_sleeve","right_sleeve","left_pants","right_pants"};
// SpiderModel's filtered Java order, reconstructed from the 26.4 child map.
// The first two links are head -> body0 and body1 -> body0.
inline constexpr std::array<Name,11> spider{
    "head","right_front_leg","right_hind_leg","left_middle_front_leg","body0","body1",
    "left_hind_leg","right_middle_hind_leg","right_middle_front_leg","left_middle_hind_leg","left_front_leg"
};
inline constexpr std::array<Name,8> spiderLeg{
    "right_hind_leg","left_hind_leg","right_middle_hind_leg","left_middle_hind_leg",
    "right_middle_front_leg","left_middle_front_leg","right_front_leg","left_front_leg"
};
inline bool matches(Name raw,Name canonical) {
    size_t i=0;
    for(char c:raw) {
        if(c=='_') continue;
        if(c>='A' && c<='Z') c=char(c-'A'+'a');
        while(i<canonical.size() && canonical[i]=='_') ++i;
        if(i==canonical.size() || c!=canonical[i++]) return false;
    }
    return i==canonical.size();
}
inline Name canonical(Family family,Name raw) {
    if(raw.empty() || raw.size()>128) return {};
    bool const arachnid=family==Family::Spider;
    if(arachnid) {
        for(auto n:spider) if(matches(raw,n)) return n;
        for(size_t i=0;i<spiderLeg.size();++i) {
            char const key[]{'l','e','g',char('0'+i)};
            if(matches(raw,{key,4})) return spiderLeg[i];
        }
        return {};
    }
    if(matches(raw,"torso")) return "body";
    bool const biped=family==Family::Humanoid || family==Family::Player;
    for(auto n:biped?human:four) if(matches(raw,n)) return n;
    if(biped) {
        for(auto n:layer) if((n=="hat" || family==Family::Player) && matches(raw,n)) return n;
    } else {
        if(matches(raw,"leg0") || matches(raw,"hindleg0")) return "right_hind_leg";
        if(matches(raw,"leg1") || matches(raw,"hindleg1")) return "left_hind_leg";
        if(matches(raw,"leg2") || matches(raw,"frontleg0")) return "right_front_leg";
        if(matches(raw,"leg3") || matches(raw,"frontleg1")) return "left_front_leg";
    }
    return {};
}
} // namespace detail

// Explicit-family entry for callers with known model provenance. Failure
// leaves the native death path available. No partial or nearest-name joins.
inline std::optional<Binding> map(Family family,std::span<mesh::Source const> raw) {
    using namespace detail;
    bool const isSpider=family==Family::Spider;
    bool const biped=family==Family::Humanoid || family==Family::Player;
    if(!biped && !isSpider && family!=Family::Quadruped && family!=Family::Creeper) return {};
    if(raw.size()<6 || raw.size()>partCap || (isSpider && raw.size()!=spider.size())) return {};
    Binding result;
    result.family=family;
    result.sources.reserve(raw.size());
    auto index=[&](Name role,unsigned cube=0) {
        for(size_t i=0;i<result.sources.size();++i)
            if(result.sources[i].role==role && result.sources[i].cube==cube) return i;
        return partCap;
    };
    for(auto part:raw) {
        part.role=canonical(family,part.role);
        if(part.role.empty() || part.cube>=partCap || index(part.role,part.cube)!=partCap) return {};
        if(part.cube && (isSpider || std::find(layer.begin(),layer.end(),part.role)!=layer.end())) return {};
        result.sources.push_back(part);
    }
    if(isSpider) {
        for(auto name:spider) if(index(name)==partCap) return {};
        auto const root=index(spider[4]);
        for(size_t i:std::array<size_t,10>{0,5,1,2,3,6,7,8,9,10})
            result.edges.push_back({index(spider[i]),root,false,false,i!=0 && i!=5});
    } else {
        for(auto name:biped?human:four) if(index(name)==partCap) return {};
        for(auto const& part:result.sources) if(part.cube && index(part.role,part.cube-1)==partCap) return {};
    }
    return result;
}
inline std::optional<Binding> map(std::string_view type,std::span<mesh::Source const> raw) {
    auto family=familyOf(type);
    if(!family) return {};
    return map(*family,raw);
}
} // namespace physics_pro::ragdoll::roles
