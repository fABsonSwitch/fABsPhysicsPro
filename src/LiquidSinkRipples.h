#pragma once
#include "LiquidCollision.h"
#include "SurfaceApi.h"

namespace physics_pro::liquid {
// Match the Java contact merge key and 256 delivered water cells per step.
// Distinct excess keys are dropped in arrival order on this bounded path.
class SinkRipples {
    struct CellSum {BlockKey key;Vector sum;uint32_t count;};
    std::array<CellSum,256> data{};
    size_t size=0;
public:
    void operator()(Contact c,Vector world) {
        if(c.type!=Voxel::Water || !finiteSplashVector(world)) return;
        size_t i=0;
        while(i<size && data[i].key!=c.key) ++i;
        if(i==size) {
            if(size==data.size()) return;
            data[size++]={c.key,world,1};
        } else {
            auto& entry=data[i];
            entry.sum.x+=world.x;entry.sum.y+=world.y;entry.sum.z+=world.z;
            ++entry.count;
        }
    }
    // layer(mean) returns the existing ocean layer's optional surface block Y.
    template<class Layer,class Emit> void drain(Layer&& layer,Emit&& emit) {
        for(size_t i=0;i<size;++i) {
            auto const& g=data[i];
            auto const p=Vector{g.sum.x/g.count,g.sum.y/g.count,g.sum.z/g.count};
            auto y=layer(p);
            if(!y) continue;
            float radius=std::min(1.25f,.35f+.055f*float(std::sqrt(double(g.count))));
            float strength=std::min(.8f,.16f+.085f*float(std::log1p(double(g.count))));
            emit(FppRippleV1{p.x,*y+.8888888,p.z,-strength,radius,.28f,.42f,FPP_RADIAL,0});
        }
        size=0;
    }
};
}
