#pragma once
#include "SnowApi.h"
#include "SnowEligibility.h"
#include "SnowSettings.h"
#include "Wake.h"
#include <algorithm>
#include <array>
#include <map>
#include <vector>

namespace physics_pro {
using SnowKey = std::array<int,3>;
struct SnowBody {
    Vector low, high;
    double yaw;
    bool player;
    double distance = 0;
};

inline bool validPosition(Vector p) {
    return std::abs(p.x)<INT32_MAX/8 && std::abs(p.y)<INT32_MAX/8 && std::abs(p.z)<INT32_MAX/8;
}

inline double distance2(Vector a, Vector b) {
    auto square=[](double n){return n*n;};
    return square(a.x-b.x)+square(a.y-b.y)+square(a.z-b.z);
}

inline int layerCount(double height) {
    return height >= 0.0625 && height < 1.0625 ? int(std::round(height*8)) : 0;
}

inline FppSnowBlockV1 snowBlock(SnowKey key, int layers, int n) {
    FppSnowBlockV1 b{key[0],key[1],key[2],uint8_t(layers),uint8_t(n),0,0,{}};
    // The reference rounds partially occupied vertical cells up before mapping to signed bytes.
    for(int i=0;i<n*n*n;++i) b.density[i] = layers > (i/(n*n))*(8/n) ? 127 : -127;
    return b;
}

struct RoundBox {
    Vector center, half;
    double sine, cosine, radius;
    explicit RoundBox(SnowBody const& b, int n) :
        center{(b.low.x+b.high.x)*0.5*n-0.5, (b.low.y+b.high.y)*0.5*n-0.5, (b.low.z+b.high.z)*0.5*n-0.5},
        half{(b.high.x-b.low.x)*0.5*n, (b.high.y-b.low.y)*0.5*n, (b.high.z-b.low.z)*0.5*n},
        sine(std::sin(b.yaw)), cosine(std::cos(b.yaw)), radius(0.1*n) {}

    int8_t value(int x,int y,int z) const {
        double const dx=x-center.x, dz=z-center.z;
        double const a=std::abs(dx*cosine-dz*sine)-half.x;
        double const b=std::abs(y-center.y)-half.y;
        double const c=std::abs(dx*sine+dz*cosine)-half.z;
        double const u=std::max(0.,a), v=std::max(0.,b), w=std::max(0.,c);
        double const d=std::sqrt(u*u+v*v+w*w)+std::min(0.,std::max({a,b,c}))-radius;
        return int8_t(127.*std::clamp(d,-1.,1.));
    }
};

class SnowTracks {
    SnowConfig config{};
    Vector eye{};
    uintptr_t level = 0;
    int n = 2;
    std::vector<SnowBody> bodies;
    struct Track {
        FppSnowBlockV1 block;
        snow_terrain::SnowKind kind;
        // Player priority belongs to the current publication, not the carved path forever.
        bool pendingPlayer=false;
        bool matches(snow_terrain::SnowSample sample) const {
            return block.layers==sample.layers && kind==sample.kind;
        }
    };
    std::map<SnowKey,Track> blocks;
    SnowKey cursor{};
    bool dirty = false;
    bool tick = false;

    void erase(SnowKey key) {
        if (blocks.erase(key)) dirty=true;
    }

