// Burning mobs against v190b: MobFireRenderCollector.capture and
// FireParticleSimulation.spawnMobFromBudgets, drainMobBudget, placeOnMobCube,
// initializeMobFlame and initializeMobSpark, restated here.
#include "Fire.h"
#include <cmath>
#include <cstdio>
#include <vector>
using namespace physics_pro;
using debris::Vec;
static int failures=0;
#define CHECK(x) do {if(!(x) && ++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);} while(0)
static double dot(Vec a,Vec b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
static double len(Vec a) {return std::sqrt(dot(a,a));}

// Cubes of different size, each turned about two axes, far enough apart to tell.
static flames::Body mob(size_t count) {
    flames::Body out{42,{}};
    for(size_t i=0;i<count;++i) {
        double const a=.37*double(i),b=.61*double(i),h[]{.1+.01*double(i%7),.375,.125+.02*double(i%3)};
        Vec const x{std::cos(a),0,std::sin(a)},y0{0,1,0},z{-std::sin(a),0,std::cos(a)};
        Vec const y=y0*std::cos(b)+z*std::sin(b),w=z*std::cos(b)-y0*std::sin(b);
        out.parts.push_back({{double(i%8)*2.-7,70+double(i/8)*2.,0},x*h[0],y*h[1],w*h[2]});
    }
    return out;
}
struct Run {double rate[4]{};std::vector<long> perPart;double side[3]{};long born=0;};
static Run run(flames::Body const& body,int ticks,bool inspect,Vec velocity={}) {
    smoke::Settings quiet;quiet.smokeMode="OFF";
    flames::Domain d;
    smoke::Source const s[]{{smoke::Kind::BurningActor,{0,71,0},velocity,42,{.3,.9,.3}}};
    Run out;out.perPart.resize(body.parts.size());
    uint32_t seen=0;
    for(int t=0;t<ticks;++t) {
        d.tick({0,70,0},s,quiet,false,[](Vec){return false;},{},std::span<flames::Body const>(&body,1));
        uint32_t newest=seen;
        if(inspect) for(auto const& p:d.particles()) if(p.seed>seen) {
            newest=std::max(newest,p.seed);++out.born;
            // The spawn point lies .12 outside one side of exactly one cube.
            int matches=0;
            for(size_t i=0;i<body.parts.size();++i) {
                auto const& c=body.parts[i];
                Vec const axes[]{c.x,c.y,c.z},from=p.old-c.center;
                double local[3];int outside=-1,inside=0;
                for(int k=0;k<3;++k) {
                    double const h=len(axes[k]);local[k]=dot(from,axes[k])/h;
                    if(std::abs(std::abs(local[k])-h-.12)<1e-5) outside=k;
                    else inside+=std::abs(local[k])<=h+1e-6;
                }
                if(outside<0 || inside!=2) continue;
                ++matches;++out.perPart[i];
                double const h[]{len(c.x),len(c.y),len(c.z)};
                double const areas[]{h[1]*h[2],h[0]*h[2],h[0]*h[1]},all=areas[0]+areas[1]+areas[2];
                for(int k=0;k<3;++k) out.side[k]+=(k==outside)-areas[k]/all;
                double const scale=std::clamp((h[0]+h[1]+h[2])*(2./3)*1.25,.5,1.);
                double const ny=axes[outside].y/h[outside]*(local[outside]>0?1:-1);
                if(flames::flame(p.type)) {
                    CHECK(p.width>=1.2*scale*.9999 && p.width<=1.2*1.6*scale*1.0001);
                    CHECK(std::abs(p.fuel-.82)<1e-6 && p.life>=1.5*.66-1e-5 && p.life<=2*.66+1e-5);
                } else {
                    bool const slow=p.type==flames::Type::Slow;
                    double const small=std::clamp(scale*1.5,.4,1.),w=slow?.052:.034;
                    CHECK(p.width>=w*small*.9999 && p.width<=w*1.6*small*1.0001);
                    (void)ny;
                }
            }
            CHECK(matches==1);
        }
        seen=newest;
    }
    for(int k=0;k<4;++k) out.rate[k]=double(d.spawned[size_t(k)])/(ticks*.05);
    return out;
}
int main() {
    constexpr double java[]{4,3,.8,.25};
    std::puts("Cubes: flames, long flames, sparks, slow embers per second (v190b / port)");
    for(size_t count:{1,6,14,32,40}) {
        auto const got=run(mob(count),800,false);
        std::printf("%5zu:",count);
        for(int k=0;k<4;++k) {
            double const want=java[k]*double(2.4f)*1.69*double(std::min<size_t>(count,32));
            std::printf("  %.1f / %.1f",want,got.rate[k]);
            CHECK(std::abs(got.rate[k]-want)<.02*want+.05);
        }
        std::puts("");
    }
    // All cubes take turns, also those beyond the 32 that raise the rate.
    auto const body=mob(40);
    auto const r=run(body,300,true,{.1,0,0});
    auto const [low,high]=std::minmax_element(r.perPart.begin(),r.perPart.end());
    std::printf("%ld particles on 40 turned cubes: %ld to %ld per cube\n",r.born,*low,*high);
    CHECK(r.born>10000 && *high-*low<=1);
    std::printf("Side choice against area: %+.4f %+.4f %+.4f\n",r.side[0]/double(r.born),r.side[1]/double(r.born),r.side[2]/double(r.born));
    for(double v:r.side) CHECK(std::abs(v)/double(r.born)<.015);
    // A damaged or empty capture must not spawn anywhere odd.
    flames::Body bad{42,{{{0,70,0},{NAN,0,0},{0,1,0},{0,0,1}},{{0,70,0},{},{0,1,0},{0,0,1}}}};
    auto const none=run(bad,100,false),empty=run({42,{}},800,false);
    CHECK(none.rate[0]==0 && std::abs(empty.rate[0]-4*2.4*1.69)<.4);
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
