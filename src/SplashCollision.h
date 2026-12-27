#pragma once
#include "Wake.h"
#include <array>
#include <optional>
#include <span>

namespace physics_pro::spray {
using Point=std::array<double,3>;
struct Box { Point low{},high{}; };
inline bool valid(Box const& b) {
    for(int i=0;i<3;++i) if(!(b.low[i]<b.high[i] && std::abs(b.low[i])<1.e8 && std::abs(b.high[i])<1.e8)) return false;
    return true;
}
inline bool contains(Box const& outer,Box const& inner) {
    for(int i=0;i<3;++i) if(outer.low[i]>inner.low[i] || outer.high[i]<inner.high[i]) return false;
    return true;
}
inline bool overlaps(Box const& a,Box const& b) {
    for(int i=0;i<3;++i) if(a.high[i]<=b.low[i] || a.low[i]>=b.high[i]) return false;
    return true;
}
inline Box body(Splash const& p,SplashStyle const& style) {
    double const half=style.collisionSize*0.5;
    return {{p.position.x-half,p.position.y,p.position.z-half},
            {p.position.x+half,p.position.y+style.collisionSize,p.position.z+half}};
}
inline Point velocity(Splash const& p) {
    return {p.velocity.x,p.velocity.y,p.velocity.z};
}

inline constexpr int maxLife=19;
inline constexpr int maxShapes=64;
inline constexpr double epsilon=1.e-7;
inline std::optional<Box> sweep(Splash const& p,SplashStyle const& style) {
    if(!finiteSplashVector(p.position) || !finiteSplashVector(p.velocity) ||
       !(style.gravity>=0.f && std::isfinite(style.gravity)) ||
       style.lifetime<=0 || style.lifetime>maxLife) return {};
    auto b=body(p,style);
    if(!valid(b)) return {};
    auto v=velocity(p);
    // Accumulate the upward and downward bounds separately. A clipped rise
    // can leave the drop lower during descent than its free trajectory.
    for(int tick=0;tick<style.lifetime;++tick) {
        v[1]-=0.04*style.gravity;
        for(int i=0;i<3;++i) {
            b.low[i]+=std::min(0.,v[i]);
            b.high[i]+=std::max(0.,v[i]);
            v[i]*=SplashStyle::friction;
        }
    }
    if(!valid(b)) return {};
    return b;
}

inline double clip(Box const& b,int axis,double delta,std::span<Box const> shapes) {
    if(!delta || shapes.empty()) return delta;
    int const u=(axis+1)%3,v=(axis+2)%3;
    for(auto const& solid:shapes) {
        if(std::abs(delta)<epsilon) return 0.;
        if(b.high[u]-epsilon<=solid.low[u] || b.low[u]+epsilon>=solid.high[u] ||
           b.high[v]-epsilon<=solid.low[v] || b.low[v]+epsilon>=solid.high[v]) continue;
        if(delta>0.) {
            double const gap=solid.low[axis]-b.high[axis];
            if(gap>=-epsilon) delta=std::min(delta,gap);
        } else {
            double const gap=solid.high[axis]-b.low[axis];
            if(gap<=epsilon) delta=std::max(delta,gap);
        }
    }
    return std::abs(delta)<epsilon ? 0. : delta;
}

struct Path {
    std::array<Point,maxLife+1> position{}; // relative to the supplied spawn point
    int stopX=0,stopZ=0,ground=0,stalled=0;
    bool changed=false;
};

inline std::optional<Path> predict(Splash const& p,SplashStyle const& style,std::span<Box const> shapes) {
    auto const bound=sweep(p,style);
    if(!bound || shapes.size()>maxShapes) return {};
    for(auto const& box:shapes) if(!valid(box)) return {};
    auto b=body(p,style);
    auto v=velocity(p);
    Path result;
    for(int t=1;t<=style.lifetime;++t) {
        auto& pos=result.position[t];
        pos=result.position[t-1];
        if(result.ground || result.stalled) continue;
        v[1]-=0.04*style.gravity;
        int const first=std::abs(v[0])<std::abs(v[2]) ? 2 : 0;
        bool const test=v[0]*v[0]+v[1]*v[1]+v[2]*v[2]<10000.;
        for(int i:{1,first,2-first}) {
            double const requested=v[i];
            double const moved=test ? clip(b,i,requested,shapes) : requested;
            pos[i]+=moved;
            b.low[i]+=moved;
            b.high[i]+=moved;
            if(moved!=requested) {
                result.changed=true;
                if(i==1) {
                    if(requested<0.) result.ground=t;
                    if(std::abs(requested)>=double(1.e-5f) && std::abs(moved)<double(1.e-5f))
                        result.stalled=t;
                } else {
                    v[i]=0.;
                    (i==0 ? result.stopX : result.stopZ)=t;
                }
            }
        }
        for(auto& value:v) value*=SplashStyle::friction;
    }
    return result;
}

// Only a colliding droplet needs the alternate RP effect. Unblocked axes keep
// the existing closed form. Vertical samples cover any number of ceiling hits.
template<class Set>
void bind(Path const& path,SplashStyle const& style,Set&& set) {
    constexpr char const* yName[]{"variable.fpp_cy1","variable.fpp_cy2","variable.fpp_cy3",
        "variable.fpp_cy4","variable.fpp_cy5","variable.fpp_cy6","variable.fpp_cy7",
        "variable.fpp_cy8","variable.fpp_cy9","variable.fpp_cy10","variable.fpp_cy11",
        "variable.fpp_cy12","variable.fpp_cy13","variable.fpp_cy14","variable.fpp_cy15",
        "variable.fpp_cy16","variable.fpp_cy17","variable.fpp_cy18","variable.fpp_cy19"};
    int const life=std::clamp(style.lifetime,1,maxLife);
    for(int i=1;i<=maxLife;++i) set(yName[i-1],float(path.position[std::min(i,life)][1]));
    int const stop=path.stalled ? path.stalled : life;
    int const tx=std::clamp(path.stopX ? path.stopX : stop,1,life);
    int const tz=std::clamp(path.stopZ ? path.stopZ : stop,1,life);
    set("variable.fpp_ctx",float(tx));
    set("variable.fpp_ctz",float(tz));
    set("variable.fpp_cx",float(path.position[tx][0]));
    set("variable.fpp_cz",float(path.position[tz][2]));
    set("variable.fpp_end",0.05f*float(path.ground ? path.ground : life));
}

// Construct once per level tick. Query accepts (world bounds, addSolid)
// and must report false for unloaded terrain, missing data or rejected shapes.
class Batch {
    struct Region {
        Box extent{};
        std::array<Box,maxShapes> boxes{};
        size_t count=0;
        bool ready=false;
    };
    std::array<Region,8> regions{};
    size_t used=0,particles=0;
public:
    template<class Query>
    std::optional<Path> forecast(Splash const& p,SplashStyle const& style,Query&& query) {
        if(particles>=256) return {};
        ++particles;
        auto const bound=sweep(p,style);
        if(!bound) return {};
        Region* found=nullptr;
        for(size_t i=0;i<used;++i) if(contains(regions[i].extent,*bound)) {
            found=&regions[i];break;
        }
        if(!found) {
            if(used==regions.size()) return {};
            Box search=*bound;
            double volume=1.;
            for(int i=0;i<3;++i) {
                search.low[i]=std::floor(search.low[i])-1;
                search.high[i]=std::ceil(search.high[i])+1;
                double const extent=search.high[i]-search.low[i];
                if(extent>16.) return {};
                volume*=extent;
            }
            if(volume>768.) return {};
            found=&regions[used++];
            found->extent=search;
            bool overflow=false;
            auto append=[&](Box box) {
                if(!valid(box) || found->count>=maxShapes) {overflow=true;return false;}
                found->boxes[found->count++]=box;
                return true;
            };
            found->ready=query(search,append) && !overflow;
        }
        if(!found->ready) return {};
        std::array<Box,maxShapes> relevant{};
        size_t count=0;
        for(size_t i=0;i<found->count;++i) {
            if(overlaps(*bound,found->boxes[i])) relevant[count++]=found->boxes[i];
        }
        if(!count) return Path{};
        return predict(p,style,{relevant.data(),count});
    }
};
}
