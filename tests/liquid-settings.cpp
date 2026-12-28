#include "LiquidRange.h"
#include "client/LiquidClient.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro::liquid;
using physics_pro::Vector;

static bool near(double a,double b,double tolerance=1.e-6) {
    return std::abs(a-b)<tolerance;
}
static void bounds() {
    Settings s;
    assert(s.valid() && s.liquidPhysics && s.liquidComputeSoundVolume==1.f);
    auto const defaults=clientConfig(s);
    assert(defaults.amount==4 && defaults.capacity==3072 && defaults.radius==.075f);
    assert(defaults.viscosity==.08f && defaults.friction==.3f && defaults.shrink==1.f);
    assert(defaults.lifetime==6.f && defaults.variance==3.f);
    s.liquidComputeAmount=256;
    s.liquidComputeParticleSize=.02f;
    s.liquidComputeShrinkTime=0;
    s.particleLifetimeLiquids=0;
    s.particleLifetimeVarianceLiquids=0;
    s.cpuParticleBudget=1;
    assert(s.valid());
    Solver small(clientConfig(s));
    assert(small.settings().radius==.025f && small.settings().shrink==.05f);
    auto const burst=batch({},Outlet::Up,small.settings().amount,true).value();
    assert(burst.count==8192 && batch({},Outlet::Up,256,false)->count==3328);
    assert(small.enqueue(burst)==8192 && small.data().size()==1);
    assert(near(small.data().front().life,.1));
    SurfaceFilter filter;
    auto const stats=filter.submit(small,{},{1024,32.f,small.settings().radius},[](Billboard b){
        assert(b.radiusCode==83); // .025 * 1.62 * 2048, rounded
    });
    assert(stats.ready && stats.sent==1);
    s.liquidComputeAmount=257;assert(!s.valid());
    s.liquidComputeAmount=0;assert(s.valid()); // legacy mute
    s.liquidComputeParticleSize=.019f;assert(!s.valid());
    s.liquidComputeParticleSize=.25f;
    s.liquidComputeShrinkTime=-.01f;assert(!s.valid());
    s.liquidComputeShrinkTime=10.f;
    s.particleLifetimeLiquids=100.f;
    s.particleLifetimeVarianceLiquids=30.f;
    s.liquidComputeAmount=1;
    s.cpuParticleBudget=4096;
    s.liquidComputeSoundVolume=2.f;
    assert(s.valid());
    Solver large(clientConfig(s));
    assert(large.enqueue({{},Outlet::Down,4096})==4096);
    float minimum=130,maximum=0;
    for(auto const& p:large.data()) {
        minimum=std::min(minimum,p.life);
        maximum=std::max(maximum,p.life);
        assert(p.life>=100.f && p.life<=130.f);
    }
    assert(minimum<100.1f && maximum>129.9f);
    s.cpuParticleBudget=20000;
    assert(s.valid() && clientConfig(s).capacity==20000);
    s.cpuParticleBudget=20001;assert(!s.valid());
    s.cpuParticleBudget=0;assert(!s.valid());
    s.cpuParticleBudget=1;
    s.liquidComputeSoundVolume=std::numeric_limits<float>::infinity();assert(!s.valid());
    s.liquidComputeSoundVolume=0;
    s.liquidComputeViscosity=std::numeric_limits<float>::quiet_NaN();assert(!s.valid());
}
static void coefficients() {
    Config cfg;
    for(float size:{.025f,.075f,.145f,.25f}) {
        Kernels k(size);
        auto const d=double(size)*1.4137931;
        assert(near(k.mass,1000.*d*d*d,1.e-5));
        assert(near(k.h,size*2.689655));
        auto const scale=double(size/.145f)*double(size/.145f);
        assert(near(k.epsilon*scale,120.,2.e-5));
        assert(near(k.limit,.1*scale) && near(k.pressure,.0025*scale));
    }
    for(float visc:{0.f,.08f,.35f,.7f,1.f}) {
        cfg.viscosity=visc;cfg.gravity={};
        Response r(cfg);
        assert(near(r.historyBlend,std::min(.35f,visc)) && near(r.damping,.9985-.012*visc));
        Solver one(cfg);
        one.enqueue({{},Outlet::East,1});
        auto before=one.data().front().velocity.x;
        one.advance([](BlockKey){return Voxel::Empty;},[](Contact,Vector){assert(false);});
        assert(near(one.data().front().velocity.x,before*r.damping,4.e-6));
    }
    for(float f:{0.f,.3f,.59f,.6f,.8f,1.f}) {
        cfg.friction=f;
        assert(near(Response(cfg).tangent,std::max(.6-double(f),0.)));
    }
}
static void range() {
    CollisionRange c;
    FlowAudio f;
    auto active=[&](BlockKey key){return c.contains(key,f.activeSources());};
    assert(!active({}));
    assert(f.accepted({},128)==128 && f.add({1,0,0}));
    assert(active({-24,24,24}) && active({25,0,0}) && !active({26,0,0}));
    c.advance(.1f,false);c.advance(.1f,true,false);
    c.advance(std::numeric_limits<float>::infinity(),true);
    c.advance(-.1f,true);
    assert(c.horizontal()==24);
    c.advance(.025f,true);assert(c.horizontal()==24);
    c.advance(.025f,true);assert(c.horizontal()==32 && c.vertical()==32);
    assert(active({33,32,0}) && !active({0,33,0}));
    for(int step=3;step<=100;++step) {
        c.advance(.025f,true);
        auto const extra=(step*3)/5;
        assert(c.horizontal()==std::min(64,24+8*((extra+7)/8)));
    }
    assert(c.vertical()==32 && active({65,-32,64}) && !active({65,-33,64}));
    BlockKey const far{-2000,64,5000};
    assert(f.add(far) && active(far));
    assert(f.remove(far) && !active(far));
    c.retire(far);assert(active(far));
    c.drained();assert(!active(far) && c.horizontal()==64);
    c.clear();assert(c.horizontal()==24 && c.vertical()==24);
    for(int i=0;i<=256;++i) c.retire({100*i,0,0});
    assert(!c.contains({},{}));
    assert(c.contains({25600,0,0},{}));
    c.clear();assert(!c.contains({25600,0,0},{}));
}
// v190b ConfigClient defaults and LiquidComputeConfig reference constants.
void reference() {
    Config const d;
    assert(d.radius==.075f && d.viscosity==.08f && d.friction==.3f && d.amount==4);
    assert(d.lifetime==6.f && d.variance==3.f && d.shrink==1.f);
    auto const near=[](float a,float b){return std::abs(a-b)<=std::abs(b)*1.e-6f;};
    Kernels const k(.145f);
    assert(near(k.h,.39f) && near(k.mass,1000.f*.205f*.205f*.205f));
    assert(near(k.epsilon,120.f) && near(k.limit,.1f) && near(k.pressure,.0025f));
}
// Independent seed-zero data from pbf_emit. The six offsets below use the
// shader's handedness, in Bedrock hit-face order (not outlet enum order).
static void sixFaces() {
    constexpr float a=-.07255861124f,b=.35083378162f,speed=3.27574435425f;
    struct Face { Outlet code; BlockKey step; V lateral; };
    constexpr Face faces[]{
        {Outlet::Down, { 0,-1, 0},{-b,0,a}},
        {Outlet::Up,   { 0, 1, 0},{-b,0,-a}},
        {Outlet::North,{ 0, 0,-1},{a,-b,0}},
        {Outlet::South,{ 0, 0, 1},{-a,-b,0}},
        {Outlet::West, {-1, 0, 0},{0,-b,-a}},
        {Outlet::East, { 1, 0, 0},{0,-b,a}}
    };
    BlockKey const clicked{-17,62,31};
    for(unsigned i=0;i<6;++i) {
        auto [code,step,lateral]=faces[i];
        V const n{float(step.x),float(step.y),float(step.z)};
        auto const hit=blockTarget(clicked,i);
        assert(hit && hit->face==code);
        Sources sources;
        auto target=plus(clicked,step);
        assert(sources.input(true,false,true,true,hit,{},{}).change==Change::Added);
        auto const outlet=sources.active().front();
        assert(outlet.key==target && outlet.outlet==code);
        auto request=batch(outlet.key,outlet.outlet,1,false).value();
        assert(request.spawnCell==clicked);
        request.count=1;
        Config cfg;cfg.gravity={};
        Solver flow(cfg);
        assert(flow.enqueue(request)==1);
        auto const emitted=flow.data().front();
        V const center{.5f,.5f,.5f};
        // A direct impact selects the entry face, even if the projected point
        // is already beyond the center. A sweep must preserve tangential travel.
        Box const box{{0,0,0},{1,1,1}};
        auto const guide=center+n*.9f;
        auto corrected=collision::correct(center-n*.25f+lateral,guide,box,.054f);
        assert((corrected-(center+n*.554f+lateral)).square()<1.e-12f);
        auto crossing=collision::correct(center-n*.9f+lateral,guide,box,.054f);
        assert((crossing-(center+n*.55428f+lateral)).square()<1.e-12f);
        auto expected=center+n*.5594f+lateral;
        assert((emitted.position-expected).square()<1.e-12f);
        assert((emitted.velocity-(n*speed+lateral*.12f)).square()<1.e-12f);
        assert(near(emitted.life,6.5212612152));
        // First 25 ms step remains inside the launch wall's velocity band.
        // Clamp only outward normal speed. Sliding keeps its damped velocity.
        auto lane=[&](BlockKey k){
            return k==clicked || k==plus(target,step) ? Voxel::Solid : Voxel::Empty;
        };
        auto ignore=[](Contact,Vector){assert(false);};
        flow.advance(lane,ignore);
        auto first=flow.data().front();
        assert((first.position-(expected+emitted.velocity*.025f)).square()<1.e-12f);
        assert(near(first.velocity.dot(n),2.f));
        assert((first.velocity-(n*2.f+lateral*(.12f*.99754f))).square()<1.e-10f);
        for(int j=0;j<23;++j) flow.advance(lane,ignore);
        auto stop=flow.data().front();
        float const gap=1.5f-(stop.position-center).dot(n);
        assert(gap>=.054f-1.e-5f && gap<.1472f && near(stop.velocity.dot(n),0.));
        assert(near(stop.life,emitted.life-.6,1.e-5));
        for(auto type:{Voxel::Water,Voxel::Magma}) {
            Solver drain(cfg);
            drain.enqueue(request);
            int calls=0;
            drain.advance([&](BlockKey k){return k==target?type:Voxel::Empty;},
                [&](Contact contact,Vector position){
                    ++calls;
                    assert(contact.key==target && contact.type==type);
                    assert(near(position.x,clicked.x+double(first.position.x)));
                    assert(near(position.y,clicked.y+double(first.position.y)));
                    assert(near(position.z,clicked.z+double(first.position.z)));
                });
            assert(calls==1 && drain.data().empty());
        }
    }
}
int main() {
    sixFaces();
    reference();
    bounds();coefficients();range();
    std::cout<<"Liquid settings, density, damping, response, lifetime, particle limits and source range passed\n";
}
