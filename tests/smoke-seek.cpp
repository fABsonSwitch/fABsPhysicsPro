// Replays the flag sequence of the reported session through the real Timeline
// and SeekClaim. Frame publication, drawing and the hook are modelled here.
#undef NDEBUG
#include "PlaybackState.h"
#include "SmokeSeek.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro;
using namespace physics_pro::smoke;
namespace {
constexpr uintptr_t level=7,dim=3;
Vec const site{10,64,10},puff{10.5,64.6,10.4};
struct Client {
    bool fixed{};
    replay::Timeline timeline;
    SeekClaim claim;
    PlaybackState state{};
    bool frame{},ready{},texture=true,known{},accepting{},burning=true;
    unsigned scan{},leaks{},hidden{},counted{};
    void reset(bool seek) {
        Source const src{Kind::Campfire,site};
        if(!seek) claim.clear();
        else claim.hold(accepting?level:0,dim,frame?std::span<Source const>(&src,1):std::span<Source const>{},ready);
        frame=ready=known=accepting=false;
        scan=0;
    }
    void tick(unsigned flags,unsigned generation) {
        state.flags=flags;state.seekGeneration=generation;
        auto const step=timeline.advance(state);
        if(step.clear) reset(step.seek);
        if(step.hold) return;
        accepting=true;
        if(fixed && claim.tick(ready)) known=known || !claim.sources().empty() || !claim.origins().empty();
        // The nearby scan reaches a campfire within 11 ticks.
        if(++scan>=11) known=true;
        frame=known && burning && texture;
    }
    void draw() {if(frame) ready=true;}
    bool stock(unsigned live) {
        // The hook reads live state. onTick can be behind.
        if(frame) {++counted;if(ready) {++hidden;return false;}}
        if(fixed && (live&PLAYBACK_STATE_REPLAY_ACTIVE)) {
            if(live&PLAYBACK_STATE_CATCHING_UP) {claim.skip(level,puff);++hidden;return false;}
            if(!accepting && replay::editorPaused(live)) {claim.skip(level,puff);++hidden;return false;}
            if(claim.owns(level,puff)) {++hidden;return false;}
        }
        if(accepting) known=true; // the puff itself becomes a hint for the next tick
        ++leaks;
        return true;
    }
};
Client session(bool fixed) {
    Client c;c.fixed=fixed;
    c.tick(268,1);                               // replay opened, paused at 0
    for(int i=0;i<20;++i) c.stock(780);          // first catch-up before onTick
    c.tick(780,2);for(int i=0;i<3;++i) c.stock(780);
    c.tick(268,2);                               // sought to 323, paused
    for(int i=0;i<333;++i) c.stock(268);         // long pause before first draw
    for(int i=0;i<175;++i) {c.tick(260,2);if(i%6==0)c.stock(260);c.draw();}
    c.tick(780,3);for(int i=0;i<15;++i) c.stock(780);
    c.tick(332,4);for(int i=0;i<4;++i) c.stock(332); // paused after the seek
    for(int i=0;i<117;++i) {c.tick(324,4);if(i%6==0)c.stock(324);c.draw();}
    return c;
}
}
int main() {
    auto const before=session(false),after=session(true);
    std::printf("logged sequence, stock puffs through: before %u after %u; old counter saw %u and reported %u replaced\n",
                before.leaks,after.leaks,before.counted,before.hidden);
    assert(before.leaks>20 && after.leaks==0);

    // Cold start without catch-up emissions. Paused events seed a source
    // exactly once. A paused recording or an export must not be frozen.
    {Client c;c.fixed=true;c.tick(268,1);c.tick(780,2);c.tick(268,2);
     assert(!c.stock(268) && c.claim.origins().size()==1);
     c.tick(260,2);assert(c.frame && c.known);
     assert(!replay::editorPaused(268|PLAYBACK_STATE_EXPORTING));
     assert(!replay::editorPaused(PLAYBACK_STATE_RECORDING_PAUSED));}
    // A failed replacement gives stock smoke back after ten live ticks.
    {Client c;c.fixed=true;
     for(int i=0;i<30;++i){c.tick(260,1);c.draw();}
     c.texture=false;c.tick(772,2);c.tick(260,2);
     int hid=0;while(!c.stock(260)) {++hid;c.tick(260,2);assert(hid<20);}
     assert(hid<=11 && !c.claim.active());}
    // Leaving the replay, another level, dimension or place owns nothing.
    {SeekClaim c;Source const src{Kind::Campfire,site},flame{Kind::Fire,{20,64,20}};
     Source const both[]{src,flame};
     c.hold(level,dim,both,true);
     assert(c.owns(level,puff) && !c.owns(level+1,puff) && !c.owns(level,{20.5,64.5,20.5}) && !c.owns(level,{12.5,64.6,10.4}));
     assert(c.matches(level,dim) && !c.matches(level,dim+1));
     c.hold(0,0,{},false);assert(c.owns(level,puff));
     c.hold(level,dim+1,{},false);assert(!c.owns(level,puff));
     c.hold(level,dim,both,true);assert(c.owns(level,puff));
     c.hold(level+1,dim,{},false);assert(!c.owns(level,puff) && !c.owns(level+1,puff));
     c.clear();assert(!c.active() && !c.owns(level,puff));}
    // Bounded memory and one entry per campfire.
    {SeekClaim c;for(int i=0;i<1000;++i) {c.skip(level,{i+.5,64.5,.5});c.skip(level,{i+.2,64.4,.7});}
     assert(c.origins().size()==256);}
    // A missing campfire must not turn into a generic smoke emitter.
    // The hint from a rising puff also checks one block below it.
    {struct Hint {Vec p;bool other;};
     SeekClaim c;
     std::vector<Hint> pending{{puff,true}};
     c.skip(level,{10.1,65.1,10.5});
     c.skip(level,{10.7,65.7,10.1});
     c.seed(pending);
     assert(pending.size()==3 && pending.front().other);
     assert(!pending[1].other && !pending[2].other);
     assert((pending[1].p-site-Vec{0,1,0}).sq()==0 && (pending[2].p-site).sq()==0);
     c.clear();pending.assign(256,{puff,true});
     for(int i=0;i<300;++i) {
         Source s{Kind::Campfire,{double(i),64,5}};
         c.hold(level,dim,{&s,1},true);
         c.skip(level,{double(i),65,5});
     }
     c.seed(pending);
     assert(pending.size()==1024 && pending[255].other);
     for(size_t i=256;i<pending.size();++i)assert(!pending[i].other);}
    // Only a seek inside one replay carries ownership.
    {replay::Timeline t;PlaybackState s{};
     auto step=[&](unsigned f,unsigned g){s.flags=f;s.seekGeneration=g;return t.advance(s);};
     assert(!step(0,0).seek);auto a=step(260,1);assert(a.clear && !a.seek);
     a=step(772,2);assert(a.clear && a.seek);a=step(268,2);assert(a.clear && a.seek);
     a=step(260,2);assert(!a.clear && !a.seek);a=step(260,3);assert(a.clear && a.seek);
     a=step(0,4);assert(a.clear && !a.seek);}
    std::puts("seek claims passed");
}
