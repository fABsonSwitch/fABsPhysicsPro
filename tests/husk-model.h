#pragma once
#include "Fire.h"
#include "FireParts.h"
#include <vector>
// Unposed cubes in model pixels. The jointed husk has eight slices, each .006
// narrower than the last, in both elbows, both knees and the waist.
namespace husk {
using physics_pro::debris::Vec;
using physics_pro::flames::Rest;
inline Rest cube(double x,double y,double z,double w,double h,double d) {return {{x,y,z},{x+w,y+h,z+d}};}
inline std::vector<Rest> plain(bool hat=false) {
    std::vector<Rest> r{cube(-4,12,-2,8,12,4),cube(-4,24,-4,8,8,8),cube(-8,12,-2,4,12,4),cube(4,12,-2,4,12,4),
                        cube(-3.9,0,-2,4,12,4),cube(-.1,0,-2,4,12,4)};
    if(hat) r.push_back(cube(-4.5,23.5,-4.5,9,9,9));
    return r;
}
inline std::vector<Rest> jointed(bool hat=true) {
    std::vector<Rest> r{cube(-4,17.82355,-2,8,6.176,4),cube(-3.988,12,-1.988,7.976,5.824,3.976)};
    auto slices=[&](double x,double y,double w,double z) {
        for(int i=0;i<8;++i) {
            auto part=cube(x+.008+.003*i,y,z,w-.016-.006*i,.775,3.894);
            part.turned=i!=0; // the pack rotates each slice by 22.5 degrees
            r.push_back(part);
        }
    };
    slices(-4,17.4363,8,-1.962);
    r.push_back(cube(-4,24,-4,8,8,8));
    if(hat) r.push_back(cube(-4.5,23.5,-4.5,9,9,9));
    for(double x:{-8.,4.}) {
        r.push_back(cube(x,17.49683,-2,4,6.503,4));
        slices(x,17.10958,4,-1.962);
        r.push_back(cube(x+.012,12,-1.988,3.976,5.497,3.976));
        r.push_back(cube(x+.004,17.47183,-.04014,3.992,3.05,2.021));
    }
    for(double x:{-3.9,-.1}) {
        r.push_back(cube(x,6.18274,-2,4,5.817,4));
        slices(x,5.79549,4,-1.96219);
        r.push_back(cube(x+.012,0,-1.988,3.976,6.183,3.976));
        r.push_back(cube(x+.004,6.18274,-2.01133,3.992,3,1.996));
        r.push_back(cube(x+.006,6.18274,-2.00933,3.988,1,1));
    }
    return r;
}
// The same steps as the client: world boxes in limb order.
inline physics_pro::flames::Body body(std::vector<Rest> const& rest,bool group,double scale=1.) {
    physics_pro::flames::Body out{42,{}};
    double const u=scale/16.;
    auto part=[&](Rest const& c) {
        auto const h=(c.hi-c.lo)*(.5*u);
        return physics_pro::flames::Part{(c.lo+c.hi)*(.5*u)+Vec{0,70,0},{h.x,0,0},{0,h.y,0},{0,0,h.z}};
    };
    if(!group) {for(auto const& c:rest) out.parts.push_back(part(c));return out;}
    auto const plan=physics_pro::flames::limbs(rest);
    for(size_t id=0;id<plan.half.size();++id) {
        out.limbs.push_back(0);
        for(size_t i=0;i<rest.size();++i) if(plan.limb[i]==int(id)) {
            auto p=part(rest[i]);
            if(plan.half[id]>rest[i].half()*1.0001) p.limb=plan.half[id]*u;
            out.parts.push_back(p);
            ++out.limbs.back();
        }
    }
    return out;
}
}
