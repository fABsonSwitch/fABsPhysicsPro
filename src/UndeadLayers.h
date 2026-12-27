#pragma once
#include "RagdollRoles.h"
#include "UndeadApocalypseApi.h"

namespace physics_pro::ragdoll::undead {
inline bool supported(UaPresentationV1 info) {
    return (info.flags&UA_ENTITY) && info.family<=3 &&
           (info.motion==UA_MOTION_VANILLA || info.motion==UA_MOTION_BUNDLED);
}

// A second draw of a bone supplies a texture layer. It must not become
// another body. Keep the actual sampled positions, UVs and texture indices.
struct Layers {
    std::array<std::vector<mesh::Face>,7> sections;
    std::array<Vec,7> pivots{};
    std::array<bool,7> bound{};
    std::array<uint32_t,7> seen{};
    std::vector<mesh::Source> sources;
    bool collect(UaPresentationV1 info,std::span<mesh::Source const> parts) {
        if(!supported(info) || parts.size()>128)return false;
        using namespace roles::detail;
        for(auto const& source:parts) {
            auto name=canonical(roles::Family::Humanoid,source.role);
            bool child=false;
            if(name.empty() && info.motion==UA_MOTION_BUNDLED) {
                child=true;
                if(source.role=="elbow") name="left_arm";
                if(source.role=="elbow2") name="right_arm";
                if(source.role=="knee") name="left_leg";
                if(source.role=="knee2") name="right_leg";
            }
            if(name.empty() && info.family==3) {
                child=true;
                if(source.role=="nose" || source.role=="helmet" || source.role=="brim")name="head";
                if(source.role=="robe" || source.role=="jacket")name="body";
            }
            if(name.empty() || source.faces.empty())return false;
            size_t i=0;
            while(i<human.size() && human[i]!=name)++i;
            if(i==human.size() && name!="hat")return false;
            if(!child) {
                uint32_t const texture=source.faces.front().texture;
                if(texture>=16 || (seen[i]&(1u<<texture)))return false;
                seen[i]|=1u<<texture;
                if(bound[i] && (source.pivot-pivots[i]).sq()>.0001)return false;
                pivots[i]=source.pivot;
                bound[i]=true;
            }
            auto& dest=sections[i];
            dest.insert(dest.end(),source.faces.begin(),source.faces.end());
        }
        for(size_t i=0;i<sections.size();++i) {
            if(!bound[i]) {
                if(i<human.size() || !sections[i].empty())return false;
                continue;
            }
            sources.push_back({i<human.size()?human[i]:"hat",pivots[i],sections[i]});
        }
        return true;
    }
};
}
