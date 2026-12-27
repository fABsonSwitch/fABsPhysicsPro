// Smoke and fire against v190b. Expected values are restated here from the
// Java classes and shaders, not taken from the port's own helpers.
// Matching behaviour must pass. Known differences are measured and reported,
// and fail only with --strict, so fixing one never breaks this test.
#include "Fire.h"
#include <cstdio>
#include <cstring>
#include <numbers>

using namespace physics_pro;
using smoke::Kind;
using smoke::Source;
using debris::Vec;
namespace vol=smoke::volume;

static int failures=0,differences=0;
#define CHECK(x) do {if(!(x)) {if(++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
static void known(char const* name,bool same) {
    std::printf("  %-8s %s\n",same?"matches":"DIFFERS",name);
    differences+=!same;
}
static double clip(double v,double lo=0,double hi=1) {return std::min(std::max(v,lo),hi);}
static double ramp(double v) {v=clip(v);return v*v*(3-2*v);}

struct Scene {
    bool sky{};
    bool valid(Vec,double) {return true;}
    bool open(Vec) {return sky;}
    Vec wind(Vec) {return {};}
    template<class F> bool visit(debris::Bounds,F&&) {return true;}
};
struct Row {smoke::Particle p;float light=1;uint8_t sky=15,block=0;};

// CurveType.Ease_out is Bezier(0,1,.06,.1), read as one scalar polynomial.
static double easeOut(double t) {
    double const u=1-t;
    return 3*.06*u*u*t+3*.1*u*t*t+t*t*t;
}
static void lifespan() {
    // SmokeParticle.getDespawnScale and SmokeDomainVolumetric.fillVolume.
    std::puts("Volumetric fade: seconds left, density, radius growth");
    for(int i=0;i<=60;++i) {
        double const life=i*.05,want=life>2?1:easeOut(life/2);
        CHECK(std::abs(vol::fade(float(life))-want)<1e-6);
        for(float average:{1.f,3.f,7.f,30.f}) for(float age:{.1f,.5f,4.f}) {
            Row row;
            row.p.id=0x00123456u;row.p.life=float(life);row.p.age=age;row.p.scale=1;row.p.average=average;
            auto const puff=vol::describe(row,{},.9f);
            double const crowd=clip((average-1)/6);
            CHECK(std::abs(puff.radius-clip(age*1.5)*.85*(2-want)*(.95+.1*crowd))<1e-5);
            CHECK(puff.density>=56.1*.9*want*.65*(.9+.55*crowd)-1e-3);
            CHECK(puff.density<=56.1*.9*want*1.35*(.9+.55*crowd)+1e-3);
        }
        if(i%10==0 && i<=40) std::printf("  %.1f  %.3f  %.3f\n",life,want,2-want);
    }
    // PixelSmokeAppearance.width and opacity, fed by SmokeDomainPixelated
    // with internal age and time divided by .55.
    smoke::Settings const cfg;
    for(float life:{.05f,.3f,.8f,1.1f,2.f,30.f}) for(float age:{.02f,.1f,.3f,2.f})
        for(float scale:{.94f,1.7f,2.4f}) for(float average:{1.f,4.f,20.f}) for(float phase:{0.f,.5f,1.f}) {
            smoke::Particle p;
            p.life=life;p.age=age;p.scale=scale;p.average=average;p.phase=phase;
            double const alive=age/.55,left=life/.55,spread=ramp(1-left/2),grow=1+1.4*spread;
            double const width=std::max(1.,std::floor(scale*std::min(1.,alive*1.5)*grow*16+.5))/16;
            double const out=left>=2?1:1-std::pow(2.,-5*left);
            double const alpha=std::min(.85,ramp(alive/.4)*out*(.9+.55*clip((average-1)/6))*(.65+.7*phase)*.42*
                (.3+.7*ramp(scale/1.7))/(grow*grow));
            auto const got=smoke::appearance(p,cfg,0);
            CHECK(std::abs(got.width-width)<1e-5);
            CHECK(std::abs(got.alpha-std::min(1.,alpha*.9))<1e-5);
        }
    // SmokeParticleDomain.createParticle and SmokeParticle.startDespawn.
    std::puts("Seconds left just after spawning: sheltered, open air");
    for(bool volumetric:{false,true}) {
        double range[2][2]{{1e9,0},{1e9,0}};
        for(bool sky:{false,true}) for(int n=0;n<400;++n) {
            smoke::Domain d;
            d.settings.smokeMode=volumetric?"VOLUMETRIC":"PIXELATED";
            d.settings.smokeOther=3;
            Scene scene{sky};
            // Each domain starts from the same seed, so vary the draw count.
            Source const s[]{{Kind::Other,{double(n%50),70,0}}};
            for(int k=0;k<=n/50;++k) d.tick(.05,{},false,s,scene);
            for(auto const& p:d.particles()) {
                double const life=(p.life+p.age)/(volumetric?1:.55);
                range[sky][0]=std::min(range[sky][0],sky?double(p.life):life);
                range[sky][1]=std::max(range[sky][1],sky?double(p.life):life);
            }
        }
        std::printf("  %-10s  %.1f to %.1f   %.2f to %.2f\n",volumetric?"volumetric":"pixelated",
                    range[0][0],range[0][1],range[1][0],range[1][1]);
        CHECK(range[0][0]>=60-1e-3 && range[0][1]<=75+1e-3);
        CHECK(range[1][1]<=(volumetric?2.5:1.375)+1e-3);
    }
}

