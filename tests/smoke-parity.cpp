// Pixel smoke against reference samples, and the alpha used under shader packs.
#undef NDEBUG
#include "Smoke.h"
#include <cassert>
#include <iostream>
using namespace physics_pro::smoke;

struct OpenAir {
    bool valid(Vec,double) const {return true;}
    bool open(Vec) const {return true;}
    Vec wind(Vec) const {return {};}
    template<class Visit> bool visit(Bounds,Visit) const {return true;}
};
static bool matches(double a,double b,double tolerance=2.e-5) {return std::abs(a-b)<tolerance;}

int main() {
    // Unscaled PixelSmokeAppearance results. Ages are in Java seconds, which
    // the simulation stores multiplied by 0.55.
    struct Reference {float scale,age,life,density,phase,width,opacity;};
    constexpr Reference samples[]{
        {1.7f,.25f,1.75f,1,.5f,.6875f,.229372f},
        {1.7f,.5f,1.5f,1,.5f,1.5625f,.253079f},
        {1.7f,1,1,1,.5f,2.875f,.126708f},
        {1.7f,1.75f,.25f,1,.5f,4,.040014f},
        {.935f,.5f,20,1,0,.6875f,.172561f},
        {2.465f,30,30,7,1,2.4375f,.822150f},
    };
    Settings cfg;
    cfg.smokeDensity=1;
    for(auto const& r:samples) {
        Particle p{};
        p.scale=r.scale;p.age=r.age*.55f;p.life=r.life*.55f;p.average=r.density;p.phase=r.phase;
        auto const sprite=appearance(p,cfg,0);
        assert(sprite.width==r.width && matches(sprite.alpha,r.opacity));
        cfg.smokeDensity=.5f;
        assert(matches(appearance(p,cfg,0).alpha,r.opacity*.5));
        cfg.smokeDensity=1;
    }

    assert(matches(linearOpacity(.2f,0),.280907) && matches(linearOpacity(.1f,5),.141096));
    assert(matches(linearOpacity(.1f,10),.151188) && matches(linearOpacity(.05f,15),.096231));
    constexpr double coverage[]{.696,.668,.718,.899};
    for(unsigned tile=0;tile<16;++tile) {
        assert(linearOpacity(0,tile)==0 && linearOpacity(-1,tile)==0);
        assert(linearOpacity(1,tile)<1 && linearOpacity(4,tile)==linearOpacity(1,tile));
        float last=0;
        for(int i=1;i<=100;++i) {
            float const a=i/100.f,b=linearOpacity(a,tile);
            assert(b>last);
            // The displayed background matches a direct display-space blend.
            assert(matches(std::pow(1.-b,1./2.2),1.-a*coverage[tile/4]));
            if(a<=.3f) assert(b>1.25f*a);
            last=b;
        }
    }

    // An exposed campfire keeps emitting, and every puff clears within 2.5
    // seconds of game time, as in Java.
    Domain world;
    world.settings.smokeCampfire=1;
    Source const lit[]{{Kind::Campfire,{0,0,0}}};
    OpenAir air;
    for(int i=0;i<100;++i) assert(world.tick(.05,{},false,lit,air)>0);
    assert(world.particles().size()>=38 && world.particles().size()<=50);
    for(auto const& p:world.particles()) assert(p.open && p.life<=std::max(1.1f,p.despawn)+1.e-5f);
    std::cout<<"Pixel smoke parity passed\n";
}
