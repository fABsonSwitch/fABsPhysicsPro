#pragma once
#include "SnowTerrain.h"

namespace physics_pro::snow_terrain {
struct SnowCameraResult {
    double distance{};   // Clamped third-person boom length in blocks.
    bool hit{};          // A density crossing exists, even behind a nearer vanilla obstruction.
    bool complete{};     // False means retain the original camera result.
    double hitDistance{};
    Point point{};
    unsigned reads{};
};

namespace detail {
// Only cache this ray. The caller's track snapshot must stay alive until return.
// A 4x4x4 direct-mapped cache separates all corners of each trilinear sample.
template<class Read>
struct SnowRayField {
    struct Entry {Cell key{}; Input value{}; bool known=false;};
    Read const& read;
    int n;
    SnowModulation const* modulation;
    std::array<Entry,64> cache{};
    unsigned reads=0;

    std::optional<float> voxel(Cell p) {
        Cell const global=p;
        Cell key{};
        unsigned slot=0;
        for(int i=0;i<3;++i) {
            key[i]=blockAt(p[i],n);
            p[i]-=key[i]*n;
            slot=slot*4+(unsigned(key[i])&3u);
        }
        auto& e=cache[slot];
        if(!e.known || e.key!=key) {
            ++reads;
            std::optional<Input> const value=read(key);
            if(!value || value->layers<0 || value->layers>8) return {};
            e={key,*value,true};
            if(!e.value.layers || !validTrack(e.value.track,key,n,e.value.layers))
                e.value.track=nullptr;
        }
        int8_t const original=e.value.layers>p[1]*(8/n) ? 127 : -127;
        int8_t const density=e.value.track ? e.value.track->density[p[0]+n*(p[2]+n*p[1])] : original;
        if(density<-127) return {};
        return (modulation ? modulation->fromSnapshot(global[0],global[1],global[2],original,density) :
                density)/127.f;
    }

    std::optional<float> density(Point const& position) {
        // Java interpolates float coordinates local to each 16-block section.
        // Use floor division at negative boundaries to match the terrain mesh.
        Cell base{};
        float fraction[3]{};
        int const extent=n*16;
        for(int i=0;i<3;++i) {
            int const origin=int(std::floor(position[i]/extent))*extent;
            float const local=float(position[i]-origin);
            int const lower=int(std::floor(local));
            base[i]=origin+lower;
            fraction[i]=local-float(lower);
        }
        float d[8]{};
        for(int i=0;i<8;++i) {
            auto const value=voxel({base[0]+(i&1),base[1]+((i>>1)&1),base[2]+(i>>2)});
            if(!value) return {};
            d[i]=*value;
        }
        for(int axis=0,width=4;axis<3;++axis,width/=2)
            for(int i=0;i<width;++i) d[i]=d[2*i]+(d[2*i+1]-d[2*i])*fraction[axis];
        return d[0];
    }
};
}

// eye is the third-person pivot after any boat/entity offset. backward is
// the direction from the pivot toward the desired camera, not a world point.
// Call only for a confirmed third-person camera ray on a read-safe snapshot.
template<class Read>
SnowCameraResult snowCameraRay(Point eye,Point backward,double originalDistance,Style style,Read const& read,
                               SnowModulation const* modulation=nullptr) {
    SnowCameraResult result{originalDistance};
    if(!style.valid() || !(originalDistance>0.) || !std::isfinite(originalDistance)) return result;
    double const length=std::hypot(backward[0],backward[1],backward[2]);
    if(!(length>1.e-10) || !std::isfinite(length)) return result;
    int const n=style.resolution();
    if(modulation && !modulation->matches(n)) return result;
    Point start{};
    for(int i=0;i<3;++i) {
        if(!(std::abs(eye[i])<INT32_MAX/8.)) return result;
        start[i]=eye[i]*n-.5;
        backward[i]/=length;
    }
    Point at=start;
    auto advance=[&](double blocks) {
        for(int i=0;i<3;++i) at[i]+=backward[i]*(blocks*n);
    };
    detail::SnowRayField<Read> field{read,n,modulation};
    auto sample=[&] {
        auto const value=field.density(at);
        result.reads=field.reads;
        return value;
    };
    // v190b IWorld.castFastLevelRay checks [0,6), then resamples the last
    // quarter block, inclusive. If already inside it also checks behind zero.
    for(int step=0;step<24;++step) {
        auto const coarse=sample();
        if(!coarse) return result;
        if(*coarse>=0.f) {
            advance(-.25);
            for(int fine=0;fine<=25;++fine) {
                auto const value=sample();
                if(!value) return result;
                if(*value>=0.f) break;
                advance(.01);
            }
            double squared=0.;
            for(int i=0;i<3;++i) {
                double const delta=at[i]-start[i];
                squared+=delta*delta;
                result.point[i]=(at[i]+.5)/n;
            }
            result.hitDistance=std::sqrt(squared)/n;
            result.distance=style.cameraLimit(originalDistance,result.hitDistance);
            result.hit=true;
            break;
        }
        advance(.25);
    }
    result.complete=true;
    return result;
}
}
