#include "OceanTile.h"
#include "OceanMask.h"
#include <cassert>
#include <cstdio>

using namespace physics_pro::classic;
int main() {
    OceanTile tile;
    for(int y : {-64,-43,0,62,126,319}) {
        for(int depth : {1,2,11,32,40}) for(int roof : {1,2,8,32,36}) {
            auto check=[](int p){assert(p>=-64 && p<320);};
            int const result=columnClearance(y,-64,320,
                [&](int p){check(p);return p>y-depth;},
                [&](int p){check(p);return p<y+roof;});
            int const expected=std::min({32,depth,y+65,y+roof>=320?32:roof==1?0:roof});
            assert(result==expected);
        }
        tile.begin(7,-16,y,-16);
        assert(tile.clearance(-16,-16,[&](int,int h,int){assert(h==y);return 10;})==10);
    }
    int compared=0;
    for (int seed=0;seed<10;seed++) {
        auto read=[&](int x,int y,int z) {
            if(seed==0) return 32;
            if(seed==1) return std::clamp(std::abs(x-1),0,32);
            unsigned const v=unsigned(x)*137983u+unsigned(z)*114529u+unsigned(y)*71u;
            return v%unsigned(6*seed)==1u ? int((v>>8)%19) : 32;
        };
        OceanMask mask;
        mask.update(0,0,62,40,read);
        for(int x0:{-32,-16,0,16}) for(int z0:{-32,-16,0,16}) {
            int reads=0;
            for(int i=0;i<256;++i) {
                int const x=x0+(i*71)%16,z=z0+((i*71)%256)/16;
                tile.begin(1,x,62,z);
                for(int dx:{0,1}) for(int dz:{0,1}) {
                    int const depth=tile.clearance(x+dx,z+dz,[&](int a,int y,int b){
                        ++reads;
                        return read(a,y,b);
                    });
                    if (depth!=mask.filteredClearance(x+dx,z+dz)) {
                        std::printf("Mismatch seed %d at (%d,%d) got %d expected %d raw %d\n",seed,
                                    x+dx,z+dz,depth,mask.filteredClearance(x+dx,z+dz),read(x+dx,62,z+dz));
                        return 1;
                    }
                    ++compared;
                }
            }
            assert(reads<=81*81);
            // No extra halo reads outside the union of radius-31 diamonds.
            if(seed==0) assert(reads==4257);
        }
    }
    // Revisit the same section with a shallow pass between two deep ones.
    // A strip discovered on the first pass must never leak into the third.
    for(int depth:{32,2,14,32}) {
        for(int z=0;z<16;++z) for(int x=0;x<16;++x) {
            tile.begin(1,x,62,z);
            assert(tile.clearance(x,z,[&](int,int,int){return depth;})==depth);
        }
    }
    tile.begin(1,0,62,0);
    assert(tile.clearance(0,0,[](int,int,int){return 32;})==32);
    tile.begin(1,0,62,0);
    assert(tile.clearance(0,0,[](int,int,int){return 0;})==0);
    std::printf("%d corner comparisons passed, including shared edges and negative coordinates.\n",compared);
}
