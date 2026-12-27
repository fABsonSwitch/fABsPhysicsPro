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
        for (int r=1;r<limit;++r) {
            for (int a=0;a<r;++a) {
                int const b=r-a;
                limit=std::min(limit,r+std::min({at(a,b),at(b,-a),at(-a,-b),at(-b,a)}));
                if(limit==r) break;
            }
        }
        result=static_cast<unsigned char>(limit);
        return limit;
    }
};
}
