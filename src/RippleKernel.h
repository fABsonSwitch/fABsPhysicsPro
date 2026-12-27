#pragma once
#include "SurfaceApi.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace physics_pro::ripple {
inline constexpr int referenceResolution=2048;
inline constexpr float range=32.f, span=2.f*range, dt=1.f/60.f;
inline constexpr unsigned tailSteps=480;
struct Camera { double x,y,z; };
struct Normal { float x=0,y=1,z=0; };
struct Surface { float height{}; Normal normal{}; };
struct State { float current{}, previous{}; };
enum class Mode { Classic, FFT };

inline float smooth(float t) {
    t=std::clamp(t,0.f,1.f);
    return t*t*(3.f-2.f*t);
}
inline float propagation(float texel) {
    float const ratio=(5.f/60.f)/std::max(texel,.0001f);
    return std::min(.48f,ratio*ratio);
}
inline bool valid(FppRippleV1 const& p) {
    return p.kind<=FPP_BOAT_RIPPLE && std::isfinite(p.x) && std::isfinite(p.y) &&
           std::isfinite(p.z) && p.radius>0.f && std::isfinite(p.radius) &&
           std::isfinite(p.strength) && std::isfinite(p.softness) && std::isfinite(p.width);
}

// d is distance divided by radius. SurfaceApi already supplies signed strength.
inline float profile(FppRippleV1 const& p,float d) {
    if(!(d>=0 && d<=1)) return 0;
    float const spread=std::max(p.softness,.001f);
    float const ring=d-std::max(p.width,.001f);
    float value=std::exp(-d*d/spread)-.58f*std::exp(-ring*ring/(.35f*spread));
    if(p.kind!=FPP_RADIAL) value*=smooth(1.f-d);
    if(p.kind==FPP_BOAT_RIPPLE) value*=1.15f;
    return value*p.strength;
}

// One simultaneous update of two height histories. A zero step only
// reprojects and damps the border. No history may depend on an updated neighbor.
inline State evolve(State old,float neighborSum,float impulse,float speed,float border,bool step) {
    float const current=old.current;
    if(!step) return {current*border,old.previous*border};
    float const next=(current*2.f-old.previous)*.991f + (neighborSum-4.f*current)*speed + impulse*1.35f;
    if(!std::isfinite(next)) return {};
    return {next*border,current*border};
}

// The query receives relative offsets in blocks and returns masked red-channel
// samples. A negative wave factor suppresses both ripple height and slope.
template<class Query>
Surface shade(float texel,Normal base,float factor,float distantBlend,Query&& query) {
    if(!(factor>=0.f)) return {0,base};
    float const d=std::clamp(texel,.001f,.25f);
    float const center=query(0.f,0.f);
    float const l=query(-d,0.f), r=query(d,0.f), t=query(0.f,-d), b=query(0.f,d);
    float const effect=std::abs(center)+std::abs(l)+std::abs(r)+std::abs(t)+std::abs(b);
    float const blend=.32f*smooth((effect-.006f)/(.10f-.006f));
    float const y=std::max(base.y,.001f);
    float const sx=base.x/y+(l-r)/(2.f*d)*.042f*blend;
    float const sz=base.z/y+(t-b)/(2.f*d)*.042f*blend;
    float const norm=std::sqrt(sx*sx+1.f+sz*sz);
    return {center*.01f*distantBlend,{sx/norm,1.f/norm,sz/norm}};
}

// Single active layer, single owner. Float CPU reference, no GPU resources.
// Require an explicit resolution to avoid accidentally allocating a 2048² grid.
class Grid {
    int n;
    float spacing;
    std::vector<State> cells,next;
    std::vector<float> impulses,borders;
    Camera center{};
    float lastTime{},accumulator{};
    unsigned remaining{};
    std::uint64_t sequence{};
    bool consumed{};

