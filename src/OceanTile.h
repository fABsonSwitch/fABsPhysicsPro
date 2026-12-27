#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace physics_pro::classic {
// Bedrock's upper build limit is exclusive. Air beyond that limit is clear.
template<class Water,class Air>
int columnClearance(int y,int bottom,int top,Water&& water,Air&& air) {
    if (y<bottom || y>=top || (y+1<top && !air(y+1))) return 0;
    for(int i=1;i<32;++i) {
        if (y-i<bottom || !water(y-i) || (i>1 && y+i<top && !air(y+i))) return i;
    }
    return 32;
}

// A meshing task visits a 16x16 section in an unspecified order. Cache the
// minimum Manhattan distance to any obstruction, including its vertical cost.
// No world references survive the call. Use a separate instance per worker.
class OceanTile {
    static constexpr int side = 16, range = 32, span = 2*range + side + 1;
    int originX{},originZ{},layer{};
    std::uintptr_t owner{};
    std::array<unsigned,side> rows{};
    std::array<unsigned char,span*span> columns{};
    // Each entry certifies a horizontal search for one vertex X and world row.
    // A later vertex on the same X can extend the radius without rescanning it.
    struct Strip { unsigned char radius, best; };
    bool stripsReady{};
    std::array<Strip,span*(side+1)> strips{};
    std::array<unsigned char,(side+1)*(side+1)> corners{};
public:
    void begin(std::uintptr_t region,int x,int y,int z) {
        int const i=x&15,j=z&15;
        if (!owner || owner!=region || originX!=x-i || originZ!=z-j ||
            layer!=y || (rows[j] & (1u<<i))) {
            owner=region;
            originX=x-i; originZ=z-j; layer=y;
            rows.fill(0);
            columns.fill(255);
            stripsReady=false;
            corners.fill(255);
        }
        rows[j]|=1u<<i;
    }
    template<class Read>
    int clearance(int x,int z,Read&& read) {
        int const i=x-originX,j=z-originZ;
        if (i<0 || j<0 || i>side || j>side) return 0;
        auto& result=corners[j*(side+1)+i];
        if(result<=range) return result;
        auto at=[&](int dx,int dz) -> int {
            auto& c=columns[(j+range+dz)*span+i+range+dx];
            if(c==255) c=static_cast<unsigned char>(std::clamp(read(x+dx,layer,z+dz),0,range));
            return c;
        };
        int limit=at(0,0);
        // Adjacent exact values bound the new clearance to within one.
        int bound=range+1,lower=0;
        auto neighbour=[&](int u,int v) {
            int const m=corners[v*(side+1)+u];
            if(m<=range) {
                bound=std::min(bound,m);
                lower=std::max(lower,m-1);
            }
        };
        if(limit>3) {
            if(i) neighbour(i-1,j);
            if(j) neighbour(i,j-1);
            if(i<side) neighbour(i+1,j);
            if(j<side) neighbour(i,j+1);
            limit=std::min(limit,bound+1);
        }
        if(limit==lower) return result=static_cast<unsigned char>(limit);
        // Preserve nearest-first probing on sparse surfaces without adjacent data.
        if(bound>range || limit<=3) {
            for (int r=1;r<limit;++r) {
                for (int a=0;a<r;++a) {
                    int const b=r-a;
                    limit=std::min(limit,r+std::min({at(a,b),at(b,-a),at(-a,-b),at(-b,a)}));
                    if(limit==r) break;
                }
            }
            return result=static_cast<unsigned char>(limit);
        }
        if(!stripsReady) {
            strips.fill({0,range});
            stripsReady=true;
        }
        auto row=[&](int dz,int distance) {
            auto& strip=strips[(j+range+dz)*(side+1)+i];
            int best=strip.best,dx=strip.radius;
            if(!dx) {
                best=at(0,dz);
                dx=1;
            }
            for(;dx<std::min(best,limit-distance);++dx)
                best=std::min(best,dx+std::min(at(dx,dz),at(-dx,dz)));
            strip={static_cast<unsigned char>(dx),static_cast<unsigned char>(best)};
            limit=std::min(limit,best+distance);
        };
        if(limit>1) row(0,0);
        for(int r=1;r<limit;++r) {
            row(r,r);
            if(r<limit) row(-r,r);
        }
        result=static_cast<unsigned char>(limit);
        return limit;
    }
};
}
