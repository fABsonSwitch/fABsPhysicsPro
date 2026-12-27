#pragma once
#include "Cloth.h"
#include <numbers>

namespace physics_pro::cloth {
// Ten pixels across and sixteen down, hinged at the back of the torso.
// Store model UVs here. The renderer flips V once when sampling the cape.
inline std::shared_ptr<Pattern const> skinCapePattern() {
    std::array<Node,187> nodes{};
    std::array<Face,160> faces{};
    constexpr double tilt=10.*std::numbers::pi/180.;
    auto corner=[](int x,int y) {
        return Corner{uint32_t(y*11+x),float(.171773-.01559289*x),float(.968608-.03118579*y)};
    };
    for(int y=0;y<=16;++y) for(int x=0;x<=10;++x) {
        float const flex=y==0 ? 0.f : 1.f;
        nodes[y*11+x]={{(x-5)/16.,std::cos(tilt)*y/16.,.125+std::sin(tilt)*y/16.},flex,flex};
        if(x<10 && y<16)
            faces[y*10+x].corners={corner(x,y),corner(x+1,y),corner(x+1,y+1),corner(x,y+1)};
    }
    auto pattern=std::make_shared<Pattern>();
    if(!pattern->define(nodes,faces)) return {};
    return pattern;
}
}