    static int checked(int size) {
        if(size<2 || size>referenceResolution) throw std::invalid_argument("Invalid ripple resolution");
        return size;
    }
    State at(int x,int z) const {
        if(x<0 || z<0 || x>=n || z>=n) return {};
        return cells[z*n+x];
    }
    // Pixel centers are integers. Linear clamp-to-edge applies only within UV [0,1].
    State linear(float x,float z) const {
        if(!(x>=-.5f && x<=n-.5f && z>=-.5f && z<=n-.5f)) return {};
        x=std::clamp(x,0.f,float(n-1)); z=std::clamp(z,0.f,float(n-1));
        int const i=int(x), j=int(z);
        auto mix=[](State a,State b,float v) {
            return State{a.current+(b.current-a.current)*v,a.previous+(b.previous-a.previous)*v};
        };
        int const right=std::min(i+1,n-1), down=std::min(j+1,n-1);
        return mix(mix(at(i,j),at(right,j),x-i),mix(at(i,down),at(right,down),x-i),z-j);
    }
    void add(FppRippleV1 const& p,Camera camera) {
        float const x=float(p.x-camera.x), z=float(p.z-camera.z);
        if(std::abs(x)>range+p.radius || std::abs(z)>range+p.radius || std::abs(p.y-camera.y)>100.) return;
        auto index=[&](float v) {return int(std::clamp((v+range)/spacing,0.f,float(n-1)));};
        int const x0=index(x-p.radius),x1=index(x+p.radius),z0=index(z-p.radius),z1=index(z+p.radius);
        for(int j=z0;j<=z1;++j) for(int i=x0;i<=x1;++i) {
            float const dx=((i+.5f)*spacing-range-x)/p.radius;
            float const dz=((j+.5f)*spacing-range-z)/p.radius;
            impulses[j*n+i]+=profile(p,std::sqrt(dx*dx+dz*dz));
        }
    }
    void update(Camera camera,bool inject,bool step) {
        float const shiftX=float(camera.x-center.x)/spacing, shiftZ=float(camera.z-center.z)/spacing;
        float const speed=propagation(spacing);
        bool const fixed=shiftX==0 && shiftZ==0;
        auto read=[&](int i,int j){return fixed ? at(i,j) : linear(i+shiftX,j+shiftZ);};
        for(int j=0;j<n;++j) for(int i=0;i<n;++i) {
            auto const old=read(i,j);
            float const sum=step ? read(i-1,j).current+read(i+1,j).current+
                                   read(i,j-1).current+read(i,j+1).current : 0;
            int const k=j*n+i;
            next[k]=evolve(old,sum,inject ? impulses[k] : 0.f,speed,std::min(borders[i],borders[j]),step);
        }
        cells.swap(next);
        center=camera;
    }
public:
    explicit Grid(int resolution) : n(checked(resolution)),spacing(span/n),
        cells(n*n),next(n*n),impulses(n*n),borders(n) {
        for(int i=0;i<n;++i) borders[i]=smooth((std::min(i,n-1-i)+.5f)/(n*.045f));
    }

    unsigned activeSteps() const {return remaining;}
    float texel() const {return spacing;}
    void reset() {
        consumed=false;
        remaining=0;
        accumulator=0;
        std::fill(cells.begin(),cells.end(),State{});
    }

    // One call per render frame. Assign each impulse to one layer via accepts.
    // Repeated sequences still advance simulation, with no repeated injection.
    template<class Accept>
    unsigned advance(float seconds,Camera camera,FppSurfaceFrameV1 const& frame,Accept&& accepts) {
        if(!std::isfinite(seconds) || !std::isfinite(camera.x) || !std::isfinite(camera.y) ||
           !std::isfinite(camera.z) || frame.ripple_count>FPP_MAX_RIPPLES_V1) return 0;
        bool inject=false;
        if(!consumed || frame.sequence!=sequence) {
            consumed=true;
            sequence=frame.sequence;
            // ProxyOceanLayer adds each impulse to the head of its queue.
            for(auto i=frame.ripple_count;i>0;--i) {
                auto const& p=frame.ripples[i-1];
                if(!valid(p) || !accepts(p)) continue;
                if(!inject) std::fill(impulses.begin(),impulses.end(),0.f);
                inject=true;
                add(p,camera);
            }
        }
        if(!remaining) {
            if(!inject) return 0;
            std::fill(cells.begin(),cells.end(),State{});
            center=camera;
            lastTime=seconds;
            accumulator=0;
        }
        if(inject) remaining=tailSteps;
        accumulator+=std::clamp(seconds-lastTime,0.f,5.f/60.f);
        lastTime=seconds;
        unsigned steps=0;
        while(accumulator>=dt && steps<5) {
            accumulator-=dt;
            update(camera,inject && !steps,true);
            ++steps;
        }
        if(!steps) {
            double const dx=camera.x-center.x,dz=camera.z-center.z;
            if(inject) {update(camera,true,true); ++steps;}
            else if(dx*dx+dz*dz>1.e-6) update(camera,false,false);
        }
        remaining-=std::min(remaining,steps);
        return steps;
    }

    float raw(double x,double z,Mode mode=Mode::Classic) const {
        if(!remaining) return 0;
        float const u=(float(x-center.x)+range)/span, v=(float(z-center.z)+range)/span;
        if(!(u>=0 && u<=1 && v>=0 && v<=1)) return 0;
        float const edge=std::min({u,v,1.f-u,1.f-v});
        float const fade=mode==Mode::Classic ? smooth(edge/.035f) : 1.f;
        return linear(u*n-.5f,v*n-.5f).current*fade;
    }

    Surface sample(double x,double z,Normal base={},float factor=1.f,float distantBlend=1.f,
                   Mode mode=Mode::Classic) const {
        if(!remaining) return {0,base};
        return shade(spacing,base,factor,mode==Mode::Classic?distantBlend:1.f,
                     [&](float dx,float dz){return raw(x+dx,z+dz,mode);});
    }
};
} // namespace physics_pro::ripple