// SmokeDomainPixelated.updateSmoke, SmokeDomainVolumetric.updateSmoke and
// ConfigClient.isSmokeSpawningEnabled.
static void emission() {
    std::puts("Smoke puffs per second from one fire: v190b, port");
    for(bool volumetric:{false,true}) for(bool nether:{false,true}) for(bool allowed:{false,true}) {
        smoke::Domain d;
        d.settings.smokeMode=volumetric?"VOLUMETRIC":"PIXELATED";
        d.settings.smokeInNether=allowed;
        d.settings.particleLifetimeSmoke=d.settings.particleLifetimeSmokeVolumetric=300;
        d.settings.smokeParticleLimit=40000;
        Scene scene;
        Source const s[]{{Kind::Fire,{0,70,0}}};
        for(int i=0;i<4000;++i) d.tick(.05,{0,70,0},nether,s,scene);
        // Buoyant smoke leaves the range, so count identities instead of rows.
        double const want=nether && !allowed?0:(volumetric?.25*40:2./11*22);
        if(want==0) CHECK(d.particles().empty());
        else {
            // Fixed step roll rate, checked by an independent short run.
            size_t made=0;
            smoke::Domain e;
            e.settings=d.settings;
            for(int i=0;i<4000;++i) {
                if(i%20==0) e.clear();
                size_t const before=e.particles().size();
                made+=e.tick(.05,{0,70,0},nether,s,scene)-before;
            }
            double const rate=double(made)/200;
            if(!nether) std::printf("  %-10s %.2f  %.2f\n",volumetric?"volumetric":"pixelated",want,rate);
            CHECK(std::abs(rate-want)<.08*want);
        }
    }
}

// MixinBaseFireBlock.addParticle and ConfigClient.areFireSmokeParticlesEnabled.
// While smoke is on, in any dimension, a fire never adds stock smoke.
static bool javaPlainSmoke(bool smokeOn,bool flamesOn,bool extra) {
    return !smokeOn && (!flamesOn || extra);
}
static void plainSmoke() {
    std::puts("Extra fire smoke with block flames on and Extra fire smoke on: v190b, port puffs in 100 s");
    bool same=true;
    for(char const* mode:{"OFF","PIXELATED","VOLUMETRIC"}) for(bool nether:{false,true}) for(bool extra:{false,true}) {
        flames::Domain d;
        d.settings.fireSmokeParticles=extra;
        smoke::Settings cfg;
        cfg.smokeMode=mode;
        Source const s[]{{Kind::Fire,{0,70,0}}};
        for(int i=0;i<2000;++i) d.tick({0,70,0},s,cfg,nether,[](Vec){return false;});
        auto const puffs=d.spawned[unsigned(flames::Type::Puff)];
        bool const want=javaPlainSmoke(std::strcmp(mode,"OFF")!=0,true,extra);
        if(extra) std::printf("  %-10s %-9s  %-4s  %llu\n",mode,nether?"Nether":"Overworld",want?"some":"none",(unsigned long long)puffs);
        if(!nether || !extra) CHECK((puffs>0)==want);
        else same=same && (puffs>0)==want;
    }
    known("Nether fire adds no plain smoke while smoke is on",same);
}

// smoke_volume_raymarch.fsh 344-345, 514 and 536-537. The computed phase is
// replaced by 1, so only albedo, ambient, direct light and shadow remain.
static void lighting() {
    std::vector<Row> rows(1);
    rows[0].p.p=rows[0].p.old={.5,70.5,.5};rows[0].p.id=77;
    rows[0].p.life=30;rows[0].p.age=5;rows[0].p.scale=1;
    vol::Options cfg;
    cfg.smokeVolumeShadow=false;
    vol::Field field;
    std::vector<vol::Sample> cells;
    field.prepare(cells,rows,cfg,.9f);
    CHECK(!cells.empty());
    Vec const lit{.2*.9*1.88,.175*.9*1.88,.15*.9*1.88};
    for(auto const& c:cells) CHECK((c.tint-lit).sq()<1e-10);
    // normalize(-uLight0), RayMarcherEffect.updateFrameUniform
    double const n=std::sqrt(.4*.4+.5*.5+.2*.2);
    Vec const sun{-.4/n,.5/n,-.2/n},side=sun.cross({0,1,0}).unit();
    std::puts("Volumetric smoke red channel, no shadow: ray to light, v190b, port, v190b/port");
    double worst=1;
    for(double cosine:{-1.,-.5,0.,.5,1.}) {
        Vec const ray=sun*cosine+side*std::sqrt(1-cosine*cosine);
        double const got=vol::tint(cells[0],ray*-1.).x;
        std::printf("  %5.1f  %.3f  %.3f  %.1f\n",cosine,lit.x,got,lit.x/got);
        worst=std::max(worst,std::max(lit.x/got,got/lit.x));
    }
    known("Volumetric smoke brightness does not depend on view angle",worst<1.01);
}

