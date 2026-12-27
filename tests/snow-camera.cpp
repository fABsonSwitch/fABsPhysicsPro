#include "SnowCamera.h"
#include "SnowTracks.h"
#include <cassert>
#include <iostream>
#include <limits>

namespace st=physics_pro::snow_terrain;
using st::Cell;
using st::Point;
using st::Input;

static bool near(double a,double b,double tolerance=1.e-6) {
    return std::abs(a-b)<tolerance;
}

int main() {
    unsigned cases=0;
    for(int quality:{0,1}) {
        st::Style style{quality};
        int const n=style.resolution();
        Point const down{0.,-7.,0.};
        auto full=[](Cell p){return Input{p[1]==0 ? 8 : 0};};
        st::SnowModulation const noise(n);
        Point const up{0.,1.,0.};
        for(int x=-2;x<=2;++x) for(int z=-2;z<=2;++z) {
            auto height=[&](int y,int8_t a,int8_t b) {
                double const d0=noise.sample(x,y,z,a,false);
                double const d1=noise.sample(x,y+1,z,b,false);
                return (y+.5+d0/(d0-d1))/n;
            };
            auto const above=st::snowCameraRay({(x+.5)/n,3.,(z+.5)/n},down,5.,style,full,&noise);
            auto const below=st::snowCameraRay({(x+.5)/n,-2.,(z+.5)/n},up,5.,style,full,&noise);
            assert(above.complete && above.hit && near(above.point[1],height(n-1,127,-127),.01001));
            assert(below.complete && below.hit && near(below.point[1],height(-1,-127,127),.01001));
        }
        st::SnowModulation const wrong(n==2 ? 4 : 2);
        assert(!st::snowCameraRay({0.,3.,0.},down,5.,style,full,&wrong).complete);
        for(int layers=1;layers<=8;++layers) {
            auto read=[&](Cell p){return Input{p[1]==0 ? layers : 0};};
            double const top=std::ceil(layers*n/8.)/n;
            for(bool smooth:{false,true}) for(bool rounded:{false,true}) for(float thickness:{0.f,.16f,.5f}) {
                style.rounded=rounded;
                style.smooth=smooth;
                style.thickness=thickness;
                double const margin=rounded && smooth ? thickness*(quality==0 ? .75 : .5) : 0.;
                auto const r=st::snowCameraRay({-16.,top+2.123,15.99},down,5.,style,read);
                assert(r.complete && r.hit && r.reads<=20);
                assert(near(r.hitDistance,2.13) && near(r.distance,2.13*(.9-margin)));
                assert(near(r.point[0],-16.) && near(r.point[1],top-.007) && near(r.point[2],15.99));
                ++cases;
            }
        }
        style={quality};
        // Third-person camera cannot move past a nearer vanilla obstacle.
        auto const opaque=st::snowCameraRay({0.,3.,0.},down,.4,style,full);
        assert(opaque.complete && opaque.hit && opaque.distance==.4);
        auto const outside=st::snowCameraRay({0.,6.99,0.},down,8.,style,full);
        assert(outside.complete && !outside.hit && outside.distance==8. && outside.reads<=32);
        auto const last=st::snowCameraRay({0.,6.742,0.},down,8.,style,full);
        assert(last.complete && last.hit && near(last.hitDistance,5.75));
        auto const diagonal=st::snowCameraRay({-1000000.,3.,.25},{3.,-4.,0.},4.,style,full);
        assert(diagonal.complete && diagonal.hit && near(diagonal.hitDistance,2.5,.011));
        assert(near(diagonal.point[0],-999998.5,.01));
        auto const inside=st::snowCameraRay({.5,.5,.5},down,4.,style,full);
        assert(inside.complete && inside.hit && near(inside.hitDistance,.25));
        // A negative crossing over a block boundary, in both travel directions.
        for(int sign:{-1,1}) {
            auto wall=[](Cell p){return Input{p[0]==-17 ? 8 : 0};};
            auto const r=st::snowCameraRay({-16.5-2.62*sign,0.,0.},{double(sign),0.,0.},4.,style,wall);
            assert(r.complete && r.hit && near(r.hitDistance,2.12,.011));
        }
        auto track=physics_pro::snowBlock({0,0,0},8,n);
        for(int i=0;i<n*n*n;++i) track.density[i]=-127;
        auto carve=[&](Cell p){return p==Cell{0,0,0} ? Input{8,&track} : Input{};};
        auto const hole=st::snowCameraRay({.5,3.,.5},down,5.,style,carve);
        assert(hole.complete && !hole.hit && hole.distance==5.);
        auto const noisyHole=st::snowCameraRay({.5,3.,.5},down,5.,style,carve,&noise);
        assert(noisyHole.complete && !noisyHole.hit);
        for(int i=0;i<n*n*n;++i) track.density[i]=0;
        auto const zero=st::snowCameraRay({.5,3.,.5},down,5.,style,carve);
        assert(zero.complete && zero.hit && near(zero.hitDistance,2.+.5/n,.011));
        track.layers=1;
        auto const stale=st::snowCameraRay({.5,3.123,.5},down,5.,style,carve);
        assert(stale.complete && stale.hit && near(stale.hitDistance,2.13));
        auto unloaded=[](Cell p)->std::optional<Input>{
            if(p[1]==2) return {};
            return Input{p[1]==0 ? 8 : 0};
        };
        auto const missing=st::snowCameraRay({.5,4.,.5},down,4.,style,unloaded);
        assert(!missing.complete && !missing.hit && missing.distance==4.);
        double const nan=std::numeric_limits<double>::quiet_NaN();
        for(auto dir:{Point{},Point{nan,0.,0.}}) {
            auto const invalid=st::snowCameraRay({},dir,4.,style,full);
            assert(!invalid.complete && invalid.distance==4. && invalid.reads==0);
        }
        auto const bad=st::snowCameraRay({nan,0.,0.},down,4.,style,full);
        assert(!bad.complete && bad.reads==0);
    }
    std::cout<<cases<<" snow camera presets, third-person ray bounds, trilinear tracks and missing data passed\n";
}
