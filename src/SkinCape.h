#pragma once
#include "Cloth.h"
#include <numbers>

namespace physics_pro::cloth {
// The cape starts two pixels behind the body pivot. A chestplate adds a
// pixel to the back and slightly more at the shoulder seams.
inline constexpr double chestCapeGap=1.125/16.;
inline Pose capeAnchor(Pose body,bool chestplate) {
    if(chestplate)body.origin=body.apply({0.,0.,chestCapeGap});
    return body;
}

// The shoulders can turn before the next cloth tick. Keep the collar pinned
// and limit stretch along each one-pixel strip in the animated body's space.
// Corrections stay in this frame and never become simulation velocity.
template<class Emit>
bool drawSkinCape(Simulation const& sim,Pattern const& pattern,Pose const& body,
                  bool armored,double partial,Emit&& emit,bool smooth) {
    std::array<Vec,187> sheet;
    std::array<Vec,11> previous;
    if(pattern.nodes().size()!=sheet.size() || !body.valid())return false;
    double const gap=armored?chestCapeGap:0.;
    double const back=.125+gap;
    constexpr double limit=1.5/16.;
    for(size_t i=0;i<sheet.size();++i) {
        auto& above=previous[i%11];
        if(i<11) {
            above=pattern.nodes()[i].position;
            above.z+=gap;
        } else {
            auto point=sim.position(i,partial);
            if(!point)return false;
            auto local=body.local(*point);
            auto const delta=local-above;
            double const length2=delta.sq();
            if(length2>limit*limit)
                local=above+delta*(limit/std::sqrt(length2));
            if(local.z<back && std::abs(local.x)<=.375 && local.y>=-.0625 && local.y<=.875)
                local.z=back;
            above=local;
        }
        sheet[i]=body.apply(above);
    }
    return sim.draw(partial,emit,smooth,0,nullptr,sheet);
}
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
