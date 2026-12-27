#include "BoatWater.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <vector>

using namespace physics_pro;

namespace {
constexpr double nanValue=std::numeric_limits<double>::quiet_NaN();
bool close(double a,double b,double epsilon=1.e-10) { return std::abs(a-b)<epsilon; }

void checkContacts() {
    WaterContacts c;
    auto observe=[&](bool wet,std::optional<bool> eyes) {
        c.begin(1);
        bool const fire=c.observe(7,wet,eyes);
        assert(!c.observe(7,wet,eyes));
        c.finish();
        return fire;
    };
    assert(!observe(false,false));
    assert(observe(true,false));   // Body entry.
    assert(!observe(true,true));   // Head goes under.
    assert(observe(true,false));   // Resurface while still swimming.
    assert(!observe(true,false));
    assert(!observe(true,true));
    assert(!observe(true,{}));     // Missing eye readings break continuity.
    assert(!observe(false,false));
    assert(observe(true,true));
    c.begin(2);
    assert(!c.observe(7,true,false));
    c.finish();
}

void checkWake() {
    WakeInput b{{1,63,2},{1,63,1},{.3,8,.4},{0,0,1},0,.25,true,false};
    std::vector<Splash> drops;
    int reads=0;
    auto simulate=[&](double sample) {
        reads=0;
        drops.clear();
        emitWake(b,[&]{++reads;return sample;},[&](Splash s){drops.push_back(s);});
    };
    simulate(.5);
    assert(drops.size()==18 && reads==18*7+8);
    for (unsigned i=0;i<18;++i) {
        auto const& s=drops[i];
        assert(s.kind==SplashKind::Small);
        assert(close(s.position.x,i<5?1.6:i<10?.4:1.));
        assert(close(s.position.y,63.7) && close(s.position.z,2.5));
        assert(close(s.velocity.x,i<5?.04:i<10?-.02:0.));
        assert(close(s.velocity.y,.1) && close(s.velocity.z,i<10?0.:.575));
    }
    b.previous.z=1.5;
    simulate(.5);
    assert(drops.empty() && reads==18); // Strict travel > random.
    b.inPhysicsAir=true;
    simulate(0);
    assert(reads==0);
    b.inPhysicsAir=false;
    b.velocity.z=nanValue;
    simulate(0);
    assert(reads==0);
}

void checkImpact() {
    std::vector<Splash> drops;
    auto emit=[&](Splash p){drops.push_back(p);};
    auto unit=[] {return .5;};
    emitEntry({2,63,4},-.25,unit,emit,-.375);
    assert(drops.size()==15);
    for (unsigned i=0;i<drops.size();++i) {
        auto const& d=drops[i];
        assert(d.kind==(i%3?SplashKind::Regular:SplashKind::Small));
        assert(close(d.position.y,62.825));
        assert(close(d.velocity.y,drops[1].velocity.y*(i%3?1.:1.25)));
    }
    auto const impact=waterImpact(.25,-.375);
    auto cue=splashCue(ImpactKind::Entry,impact,{2,63,4},-.375,.5f,.5f);
    assert(cue && close(cue->position.y,62.625));
    assert(close(cue->volume,impact.strength*.5,1.e-7) && close(cue->pitch,.9,1.e-7));
    assert(!splashCue(ImpactKind::Entry,impact,{2,63,4},-.375,0,.5f));
    assert(!waterImpact(.25,nanValue).count);

    BoatHeave boat{-.25,-.2,true};
    Impact landing=boat.step(-.25);
    landing.surfaceOffset=-.25; // Raw center, while the integrated offset reaches -.37.
    assert(landing.count==80 && close(boat.velocity,-.12) && close(boat.offset,-.37));
    cue=splashCue(ImpactKind::BoatLanding,landing,{2,63,4},boat.offset,1.f,.5f);
    assert(cue && close(cue->position.y,62.63) && close(cue->pitch,.95,1.e-7));
    assert(close(cue->volume,.8*landing.strength,1.e-7));
    drops.clear();
    emitImpact({2,63,4},landing,1.,{.12,0.,-.16},unit,emit);
    assert(drops.size()==80 && close(drops[0].position.y,62.95));
    assert(close(drops[0].velocity.z,-.16));
    assert(std::count_if(drops.begin(),drops.end(),[](Splash s){return s.kind==SplashKind::Small;})==27);

    drops.clear();
    emitImpact({},Impact{2,9.},1.,{},unit,emit);
    assert(close(drops[1].velocity.y,.18*(.65+.55*2.))); // Only the lift root is clamped.
    emitImpact({},Impact{2,nanValue},1.,{},unit,emit);
    assert(drops.size()==2);
}

void checkAppearance() {
    int samples=0, integers=0;
    auto unit=[&]{ ++samples; return .5f; };
    auto bound=[&](int n){++integers;return n-1;};
    auto regular=splashStyle(SplashKind::Regular,.5f,unit,bound);
    assert(samples==5 && integers==1 && regular.lifetime==19);
    assert(regular.collisionSize==.08f && close(regular.size,.555,1.e-6));
    assert(close(regular.gravity,.82,1.e-6) && close(regular.baseAlpha,.45,1.e-6));
    samples=integers=0;
    auto small=splashStyle(SplashKind::Small,.5f,unit,bound);
    assert(samples==6 && integers==2 && small.lifetime==14);
    assert(small.collisionSize==.035f && close(small.size,.26,1.e-6) && small.gravity==.8f);
    assert(small.frame(0,0).alpha==0 && small.frame(14,0).alpha==0);
    assert(close(small.frame(2,0).alpha,.45,1.e-6));
    assert(close(small.frame(7,0).size,.26*1.08,1.e-6));
    auto spinning=splashStyle(SplashKind::Small,2.f,[]{return 0.f;},[](int){return 0;});
    assert(spinning.lifetime==8 && spinning.baseAlpha==.8f);
    assert(close(spinning.frame(2,.5f).roll,-.0225*1.5,1.e-6));
}
}

int main() {
    for(int i=0;i<4;++i) {
        double const yaw=stockBoatHeading(i*90.f)*std::numbers::pi/180.;
        Vector const forward{-std::sin(yaw),0.,std::cos(yaw)};
        constexpr Vector expected[]={{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
        assert(close(forward.x,expected[i].x) && close(forward.z,expected[i].z));
        WakeInput boat{{0,0,0},{-forward.x,0,-forward.z},forward,forward,
                       stockBoatHeading(i*90.f),0,true,false};
        int count=0;
        emitWake(boat,[]{return .5;},[&](Splash s){
            assert(close(s.position.x*forward.x+s.position.z*forward.z,.5));
            ++count;
        });
        assert(count==18);
    }
    physics_pro::WakeInput remote{};
    remote.position={1.,0.,-.25};
    physics_pro::recoverRemoteMotion(remote);
    assert(remote.velocity.x==1. && remote.velocity.z==-.25);
    remote.previous={.5,0.,-.25};
    physics_pro::recoverRemoteMotion(remote);
    assert(remote.velocity.x==1.);
    remote.velocity={};
    remote.position.x=12.;
    physics_pro::recoverRemoteMotion(remote);
    assert(remote.velocity.x==0. && remote.previous.x==12.);
    checkContacts();
    checkWake();
    checkImpact();
    checkAppearance();
    std::puts("Passed wake, resurfacing, impact origin, landing, cue and droplet appearance checks.");
}
