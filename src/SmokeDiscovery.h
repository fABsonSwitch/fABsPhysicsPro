#pragma once
#include "Smoke.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace physics_pro::smoke {
// Item numbers grouped by a hashed cell. Cells may share a bucket, so callers
// always repeat their exact test on every candidate. Holds up to 32767.
class CellIndex {
    std::array<int16_t,1024> first;
    std::vector<int16_t> next;
    static size_t slot(int64_t x,int64_t y,int64_t z) {
        auto const n=uint64_t(x)*0x9E3779B97F4A7C15ull^uint64_t(y)*0xC2B2AE3D27D4EB4Full^uint64_t(z)*0x165667B19E3779F9ull;
        return size_t(n>>54);
    }
public:
    void clear() {first.fill(-1);next.clear();}
    void add(int64_t x,int64_t y,int64_t z) {
        auto& head=first[slot(x,y,z)];
        next.push_back(head);
        head=int16_t(next.size()-1);
    }
    template<class Match> bool any(int64_t x,int64_t y,int64_t z,Match match) const {
        for(int i=first[slot(x,y,z)];i>=0;i=next[size_t(i)]) if(match(size_t(i))) return true;
        return false;
    }
};
inline Vec smokeCenter(Source const& s) {return fire(s.kind) || camp(s.kind)?s.p+Vec{.5,.75,.5}:s.p;}
// Is a point within 1.5 blocks of any source? The cells are wider than the
// search, so each axis covers at most two of them.
class NearbySources {
    static constexpr double cell=.25,reach=1.6;
    // Below this many comparisons a plain search is as fast.
    static constexpr size_t worthwhile=4096;
    std::vector<Vec> centers;
    CellIndex index;
    std::span<Source const> all;
    bool indexed{};
    static int64_t at(double v) {return int64_t(std::floor(v*cell));}
public:
    void begin(std::span<Source const> sources,size_t queries) {
        all=sources;
        indexed=sources.size()<=32767 && queries*sources.size()>=worthwhile;
        if(!indexed) return;
        centers.clear();index.clear();
        for(auto const& s:sources) {
            auto const c=smokeCenter(s);
            centers.push_back(c);
            index.add(at(c.x),at(c.y),at(c.z));
        }
    }
    bool contains(Vec p) const {
        if(!indexed) return std::any_of(all.begin(),all.end(),[&](Source const& s){return (smokeCenter(s)-p).sq()<=2.25;});
        for(auto x=at(p.x-reach),x1=at(p.x+reach);x<=x1;++x)
            for(auto y=at(p.y-reach),y1=at(p.y+reach);y<=y1;++y)
                for(auto z=at(p.z-reach),z1=at(p.z+reach);z<=z1;++z)
                    if(index.any(x,y,z,[&](size_t i){return (centers[i]-p).sq()<=2.25;})) return true;
        return false;
    }
};
}
