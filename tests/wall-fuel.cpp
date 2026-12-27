// Fuel of floor, wall and ceiling fire against v190b's
// FireParticleSimulation.updateFuelAndTemperature and FireFace tangents.
#include "Fire.h"

#include <cmath>
#include <cstdio>
#include <span>
#include <vector>
using namespace physics_pro;
using debris::Vec;
static int failures=0;
#define CHECK(x) do {if(!(x) && ++failures<=8) std::printf("FAILED line %d: %s\n",__LINE__,#x);} while(0)

// Direction ordinals: down, up, north -z, south +z, west -x, east +x.
struct Cell {int x,y,z;};
constexpr Cell sides[]{{0,-1,0},{0,1,0},{0,0,-1},{0,0,1},{-1,0,0},{1,0,0}};
constexpr char const* names[]{"ceiling","floor","north","south","west","east"};
constexpr int plane[6][4]{{4,5,2,3},{4,5,2,3},{4,5,0,1},{4,5,0,1},{0,1,2,3},{0,1,2,3}};

static smoke::Settings quiet() {smoke::Settings s;s.smokeMode="OFF";return s;}
static double first(flames::Domain& d,smoke::Source const& s,unsigned blocked) {
    int const x=int(s.p.x),y=int(s.p.y),z=int(s.p.z);
    auto solid=[&](Vec p) {
        for(int i=0;i<6;++i) if((blocked>>i&1) && int(std::floor(p.x))==x+sides[i].x &&
            int(std::floor(p.y))==y+sides[i].y && int(std::floor(p.z))==z+sides[i].z) return true;
        return false;
    };
    d.tick(s.p,std::span<smoke::Source const>(&s,1),quiet(),false,solid);
    for(auto const& p:d.particles()) if(flames::flame(p.type)) return p.fuel;
    return -1;
}
int main() {
    int cases=0;
    double worst=0;
    for(int face=0;face<6;++face) {
        double most=0;
        for(unsigned blocked=0;blocked<64;++blocked) for(int place=0;place<3;++place) {
            smoke::Source s{smoke::Kind::Fire,{double(place*5),70.+place,double(place*3)}};
            s.fireNormal=uint8_t(face);
            int open=0;
            for(int side:plane[face]) open+=!(blocked>>side&1);
            double const phase=s.p.x*.73+s.p.y*1.17+s.p.z*.43+face*1.91;
            double const target=std::min(1.,std::max(.22,.48+open*.085+(face==1?.12:0)+
                (.5+.5*std::sin(.025*1.69*.58+phase)-.5)*.14));
            // A new face takes one step of a full second. FireFace starts at .72.
            double const want=.72+(target-.72)*(1-std::exp(-2.4));
            flames::Domain d;
            double const got=first(d,s,blocked);
            most=std::max(most,std::abs(got-want));++cases;
            CHECK(std::abs(got-want)<1e-5);
        }
        worst=std::max(worst,most);
        std::printf("%-8s largest fuel error %.6f\n",names[face],most);
    }
    std::printf("%d faces and surroundings, largest error %.6f\n",cases,worst);

    // A low slab above the wall flame blocks fuel even if the centre is clear.
    {
        smoke::Source wall{smoke::Kind::Fire,{0,70,0}};
        wall.fireNormal=2;
        flames::Domain a,b;
        auto slab=[](Vec p,bool fuelProbe=false){return fuelProbe && p.y>=71;};
        a.tick({0,70,0},std::span<smoke::Source const>(&wall,1),quiet(),false,slab);
        double const expected=first(b,wall,1u<<1);
        CHECK(!a.particles().empty() && std::abs(a.particles().front().fuel-expected)<1e-5);
    }
    // From placement to flames: fire on the side of a block, then under one.
    for(int host=1;host<6;++host) {
        std::vector<smoke::Source> out;
        flames::faces({smoke::Kind::Fire,{0,70,0}},false,[&](Vec p) {
            return p.x==sides[host].x && p.y==70+sides[host].y && p.z==sides[host].z;
        },[&](smoke::Source const& s){out.push_back(s);});
        CHECK(out.size()==1);
        double sum=0;long count=0;
        flames::Domain d;
        auto solid=[&](Vec p){return int(std::floor(p.x))==sides[host].x && int(std::floor(p.y))==70+sides[host].y && int(std::floor(p.z))==sides[host].z;};
        for(int i=0;i<3000;++i) {
            d.tick({0,70,0},out,quiet(),false,solid);
            if(i>200) for(auto const& p:d.particles()) if(flames::flame(p.type)) {sum+=p.fuel;++count;}
        }
        std::printf("Attached to the %-7s mean fuel %.3f, v190b 0.820\n",host==1?"ceiling":names[host],sum/double(count));
        CHECK(std::abs(sum/double(count)-.82)<.02);
    }
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
