#pragma once
#include "BlockDebrisMesh.h"
#include <span>

namespace physics_pro::smoke::volume {
using debris::Vec;
using debris::Bounds;
struct Options {
    float particleLifetimeSmokeVolumetric=60.f,particleLifetimeVarianceSmokeVolumetric=15.f;
    float particleDespawnTimeSmokeVolumetric=0.f,particleDespawnTimeVarianceSmokeVolumetric=2.5f;
    float smokeVolumeFire=.25f,smokeVolumeBaseScale=.85f,smokeVolumeShadowStrength=.5f;
    float smokeVolumeColorRed=.2f,smokeVolumeColorGreen=.175f,smokeVolumeColorBlue=.15f;
    bool smokeVolumeShadow=true;
    int smokeVolumeQuality2=2;
    bool validVolume() const {
        auto in=[](float f,float high){return f>=0 && f<=high;};
        return in(particleLifetimeSmokeVolumetric,300) && in(particleLifetimeVarianceSmokeVolumetric,30) &&
            in(particleDespawnTimeSmokeVolumetric,100) && in(particleDespawnTimeVarianceSmokeVolumetric,30) &&
            in(smokeVolumeFire,1) && in(smokeVolumeBaseScale,5) && in(smokeVolumeShadowStrength,1) &&
            in(smokeVolumeColorRed,2) && in(smokeVolumeColorGreen,2) && in(smokeVolumeColorBlue,2) &&
            smokeVolumeQuality2>=0 && smokeVolumeQuality2<=4;
    }
    int downsample() const {return 16>>std::clamp(smokeVolumeQuality2,0,4);}
};
inline float fade(float life) {
    // CurveType.Ease_out uses a cubic Bezier with these scalar controls.
    float const t=std::clamp(.5f*life,0.f,1.f),u=1.f-t;
    return .18f*u*u*t+.30f*u*t*t+t*t*t;
}
inline uint32_t scramble(uint32_t n) {
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
    return n;
}
inline float variation(uint32_t id) {
    float const uniform=float(scramble(id^1374496523u)>>8)/16777216.f;
    return std::clamp(1.f+.35f*(2.f*uniform-1.f),.65f,1.55f);
}
struct Puff {
    Vec center,previous;
    float radius,density,light;
    uint32_t id;
    uint8_t sky,block;
};
template<class Row>
Puff describe(Row const& row,Options const& options,float smokeDensity) {
    auto const& p=row.p;
    float const age=std::clamp(1.5f*p.age,0.f,1.f);
    float const crowded=std::clamp((p.average-1.f)/6.f,0.f,1.f);
    float const f=fade(p.life);
    float const radius=age*p.scale*options.smokeVolumeBaseScale*(2.f-f)*(.95f+.1f*crowded);
    float const contribution=56.1f*f*variation(p.id)*(.9f+.55f*crowded)*smokeDensity;
    return {p.p,p.old,radius,contribution,row.light,p.id,row.sky,row.block};
}
inline bool pushOut(Vec& p,Vec& velocity,Bounds box,double radius) {
    Vec delta{};
    for(int k=0;k<3;++k) delta[k]=p[k]-std::clamp(p[k],box.min[k],box.max[k]);
    double const d2=delta.sq();
    if(d2>=radius*radius) return false;
    double distance=0;
    Vec normal{};
    if(d2>1.e-12) {
        distance=std::sqrt(d2);
        normal=delta*(1./distance);
    } else {
        double best=1.e30;
        for(int k=0;k<3;++k) {
            if(p[k]-box.min[k]<best) {best=p[k]-box.min[k];normal={};normal[k]=-1;}
            if(box.max[k]-p[k]<best) {best=box.max[k]-p[k];normal={};normal[k]=1;}
        }
        distance=-best;
    }
    p=p+normal*(radius-distance+1.e-5);
    velocity=velocity-normal*(1.95*std::min(0.,velocity.dot(normal)));
    return true;
}
template<class Visit>
bool displace(Vec& p,double radius,Vec& velocity,double seconds,Visit visit) {
    double const travel=std::max({std::abs(velocity.x),std::abs(velocity.y),std::abs(velocity.z)})*seconds;
    int const n=int(std::clamp(std::ceil(travel/std::max(.01,.75*radius)),1.,4.));
    Vec const half{radius,radius,radius};
    for(int i=0;i<n;++i) {
        p=p+velocity*(seconds/n);
        for(int pass=0;pass<2;++pass) {
            bool collision=false;
            if(!visit(Bounds{p-half,p+half},[&](Bounds b){collision|=pushOut(p,velocity,b,radius);})) return false;
            if(!collision) break;
        }
    }
    return true;
}

struct Cell {
    int x,y,z;
    bool operator==(Cell const&) const=default;
    uint32_t hash() const {return uint32_t(x)*73856093u ^ uint32_t(y)*19349663u ^ uint32_t(z)*83492791u;}
};
inline Cell cell(Vec p) {
    return {int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};
}
inline Vec center(Cell c,double spacing) {return Vec{c.x+.5,c.y+.5,c.z+.5}*spacing;}
inline float noise(Cell at,Cell origin,uint32_t id) {
    Cell const group{(at.x-origin.x)>>2,(at.y-origin.y)>>2,(at.z-origin.z)>>2};
    return .2f+.6f*float(scramble(group.hash()^(id*264435761u))&0x00ffffffu)/16777216.f;
}
inline unsigned deposit(float peak,double normalizedDistanceSquared) {
    if(normalizedDistanceSquared>1 || !(peak>0)) return 0;
    return unsigned(std::min(255.,.5+peak*std::exp(-2.*normalizedDistanceSquared)));
}
inline double extinction(unsigned amount,float density) {
    return std::min(200.,std::min(amount,255u)/255.*std::max(1.f,density*10.f));
}
inline double phase(double cosine) {
    constexpr double pi=3.141592653589793;
    return .84/(4*pi*std::pow(1.16-.8*std::clamp(cosine,-1.,1.),1.5));
}
inline Vec lightDirection() {return Vec{-.4,.5,-.2}.unit();}
struct Sample {
    Vec point,previous,tint;
    double halfWidth,alpha;
    uint8_t sky,block;
};
// A normalized tent for each Beer-Lambert optical depth. The vertex alpha
// provides the exact central value, and the texture resolves its profile.
inline unsigned tile(double alpha) {
    double const depth=-std::log(std::clamp(1.-alpha,1.e-10,1.));
    return unsigned(std::clamp(std::round(std::log2(std::max(depth,.0625)*16.)*2),0.,15.));
}
// The native particle pass applies sky and block light. Modulate its
// white point to approximate v190b's warm mix before the lightmap lookup.
inline Vec fireTint(Vec color,uint8_t block) {
    double const f=std::min<unsigned>(block,15u)/16.;
    double const w=.6*f*f;
    return {color.x,color.y*(1.-.33*w),color.z*(1.-.60*w)};
}
// Linear blending in a shader pack needs the same total transmittance
// after display conversion, even when several cells overlap.
inline double blendAlpha(double alpha,bool linear) {
    return linear?1.-std::pow(std::clamp(1.-alpha,0.,1.),2.2):alpha;
}
inline Vec tint(Sample const& sample,Vec towardEye) {
    static auto const sun=lightDirection();
    auto const gain=phase(-towardEye.dot(sun));
    auto channel=[gain](double c) {return std::clamp(c*gain,0.,1.);};
    return {channel(sample.tint.x),channel(sample.tint.y),channel(sample.tint.z)};
}
struct Stats {
    unsigned seen{},visits{},retries{},compact{},saturated{},shadows{};
    double spacing{};
};
class Field {
    struct Voxel {
        Cell at;
        int next;
        Vec motion{};
        uint32_t amount{};
        float light{};
        uint8_t sky{},block{};
    };
    static constexpr unsigned buckets=8192;
    std::vector<int> heads;
    std::vector<Voxel> voxels;
    std::vector<Puff> puffs;
    double spacing{};
    int find(Cell c) const {
        for(int n=heads[c.hash()&(buckets-1)];n>=0;n=voxels[n].next)
            if(voxels[n].at==c) return n;
        return -1;
    }
    bool add(Cell c,unsigned units,Puff const& p) {
        if(!units) return true;
        int index=find(c);
        if(index<0) {
            if(voxels.size()>=capacity) return false;
            auto& first=heads[c.hash()&(buckets-1)];
            index=int(voxels.size());
            voxels.push_back({c,first});
            first=index;
        }
        auto& v=voxels[index];
        v.motion=v.motion+(p.previous-p.center)*units;
        v.amount+=units;
        if(p.light>=v.light) {v.light=p.light;v.sky=p.sky;v.block=p.block;}
        return true;
    }
    bool build(Stats& stats) {
        heads.assign(buckets,-1);
        voxels.clear();
        unsigned const start=stats.visits;
        for(auto const& p:puffs) {
            Vec const pos=p.center*(1./spacing);
            auto const origin=cell(pos);
            double const radius=p.radius/spacing;
            if(radius<.62) {
                // A subvoxel puff covers only part of the destination cell.
                if(!add(origin,deposit(float(p.density*noise(origin,origin,p.id)*
                       std::min(1.,1.454*radius*radius*radius)),0.),p)) return false;
                ++stats.visits;
                continue;
            }
            auto const half=Vec{radius,radius,radius};
            auto const lo=cell(pos-half),hi=cell(pos+half);
            double const inv=1./(radius*radius);
            for(int z=lo.z;z<=hi.z;++z) for(int y=lo.y;y<=hi.y;++y) for(int x=lo.x;x<=hi.x;++x) {
                if(++stats.visits-start>65536) return false;
                Cell const c{x,y,z};
                double const d2=(center(c,1.)-pos).sq()*inv;
                if(d2>1.) continue;
                if(!add(c,deposit(p.density*noise(c,origin,p.id),d2),p)) return false;
            }
        }
        return true;
    }
    double shadow(Voxel const& v,Options const& options,float density,Stats& stats) const {
        if(!options.smokeVolumeShadow || options.smokeVolumeShadowStrength==0) return 1.;
        double const delta=.75*.35;
        Vec const increment=lightDirection()*delta;
        Vec pos=center(v.at,1.);
        double tau=0;
        for(int i=0;i<16;++i,pos=pos+increment) {
            auto const k=find(cell(pos));
            ++stats.shadows;
            if(k>=0) tau+=extinction(voxels[k].amount,density)*delta*spacing;
            if(tau>6.) break;
        }
        return std::exp(-tau*options.smokeVolumeShadowStrength);
    }
public:
    static constexpr unsigned capacity=4096;
    template<class Row>
    Stats prepare(std::vector<Sample>& out,std::vector<Row> const& rows,Options const& options,float density) {
        Stats stats{};
        out.clear();puffs.clear();
        if(!options.validVolume() || !(density>0 && density<=2) || options.smokeVolumeBaseScale<=0)
            return stats;
        for(auto const& r:rows) {
            if(++stats.seen>6000) break;
            auto p=describe(r,options,density);
            if(p.center.valid() && p.center.sq()<2.e15 && (p.previous-p.center).sq()<64 &&
               p.radius>0 && p.radius<=11 && p.density>0 && p.density<=256 &&
               p.light>=0 && p.light<=1) puffs.push_back(p);
        }
        if(puffs.empty()) return stats;
        spacing=.25*std::sqrt(double(options.downsample()));
        for(;;) {
            if(build(stats)) break;
            ++stats.retries;
            if(stats.retries>=5 || spacing>=2.) {
                // Pathological, widely separated streams get a stratified
                // representative subset. Never render an arbitrary prefix.
                heads.assign(buckets,-1);voxels.clear();
                stats.compact=unsigned(std::min<size_t>(capacity,puffs.size()));
                for(size_t i=0;i<stats.compact;++i) {
                    auto const& p=puffs[(2*i+1)*puffs.size()/(2*stats.compact)];
                    auto const key=cell(p.center*(1./spacing));
                    double const r=p.radius/spacing;
                    add(key,deposit(float(p.density*noise(key,key,p.id)*std::min(1.,1.454*r*r*r)),0.),p);
                }
                break;
            }
            spacing=std::min(2.,spacing*1.6);
        }
        stats.spacing=spacing;
        Vec const color{options.smokeVolumeColorRed,options.smokeVolumeColorGreen,options.smokeVolumeColorBlue};
        out.reserve(voxels.size());
        for(auto const& v:voxels) {
            if(v.amount>=255) ++stats.saturated;
            double const opticalDepth=extinction(v.amount,density)*spacing;
            double const alpha=1.-std::exp(-opticalDepth);
            if(alpha<.005) continue;
            auto const centerPoint=center(v.at,spacing);
            double const light=.9*(.78+1.1*shadow(v,options,density,stats));
            out.push_back({centerPoint,centerPoint+v.motion*(1./v.amount),fireTint(color,v.block)*light,
                           spacing,alpha,v.sky,v.block});
        }
        return stats;
    }
};
}
