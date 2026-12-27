#pragma once
#include "SnowTerrain.h"
#include <cmath>

namespace physics_pro::snow_terrain {
struct Face {
    std::array<Point,4> position{};
    Point direction() const {
        Point d{};
        for(int i=0;i<3;++i) {
            int const u=(i+1)%3,v=(i+2)%3;
            auto diff=[&](int a,int b,int axis){return position[a][axis]-position[b][axis];};
            d[i]=diff(2,0,u)*diff(3,1,v)-diff(2,0,v)*diff(3,1,u);
        }
        return d;
    }
};

struct FaceProjection {
    size_t source=0;
    bool flip=false,valid=false;
    unsigned u=0,v=0;
    Point lo{},hi{};
    std::array<unsigned,4> corners{};

    bool set(Face const& face,unsigned axis,int sign,size_t first,Point low,Point high) {
        if(valid) return false;
        u=(axis+1)%3;
        v=(axis+2)%3;
        source=first;
        lo=low;
        hi=high;
        auto const cross=face.direction();
        if(!(std::abs(cross[axis])>0.001)) return false;
        flip=cross[axis]*sign<0.;
        unsigned mask=0;
        for(unsigned i=0;i<4;++i) {
            auto const& p=face.position[i];
            unsigned const x=unsigned(p[u]>(lo[u]+hi[u])*0.5);
            unsigned const y=unsigned(p[v]>(lo[v]+hi[v])*0.5);
            if(std::abs(p[u]-(x?hi[u]:lo[u]))>0.002 || std::abs(p[v]-(y?hi[v]:lo[v]))>0.002) return false;
            unsigned const k=x+2*y;
            mask|=1u<<k;
            corners[k]=i;
        }
        valid=mask==15;
        return valid;
    }

    // A thin layer can occupy a full voxel row. Project the side of the
    // rounded mesh over the available texture instead of clamping an entire
    // quad onto the last texel of a one-eighth-block strip.
    std::array<float,4> weights(Point p, int resolution=0) const {
        if (resolution>0 && (u==1 || v==1) && hi[1]>0.) {
            double height=std::ceil(hi[1]*resolution-0.001)/resolution;
            if (height>0.) p[1]*=hi[1]/height;
        }
        float const x=float(std::clamp((p[u]-lo[u])/(hi[u]-lo[u]),0.,1.));
        float const y=float(std::clamp((p[v]-lo[v])/(hi[v]-lo[v]),0.,1.));
        std::array<float,4> w{};
        w[corners[0]]=(1.f-x)*(1.f-y);
        w[corners[1]]=x*(1.f-y);
        w[corners[2]]=(1.f-x)*y;
        w[corners[3]]=x*y;
        return w;
    }
};

struct SnowFaces {
    std::array<FaceProjection,6> sides{};

    // Accept one axis-aligned unit cube or snow-layer rectangle per side.
    // Unknown geometry, crossed quads and duplicate layers retain stock output.
    bool add(Face const& face,size_t first) {
        Point lo=face.position[0],hi=lo;
        for(auto const& p:face.position) for(int i=0;i<3;++i) {
            if(!(p[i]>=-0.01 && p[i]<=1.01)) return false;
            lo[i]=std::min(lo[i],p[i]);
            hi[i]=std::max(hi[i],p[i]);
        }
        int constant=-1;
        for(int i=0;i<3;++i) {
            if(hi[i]-lo[i]<0.002) {
                if(constant!=-1) return false;
                constant=i;
            } else if(std::abs(lo[i])>0.01 || (i!=1 && std::abs(hi[i]-1.)>0.01)) return false;
        }
        if(constant<0) return false;
        bool const positive=hi[constant]>0.01;
        if(positive && constant!=1 && lo[constant]<0.99) return false;
        auto& side=sides[size_t(2*constant+int(positive))];
        return side.set(face,unsigned(constant),positive?1:-1,first,lo,hi);
    }

    // A track can expose a wall that was culled between two snow blocks.
    // Reuse the snow top's atlas and winding, projecting height onto its
    // missing axis. Ordinary floor and ceiling culling is unchanged.
    FaceProjection const* select(Quad const& q, unsigned* wall=nullptr) const {
        if(wall) *wall=3;
        Face f;
        for(unsigned i=0;i<4;++i) f.position[i]=q[i].position;
        auto const d=f.direction();
        unsigned axis=0;
        if(std::abs(d[1])>std::abs(d[axis])) axis=1;
        if(std::abs(d[2])>std::abs(d[axis])) axis=2;
        if(!(std::abs(d[axis])>1.e-10)) return nullptr;
        auto const& side=sides[2*axis+unsigned(d[axis]>0.)];
        if(side.valid) return &side;
        if(wall && axis!=1 && sides[3].valid) {
            *wall=axis;
            return &sides[3];
        }
        return nullptr;
    }
};
}
