#pragma once
#include "WaveApi.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

// Portable renderer-side classic ocean math. The v1 CPU contact normal deliberately
// follows Java WaveFunction instead of the fragment program implemented here.
namespace physics_pro::classic {

struct Settings {
    float oceanBaseSpeed=1.f;
    float oceanWaveHeightMultiplier=1.f;
    float oceanHorizontalWaveScale=1.f;
    float oceanDetail=1.f;
    float oceanWeatherClear=0.f, oceanWeatherRain=0.75f, oceanWeatherThunder=0.25f;
    float oceanFoamAmount=0.8f, oceanFoamOpacity=0.5f;
};

inline bool valid(Settings const& c) {
    auto range=[](float x,float lo,float hi){return x>=lo && x<=hi;};
    return range(c.oceanBaseSpeed,0,3) && range(c.oceanWaveHeightMultiplier,0,2) &&
        range(c.oceanHorizontalWaveScale,0.1f,2) && range(c.oceanDetail,0,1) &&
        range(c.oceanWeatherClear,0,3) && range(c.oceanWeatherRain,0,3) &&
        range(c.oceanWeatherThunder,0,3) && range(c.oceanFoamAmount,0,2) && range(c.oceanFoamOpacity,0,2);
}

inline constexpr FppWaveStateV1 initialState{0.,1.f,1.f,1.f,1.f,1.f,0};

// Base Y is relative to the top water block, *before* vertexHeight is added.
inline constexpr float stillVertexY=8.f/9.f-0.001f;
inline float cornerY(float current,float sideA,float sideB,float diagonal) {
    if(sideA>=1.f || sideB>=1.f) return 1.f-0.001f;
    float sum=0.f,n=0.f;
    auto add=[&](float value) {
        if(value<0.f) return;
        float const w=value>=0.8f?10.f:1.f;
        n+=w;
        sum+=w*value;
    };
    if(sideA>0.f || sideB>0.f) {
        if(diagonal>=1.f) return 1.f-0.001f;
        add(diagonal);
    }
    add(current);
    add(sideB);
    add(sideA);
    return n>0 ? sum/n-0.001f : 0.f;
}

// Input is clearance AFTER both shoreline sweeps, not a raw per-column depth.
inline float vertexWeight(int clearance,int range=32,bool flowing=false) {
    if(flowing) return -1.f;
    if(range<=0) return 0.f;
    return 1.f-std::clamp((float(range)+2.f-float(std::clamp(clearance,0,range)))/float(range),0.f,1.f);
}

// Advance once per elapsed simulation interval. The defaults match v1 advance.
// Pass the game's effective interpolated rain and thunder levels in [0,1].
inline bool advance(FppWaveStateV1& s,double dt,float rain,float thunder,Settings const& c={}) {
    if(!valid(c) || !std::isfinite(dt) || dt<0. || s.reserved ||
       !(rain>=0 && rain<=1 && thunder>=0 && thunder<=1 && s.ocean_time>=0. &&
         s.speed_factor>=0 && s.height_factor>=0)) return false;
    float const weather=std::max(0.f,c.oceanWeatherClear+rain*c.oceanWeatherRain+thunder*c.oceanWeatherThunder);
    float const alpha=float(1.-std::exp(-4.*std::min(0.25,dt)));
    auto next=s;
    next.base_speed=c.oceanBaseSpeed;
    next.height_multiplier=c.oceanWaveHeightMultiplier;
    next.horizontal_scale=c.oceanHorizontalWaveScale;
    next.speed_factor+=(0.9f+0.2f*weather-next.speed_factor)*alpha;
    next.height_factor+=(0.7f+0.4f*weather-next.height_factor)*alpha;
    next.ocean_time+=dt*next.speed_factor*next.base_speed;
    if(!std::isfinite(next.ocean_time) || next.ocean_time>std::numeric_limits<float>::max() ||
        !std::isfinite(next.speed_factor) || !std::isfinite(13.f*next.height_multiplier*next.height_factor)) return false;
    s=next;
    return true;
}

inline int pixelBands(float detail) {
    return 13+int(35.f*(std::isfinite(detail)?std::clamp(detail,0.f,1.f):1.f));
}
inline float smooth(float lo,float hi,float x) {
    float const p=std::clamp((x-lo)/(hi-lo),0.f,1.f);
    return p*p*(3.f-2.f*p);
}
// Default vanilla and legacy Iris include paths use blend=1. The modern
// classic path fades only when a distant renderer supplies a positive distance.
inline float distanceBlend(float horizontalCameraDistance,float distantOceanDistance) {
    return distantOceanDistance>0 ? 1.f-smooth(0.5f*distantOceanDistance,0.9f*distantOceanDistance,
                                              horizontalCameraDistance) : 1.f;
}

struct Surface {
    float dx=0,dy=0,dz=0;              // actual vertex displacement, in blocks
    float nx=0,ny=1,nz=0;              // final fragment normal including ripple taps
    float pixelHeight=0;                // shading field, NOT the vertex displacement
    float directionX=0,directionZ=0;    // raw pixel direction before normalization
    float phaseX=0,phaseZ=0;            // warped texture coordinates in anchor-relative blocks
    float oceanNx=0,oceanNy=1,oceanNz=0; // classic shader-pack ocean-only normal
    float crest=0;                     // contribution before foam texture sampling
};

struct RippleTaps {
    // The caller supplies edge-masked samples of the ripple texture. Neighbor
    // distance is min(0.25, max(0.001, 2*range/textureWidth)) in world blocks.
    float left=0,right=0,top=0,bottom=0,step=0.25f;
};
inline float rippleMask(float u,float v) {
    return smooth(0.f,0.035f,std::min({u,v,1.f-u,1.f-v}));
}
inline float rippleStep(float range,int width) {
    return width>0 ? std::clamp(2.f*range/float(width),0.001f,0.25f) : 0.25f;
}

namespace detail {
struct Band {
    float x,z,frequency,speed,weight,divisor,total;
};
inline auto const& table() {
    static auto const bands=[]{
        std::array<Band,48> values{};
        float a=0.f,f=6.f,s=2.f,w=1.f,total=0.f;
        for(auto& b: values) {
            total+=w;
            b={std::sin(a),std::cos(a),f,s,w,std::pow(w,0.75f),total};
            f*=1.18f; s*=1.07f; w*=0.8f; a+=12.f;
        }
        return values;
    }();
    return bands;
}
inline void normal(float x,float y,float z,float& ox,float& oy,float& oz) {
    float const inv=1.f/std::sqrt(x*x+y*y+z*z);
    ox=x*inv; oy=y*inv; oz=z*inv;
}

template<bool Pixel>
inline Surface evaluate(FppWaveStateV1 const& state,double worldX,double worldZ,
    int32_t anchorX,int32_t anchorZ,float weight,float fade,float ripple,float detail,RippleTaps taps) {
    Surface out{};
    if(anchorX==INT32_MAX || anchorZ==INT32_MAX || !std::isfinite(weight) ||
       !std::isfinite(worldX) || !std::isfinite(worldZ) || !std::isfinite(fade) ||
       !std::isfinite(ripple) || !(state.horizontal_scale>0.f)) return out;
    float const t=float(state.ocean_time)*0.45f;
    float const amplitude=13.f*state.height_multiplier*state.height_factor;
    float x=float(worldX-anchorX)*0.035f*state.horizontal_scale;
    float z=float(worldZ-anchorZ)*0.035f*state.horizontal_scale;
    if(!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(t) || !std::isfinite(amplitude)) return out;
    fade=std::clamp(fade,0.f,1.f);
    float const factor=std::max(0.f,weight);
    float const drag=std::clamp(factor*2.f,0.1f,1.f);
    float const rippleHeight=weight<0.f ? 0.f : ripple*0.01f*fade;
    auto const& bands=table();
    int const count=Pixel?pixelBands(detail):13;
    float sum=0,dirX=0,dirZ=0;
    auto height=[&](float total){
        return (sum/total*amplitude*factor-amplitude*factor*0.5f)*fade+rippleHeight;
    };
    for(int i=0;i<count;++i) {
        auto const& b=bands[i];
        float const phase=(x*b.x+z*b.z)*b.frequency+t*b.speed;
        if(!std::isfinite(phase)) return {};
        float const wave=std::exp(std::sin(phase)-1.f);
        float const force=wave*std::cos(phase)*b.weight;
        float const fx=force*b.x, fz=force*b.z;
        if constexpr(Pixel) { dirX+=fx/b.divisor; dirZ+=fz/b.divisor; }
        x-=fx*0.048f*drag;
        z-=fz*0.048f*drag;
        sum+=wave*b.weight;
        if(i==12) out.dy=height(b.total);
    }
    if constexpr(!Pixel) return out;
    auto const total=bands[count-1].total;
    out.pixelHeight=height(total);
    float const divisor=std::pow(total,0.25f);
    out.directionX=-dirX/divisor;
    out.directionZ=-dirZ/divisor;
    out.phaseX=x/state.horizontal_scale/0.035f;
    out.phaseZ=z/state.horizontal_scale/0.035f;
    float const scale=amplitude/13.f*std::max(weight,0.1f);
    normal(out.directionX*(scale*fade),0.6f,out.directionZ*(scale*fade),out.oceanNx,out.oceanNy,out.oceanNz);
    normal(out.directionX*scale,0.6f,out.directionZ*scale,out.nx,out.ny,out.nz);
    if(weight>=0.f) {
        float const sumAbs=std::abs(ripple)+std::abs(taps.left)+std::abs(taps.right)+
                           std::abs(taps.top)+std::abs(taps.bottom);
        float const blend=smooth(0.006f,0.10f,sumAbs)*0.32f;
        float const interval=std::clamp(taps.step,0.001f,0.25f)*2.f;
        float const h=std::max(0.001f,out.ny);
        float const sx=out.nx/h+(taps.left-taps.right)/interval*0.042f*blend;
        float const sz=out.nz/h+(taps.top-taps.bottom)/interval*0.042f*blend;
        normal(sx,1.f,sz,out.nx,out.ny,out.nz);
    }
    out.crest=std::clamp(1.2f*out.pixelHeight*std::pow(std::max(out.ny,0.f),4.f),0.f,1.f);
    if(fade<1.f) normal(out.nx*fade,1.f-fade+out.ny*fade,out.nz*fade,out.nx,out.ny,out.nz);
    return out;
}
}

inline float vertexHeight(FppWaveStateV1 const& state,double worldX,double worldZ,int32_t anchorX,int32_t anchorZ,
                          float weight,float distanceBlend=1.f,float rippleRaw=0.f) {
    return detail::evaluate<false>(state,worldX,worldZ,anchorX,anchorZ,weight,distanceBlend,rippleRaw,0.f,{}).dy;
}
inline Surface sample(FppWaveStateV1 const& state,double worldX,double worldZ,int32_t anchorX,int32_t anchorZ,
                      float weight,float distanceBlend=1.f,float rippleRaw=0.f,float detailLevel=1.f,
                      RippleTaps taps={}) {
    return detail::evaluate<true>(state,worldX,worldZ,anchorX,anchorZ,weight,distanceBlend,rippleRaw,detailLevel,taps);
}
}
