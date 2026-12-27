#pragma once
#include "VolumetricSmoke.h"
#include "client/BlockDebrisParticles.h"

namespace physics_pro::smoke::volume {
namespace particles=debris::particles;
inline void append(std::span<Sample const> samples,particles::Build& batch,Vec eye,double partial) {
    batch.faces.reserve(samples.size());
    for(auto const& cell:samples) {
        auto const pos=cell.previous+(cell.point-cell.previous)*partial;
        auto const towardEye=eye-pos;
        if(towardEye.sq()<=1.e-10) continue;
        auto const normal=towardEye.unit();
        auto const right=(std::abs(normal.y)>.999?Vec{0,0,1}:Vec{0,1,0}).cross(normal).unit();
        auto const up=normal.cross(right);
        auto const index=tile(cell.alpha);
        double const x=(index%4u)*32.,y=(index/4u)*32.;
        particles::Sprite s{pos,right,up,normal,tint(cell,normal),cell.halfWidth,cell.halfWidth,
            std::min(.999,cell.alpha),{(x+.5)/128.,(y+.5)/128.},{(x+31.5)/128.,(y+31.5)/128.},
            {},cell.sky,cell.block};
        if(particles::valid(s)) batch.faces.push_back(s);
    }
}
}