    template<class Read>
    void carve(SnowBody const& body, Read& read, int& budget) {
        RoundBox const shape(body,n);
        // Prune blocks outside the rotated box plus a one-voxel transition region.
        double const xPad=std::abs(shape.cosine)*shape.half.x+std::abs(shape.sine)*shape.half.z;
        double const zPad=std::abs(shape.cosine)*shape.half.z+std::abs(shape.sine)*shape.half.x;
        // The last voxel in a block is at key*n+n-1.
        auto lower=[&](double p,double pad){return int(std::ceil((p-pad-shape.radius)/n))-1;};
        auto upper=[&](double p,double pad){return int(std::floor((p+pad+shape.radius+1.)/n));};
        int const xEnd=upper(shape.center.x,xPad), yEnd=upper(shape.center.y,shape.half.y), zEnd=upper(shape.center.z,zPad);
        for(int x=lower(shape.center.x,xPad); x<=xEnd; ++x)
        for(int y=lower(shape.center.y,shape.half.y); y<=yEnd; ++y)
        for(int z=lower(shape.center.z,zPad); z<=zEnd; ++z) {
            if (!budget) return;
            --budget;
            SnowKey const key{x,y,z};
            snow_terrain::SnowSample const sample=read(key);
            int const layers=sample.layers;
            if(layers<1 || layers>8) {erase(key);continue;}
            auto i=blocks.find(key);
            if(i!=blocks.end() && !i->second.matches(sample)) {erase(key);i=blocks.end();}
            auto current=i==blocks.end()?snowBlock(key,layers,n):i->second.block;
            bool changed=false;
            for(int j=0;j<n*n*n;++j) {
                if(current.density[j]<=-127) continue;
                int8_t const value=shape.value(x*n+j%n, y*n+j/(n*n), z*n+(j/n)%n);
                if(current.density[j]>value) {
                    changed=true;
                    current.density[j]=value;
                }
            }
            if(!changed) continue;
            bool const player=body.player || (i!=blocks.end() && i->second.pendingPlayer);
            current.priority=player?1:0;
            if(i==blocks.end() && blocks.size()>=FPP_SNOW_MAX_BLOCKS_V1) {
                auto const victim=blocks.upper_bound(cursor);
                blocks.erase(victim==blocks.end()?blocks.begin():victim);
            }
            blocks.insert_or_assign(key,Track{current,sample.kind,player});
            dirty=true;
        }
    }

public:
    bool begin(uintptr_t id, Vector camera, SnowConfig const& c) {
        bodies.clear();
        if (!id || !validPosition(camera) || !validSnow(c) || !c.snowPhysics || !c.snowTracks) {
            *this={};
            dirty=true;
            return false;
        }
        if (level!=id || config.snowQuality!=c.snowQuality) {
            *this={};
            level=id;
            dirty=true;
        }
        config=c;
        eye=camera;
        n=c.snowQuality?4:2;
        tick=!tick;
        return !tick;
    }

    // Level thread only. Call for actual edits, including removal and replacement
    // by the same kind of snow between two polls. The next collect publishes it.
    void invalidate(SnowKey const& key) {erase(key);}

    void consider(SnowBody b,Vector actorPosition) {
        if(!validPosition(actorPosition) || !validPosition(b.low) || !validPosition(b.high) || !std::isfinite(b.yaw) ||
           b.low.x>=b.high.x || b.low.y>=b.high.y || b.low.z>=b.high.z) return;
        if (distance2(actorPosition,eye)>3*config.snowTrackDistance*config.snowTrackDistance) return;
        b.distance=distance2(RoundBox(b,n).center,{eye.x*n,eye.y*n,eye.z*n});
        auto const at=std::upper_bound(bodies.begin(),bodies.end(),b.distance,
            [](double d,SnowBody const& item){return d<item.distance;});
        if(at==bodies.end() && bodies.size()>=size_t(config.snowTrackEntities)) return;
        bodies.insert(at,b);
        if(bodies.size()>size_t(config.snowTrackEntities)) bodies.pop_back();
    }

    void consider(SnowBody b) {
        consider(b,{(b.low.x+b.high.x)*0.5,b.low.y,(b.low.z+b.high.z)*0.5});
    }

    template<class Read>
    void finish(Read&& read,bool shareBudget=false) {
        // Recheck a bounded number of old samples for changed blocks and unloaded chunks.
        size_t const count=std::min<size_t>(blocks.size(),64);
        for(size_t i=0; i<count && !blocks.empty(); ++i) {
            auto current=blocks.upper_bound(cursor);
            if(current==blocks.end()) current=blocks.begin();
            cursor=current->first;
            if(!current->second.matches(read(cursor))) erase(cursor);
        }
        int budget=2048;
        int remaining=int(bodies.size());
        for(auto const& b:bodies) {
            if (!budget) break;
            // Keep extreme AABBs from starving later selected actors. Unused
            // reads stay available to subsequent actors, still in nearest order.
            int available=shareBudget ? budget/remaining : budget;
            budget-=available;
            carve(b,read,available);
            budget+=available;
            --remaining;
        }
    }

    bool collect(std::vector<FppSnowBlockV1>& out) {
        if(!dirty) return false;
        out.clear();
        out.reserve(blocks.size());
        for(auto& item:blocks) {
            out.push_back(item.second.block);
            item.second.pendingPlayer=false;
        }
        dirty=false;
        return true;
    }
};
void publishSnow(std::vector<FppSnowBlockV1>& blocks);
void clearSnow();
}
