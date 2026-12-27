#include "LiquidUse.h"
#include "LiquidSources.h"
#include <cassert>
#include <iostream>

using namespace physics_pro::liquid;

struct Fixture {
    LiquidUse controls;
    Sources sources;
    UseSample last{};
    bool gameplay=true,sneak=true,stick=true;
    uintptr_t owner=1,world=2;
    unsigned actions=0;

    void click() {
        controls.event(1,false);
        controls.event(0,false);
    }
    unsigned tick(bool held=false,bool native=false) {
        last=controls.sample(owner,world,gameplay,held,native);
        auto const before=actions;
        for(unsigned i=0;i<std::clamp(last.presses,1u,LiquidUse::limit);++i) {
            auto change=sources.input(last.down,last.blocked,sneak,stick,Hit{{2,4,6},Outlet::Up},
                                      {},{},last.presses!=0).change;
            if(change!=Change::None) ++actions;
        }
        return actions-before;
    }
};

int main() {
    for(int button=0;button<=7;++button)
        assert(useMouseButton(button)==(button==1||button==2||button==3||button==5||button==6));
    Fixture s;
    s.click();
    s.sneak=false;
    assert(s.tick()==0 && !s.last.presses); // No active level yet.
    // A first crouch and a complete down/up between level ticks.
    s.sneak=true;
    s.click();
    assert(s.tick()==1 && s.last.presses==1 && !s.last.held);
    assert(s.sources.active().size()==1);
    // No fully released tick. The new physical edge must rearm.
    s.click();
    assert(s.tick()==1 && s.sources.active().empty());
    s.click();s.click();
    assert(s.tick(true,true)==2 && s.sources.active().empty());
    // Regular mouse, held polling and GameMode hooks can all describe one press.
    s.controls.event(1,false);
    assert(s.tick(true,true)==1);
    for(int i=0;i<50;++i) {
        s.controls.event(1,false);
        assert(s.tick(true,i%2==0)==0 && s.last.duplicates==1);
    }
    s.controls.event(0,true); // A cancelled release still clears the latch.
    assert(s.tick()==0 && !s.last.down);
    s.controls.event(1,true);
    assert(s.tick()==0 && s.last.cancelled==1);
    s.controls.event(0,false);
    s.controls.event(120,false);
    assert(!s.tick() && !s.last.down);
    s.sneak=false;
    s.click();assert(!s.tick());
    s.sneak=true;
    s.stick=false;
    s.click();assert(!s.tick());
    s.stick=true;
    assert(!s.tick());
    // UI, dimension and player transitions invalidate queued work.
    s.click();s.gameplay=false;
    assert(!s.tick() && s.last.blocked && !s.last.presses);
    s.click();s.gameplay=true;
    assert(!s.tick(true) && s.last.blocked);
    assert(!s.tick(true,true) && s.last.blocked);
    assert(!s.tick() && !s.last.blocked);
    s.click();++s.world;assert(!s.tick());
    s.click();++s.owner;assert(!s.tick());
    // No mouse events e.g. remapped keyboard use.
    assert(s.tick(false,true)==1);
    assert(!s.tick(true,true) && !s.tick(true) && !s.tick());
    assert(s.tick(true)==1);
    assert(!s.tick());
    for(unsigned i=0;i<12;++i) s.click();
    assert(s.tick()==LiquidUse::limit && s.last.overflow==4);
    s.click();s.controls.clear();assert(!s.tick());

    // Sweep complete short taps over 50 phase offsets and 49 durations.
    unsigned total=0;
    for(int phase=0;phase<50;++phase) for(int duration=1;duration<50;++duration) {
        Fixture f;
        f.sneak=false;
        assert(!f.tick());
        f.sneak=true;
        for(int ms=0;ms<=350;++ms) {
            if(ms>=phase && (ms-phase)%50==0 && ms<250) f.controls.event(1,false);
            if(ms>=phase+duration && (ms-phase-duration)%50==0 && ms<300) f.controls.event(0,false);
            if(ms%50==49) f.tick();
        }
        assert(f.actions==5 && f.sources.active().size()==1);
        total+=f.actions;
    }
    std::cout<<total<<" short use taps, holds, cancellations, UI and native deduplication passed\n";
}
