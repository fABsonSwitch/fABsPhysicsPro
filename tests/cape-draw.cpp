#include "client/CapeDraw.h"
#include <cassert>
#include <cstdio>
#include <deque>

namespace m=physics_pro::wearables::masking;
struct Result {int both{},neither{},frames{};};
// One player in the order the client uses: ticks, model build, cloth draw.
// Each build may advance the animation serial once and asks several times.
struct Scene {
    m::CapeLease lease;
    std::int64_t serial=8000;
    std::uint64_t tick=500,stamp=0;
    bool old{},moving=true;
    bool build() {
        if(old) return stamp && stamp+1>=tick;
        bool hidden=lease.hides(serial,tick);
        if(moving)++serial;
        for(int i=0;i<4;++i) hidden=lease.hides(serial,tick);
        return hidden;
    }
    void draw(bool ok=true) {stamp=ok?tick:0;ok?lease.answered():lease.failed();}
    void frame(Result& out,int ticks,bool drawn=true) {
        tick+=ticks;
        bool const hidden=build();
        if(drawn && !old)drawn=lease.beginDraw();
        if(drawn)draw();
        ++out.frames;
        out.both+=!hidden && drawn;
        out.neither+=hidden && !drawn;
    }
};
static Result steady(bool old,double rate,int frames=1000) {
    Scene s;s.old=old;
    Result out;
    double clock=0;
    for(int i=0;i<frames;++i) {
        int ticks=0;
        for(clock+=20./rate;clock>=1.;clock-=1.)++ticks;
        s.frame(out,ticks);
    }
    return out;
}
int main() {
    assert(m::capeGeometry("geometry.cape") && m::capeGeometry("cape"));
    for(auto name:{"geometry.epicfight.player","geometry.humanoid.custom","geometry.cape_rack",""})
        assert(!m::capeGeometry(name));
    assert(m::usableCape("textures/pack/blue",false));
    assert(!m::usableCape("textures/pack/blue",true));
    assert(!m::usableCape("",false));
    assert(m::usableCape("",false,true));
    assert(!m::usableCape("",true,true));
    assert(!m::usableCape("textures/entity/cape_invisible",false,true));
    assert(!m::usableCape("pack/Textures/Entity/Cape_Invisible.PNG",false));
    for(bool width:{false,true})for(bool height:{false,true})
    for(bool classic:{false,true})for(auto id:{"","00000000-0000-0000-0000-000000000000","cape-id"}) {
        auto actual=m::capeSource(width,height,id,classic);
        auto expected=width && height?m::CapeSource::Embedded:
            classic || std::string_view(id)=="cape-id"?m::CapeSource::Client:m::CapeSource::None;
        assert(actual==expected);
    }
    for(double rate:{240.,60.,30.,20.,17.,15.,12.,8.,5.}) {
        auto const before=steady(true,rate),after=steady(false,rate);
        std::printf("%3.0f frames/s: double draws in %d frames, before %d, after %d\n",rate,after.frames,before.both,after.both);
        assert(before.both>=1 && after.both==0 && after.neither==0);
        if(rate<20)assert(before.both>10);
    }
    // One long hitch, as when a screen opens or chunks load during a run.
    for(int ticks:{2,3,10}) {
        Result a,b;
        Scene before,after;before.old=true;
        for(int i=0;i<50;++i) {
            before.frame(a,i==25?ticks:i%3==0);
            after.frame(b,i==25?ticks:i%3==0);
        }
        assert(a.both==2 && b.both==0 && b.neither==0);
    }
    // Paused or stepped without ticks or animation updates.
    {
        Scene s;s.moving=false;Result r;
        for(int i=0;i<500;++i)s.frame(r,0);
        assert(r.both==0 && r.neither==0);
    }
    // The native cape returns if the cloth is never drawn, and stays.
    for(bool moving:{true,false}) {
        Scene s;s.moving=moving;Result r;
        for(int i=0;i<200;++i)s.frame(r,1,false);
        assert(r.neither>0 && r.neither<=4 && r.both==0);
        int const gone=r.neither;
        // One handover frame, then the cloth owns it again.
        for(int i=0;i<100;++i)s.frame(r,1);
        assert(r.neither==gone && r.both==0);
    }
    // A failed submission gives the native cape back on the next build.
    {
        Scene s;Result r;
        s.frame(r,1);
        assert(s.build());s.draw(false);
        assert(!s.build());
        assert(!s.lease.beginDraw());
        assert(s.build() && s.lease.beginDraw());
        s.draw();
        for(int i=0;i<100;++i)s.frame(r,3);
        assert(r.neither==0 && r.both==0);
    }
    // A single build without a draw does not flash the native cape.
    {
        Scene s;Result r;
        for(int i=0;i<60;++i) {
            if(i%7==3)assert(s.build());
            s.frame(r,i%3==0);
        }
        assert(r.both==0 && r.neither==0);
    }
    // A shoulder camera leaves through a hidden avatar. Nothing is drawn for
    // many frames, then the player and its cape return together.
    {
        Scene s;Result r;
        s.frame(r,1);
        for(int i=0;i<40;++i) {s.tick+=i%2;s.build();s.lease.answered();}
        s.frame(r,1);
        assert(r.both==0 && r.neither==0);
    }
    assert(m::placeholderCape("textures/entity/cape_invisible"));
    assert(m::placeholderCape("resource_packs/vanilla/textures/entity/cape_invisible.png"));
    assert(m::placeholderCape(R"(resource_packs\vanilla\textures\entity\cape_invisible.PNG)"));
    assert(m::placeholderCape("Textures/Entity/Cape_Invisible"));
    assert(!m::placeholderCape("textures/entity/cape_invisible.png.bak"));
    for(auto path:{"","textures/entity/steve","textures/entity/cape","cape_invisible",
                   "textures/entity/cape_invisible_2","skins/cape_invisible/cape"})
        assert(!m::placeholderCape(path));
    std::puts("Cape ownership at every frame rate, hitches, failures and the empty cape picture passed.");
}