// FireParticleSimulation.spawnFromBudgets, updateFuelAndTemperature,
// spawnMobFromBudgets. Two .025 s physics updates per tick at 1.69 speed.
static void fire() {
    auto air=[](Vec){return false;};
    smoke::Settings const off=[]{smoke::Settings s;s.smokeMode="OFF";return s;}();
    constexpr double seconds=2*.025*1.69;
    std::puts("Block flames per second, floor fire: v190b, port");
    {
        flames::Domain d;
        Source const s[]{{Kind::Fire,{0,70,0}}};
        d.tick({0,70,0},s,off,false,air);
        for(unsigned k=0;k<4;++k) {
            constexpr double warm[]{16,16,3,1};
            CHECK(d.spawned[k]>=unsigned(std::floor(warm[k]*double(.6f)+.5)) && d.spawned[k]<=unsigned(warm[k]*.6+3));
        }
        auto const start=d.spawned;
        for(int i=0;i<2000;++i) d.tick({0,70,0},s,off,true,air);
        constexpr double rates[]{20,20,4,1.2};
        for(unsigned k=0;k<4;++k) {
            double const got=double(d.spawned[k]-start[k])/100,want=rates[k]*.6*seconds*20;
            std::printf("  %6.2f  %6.2f\n",want,got);
            CHECK(std::abs(got-want)<.02*want);
        }
    }
    double fuel[2]{};
    for(int wall=0;wall<2;++wall) {
        flames::Domain d;
        Source s{Kind::Fire,{0,70,0}};
        s.fireNormal=wall?3:1;
        size_t count=0;
        for(int i=0;i<4000;++i) {
            d.tick({0,70,0},std::span<Source const>(&s,1),off,false,air);
            if(i<200) continue;
            for(auto const& p:d.particles()) if(flames::flame(p.type)) {fuel[wall]+=p.fuel;++count;}
        }
        fuel[wall]/=double(count);
    }
    // Base .48, plus .12 only when the face points up, plus .085 per open side.
    std::printf("Mean flame fuel in the open: floor v190b 0.940 port %.3f, wall v190b 0.820 port %.3f\n",fuel[0],fuel[1]);
    CHECK(std::abs(fuel[0]-.94)<.02);
    known("Wall and ceiling fire burns with less fuel than floor fire",std::abs(fuel[1]-.82)<.02);

    // MobFireRenderCollector.capture adds one emitter per model cube, and the
    // rates are multiplied by min(emitters, 32). Six cubes is a plain humanoid.
    flames::Domain d;
    Source const s[]{{Kind::BurningActor,{0,70.9,0},{},42,{.3,.9,.3}}};
    // The client captures one oriented box per cube, here head, body and limbs.
    flames::Body mob{42,{}};
    constexpr double boxes[6][6]{{0,1.75,0,.25,.25,.25},{0,1.125,0,.25,.375,.125},{-.375,1.125,0,.125,.375,.125},
        {.375,1.125,0,.125,.375,.125},{-.125,.375,0,.125,.375,.125},{.125,.375,0,.125,.375,.125}};
    for(auto const& b:boxes) mob.parts.push_back({{b[0],70+b[1],b[2]},{b[3],0,0},{0,b[4],0},{0,0,b[5]}});
    for(int i=0;i<2000;++i) d.tick({0,70,0},s,off,false,air,{},std::span<flames::Body const>(&mob,1));
    double const got=double(d.spawned[0]+d.spawned[1])/100,want=(4+3)*double(2.4f)*seconds*20;
    std::printf("Flames per second on a burning six part mob: v190b %.1f, port %.1f\n",6*want,got);
    CHECK(got>.98*want);
    known("Burning mob flames scale with the number of body parts",std::abs(got-6*want)<.05*6*want);
}

int main(int argc,char** argv) {
    bool const strict=argc>1 && !std::strcmp(argv[1],"--strict");
    lifespan();
    emission();
    plainSmoke();
    lighting();
    fire();
    std::printf("%d checks failed, %d known differences from v190b\n",failures,differences);
    return failures || (strict && differences);
}
