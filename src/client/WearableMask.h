#pragma once
#include "ClothAssignments.h"
#include <glm/mat4x4.hpp>

namespace physics_pro::wearables::masking {
namespace a=cloth::assignments;
// The articulated resource pack also uses secondary joints. Only normalize
// their names for visibility. A peg still pins to the original upper leg.
inline std::string_view part(std::string_view name) {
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
}
