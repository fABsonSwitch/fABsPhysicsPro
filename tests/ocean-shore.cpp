#ifdef NDEBUG
#undef NDEBUG
#endif
#include "OceanShore.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <new>
#include <set>
using namespace physics_pro::classic;

namespace {
size_t live=0,peak=0;
struct Header {size_t size,unused;};
}
void* operator new(size_t n) {
    auto* h=static_cast<Header*>(std::malloc(n+sizeof(Header)));
    if(!h) throw std::bad_alloc();
    h->size=n;live+=n;peak=std::max(peak,live);
    return h+1;
}
void operator delete(void* p) noexcept {if(p) {auto* h=static_cast<Header*>(p)-1;live-=h->size;std::free(h);}}
void operator delete(void* p,size_t) noexcept {operator delete(p);}

namespace {
struct World {
    std::map<std::pair<int,int>,OceanColumn> edits;
    std::set<std::pair<int,int>> unloaded;
    int columns=0,chunks=0;
    bool loaded(int x,int z) const {return !unloaded.contains({x>>4,z>>4});}
    OceanColumn at(int x,int z) const {
        if(!loaded(x,z)) return {};
        if(auto i=edits.find({x,z});i!=edits.end()) return i->second;
        // Fixed islands, shallows, flowing and waterlogged columns.
        unsigned h=unsigned(x)*73856093u^unsigned(z)*19349663u;
        h^=h>>13;h*=0x5bd1e995u;h^=h>>15;
        if(h%97==0) return {};
        if(h%89==0) return {0,true};
        int const d=h%7==0?2+int(h/7%30):32;
        return {d,false,h%83==0,d,32};
    }
    int step(OceanShore& s,int x,int z,int layer=62,std::uintptr_t id=1) {
        columns=chunks=0;
        int const n=s.update(id,x,z,layer,[&](int a,int,int b){++columns;return at(a,b);},
            [&](int a,int b){++chunks;return loaded(a,b);});
        assert(n==columns);
        assert(columns<=OceanShore::budget && chunks<=9);
        return n;
    }
    void fill(OceanShore& s,int x,int z,int layer=62,std::uintptr_t id=1) {
        for(int i=0;i<23;++i) step(s,x,z,layer,id);
        assert(s.view(id,x,z) && !s.retained());
    }
};
bool same(OceanColumn a,OceanColumn b) {
    return a.clearance==b.clearance && a.flowing==b.flowing && a.waterlogged==b.waterlogged && a.depth==b.depth && a.height==b.height;
}
// Every answer must equal a complete field freshly read around the player.
int compare(World const& w,OceanShore const& s,int x,int z) {
    OceanMask fresh;
    fresh.update(x,z,62,8,[&](int a,int,int b){return w.at(a,b);});
    int answered=0;
    for(int i=-8;i<=8;++i) for(int j=-8;j<=8;++j) {
        auto const* m=s.view(1,x+i,z+j);
        if(!m) continue;
        ++answered;
        assert(same(m->column(x+i,z+j),fresh.column(x+i,z+j)) && m->hasWater(x+i,z+j)==fresh.hasWater(x+i,z+j));
        for(double f:{0.,.37,.999}) if(std::abs(i+f)<=8)
            for(double y:{0.,3.,-5.}) assert(m->texture(x+i+f,z+j,y)==fresh.texture(x+i+f,z+j,y));
        if(std::abs(j+.61)<=8) assert(m->texture(x+i,z+j+.61)==fresh.texture(x+i,z+j+.61));
    }
    return answered;
}
void movement() {
    int checked=0,held=0;
    for(double speed:{.216,.4,.99,1.,2.}) for(int dir=0;dir<4;++dir) {
        World w;OceanShore s;
        w.fill(s,-3,5);
        for(int t=1;t<160;++t) {
            int const d=int(t*speed),x=-3+(dir==1?-d:d),z=5+(dir==0?0:dir==1?-d:dir==2?d:-d/2);
            w.step(s,x,z);
            int const n=compare(w,s,x,z);
            // No gap at walking, swimming or boat speeds.
            if(speed<=1.) assert(n==17*17);
            held+=s.retained();checked+=n;
        }
    }
    assert(held>100);
    std::printf("movement: %d surface columns match a fresh scan, %d ticks bridged\n",checked,held);
}
// Cross the margin so the previous field is answering.
void bridge(World& w,OceanShore& s,int x=5) {
    w.fill(s,0,0);
    w.step(s,x,0);
    assert(s.retained() && s.view(1,x,0));
}
void teleports() {
    for(int far:{15,30,100,5000,-5000}) for(int axis:{0,1}) {
        World w;OceanShore s;
        w.fill(s,0,0);
        int const x=axis?0:far,z=axis?far:0;
        for(int i=0;i<30;++i) {
            w.step(s,x,z);
            assert(!s.retained() && !s.view(1,0,0));
            if(s.view(1,x,z)) assert(compare(w,s,x,z)==17*17);
        }
        assert(s.view(1,x,z));
    }
    {   // Teleporting while an older field is already answering.
        World w;OceanShore s;bridge(w,s);
        w.step(s,400,0);
        assert(!s.retained() && !s.view(1,400,0) && !s.view(1,5,0));
        // Returning at once must not revive it.
        w.step(s,5,0);
        assert(!s.retained() && !s.view(1,5,0));
    }
    {   // A short jump stays inside the scanned area and remains exact.
        World w;OceanShore s;
        w.fill(s,0,0);w.step(s,12,-12);
        assert(s.retained() && s.view(1,12,-12) && !s.view(1,20,-12) && compare(w,s,12,-12)<17*17);
    }
    {   // A vertical teleport to another water level.
        World w;OceanShore s;
        w.fill(s,0,0);w.step(s,0,0,40);
        assert(!s.retained() && !s.view(1,0,0));
        World v;OceanShore t;bridge(v,t);v.step(t,5,0,63);
        assert(!t.retained() && !t.view(1,5,0));
    }
    {   // Coordinates outside the supported range.
        World w;OceanShore s;
        w.fill(s,0,0);w.step(s,INT32_MAX,INT32_MIN);
        assert(!s.view(1,INT32_MAX,INT32_MIN) && !s.view(1,0,0));
    }
}
void dimensions() {
    World w;OceanShore s;
    bridge(w,s);
    assert(!s.view(2,5,0) && !s.view(0,5,0));
    w.step(s,5,0,62,2);
    assert(!s.retained() && !s.view(1,5,0) && !s.view(2,5,0));
    w.step(s,5,0,62,1);
    assert(!s.retained() && !s.view(1,5,0) && !s.view(2,5,0));
    w.fill(s,5,0);
    s.clear();
    assert(!s.view(1,5,0));
    w.fill(s,5,0);
    assert(w.step(s,5,0,62,0)==0 && !s.view(1,5,0) && !s.view(0,5,0));
    w.fill(s,5,0);
    double const nan=std::numeric_limits<double>::quiet_NaN();
    assert(!s.view(1,nan,0) && !s.view(1,0,nan) && !s.view(1,13.01,0) && s.view(1,13,0) && s.view(1,-3,0));
}
void chunks() {
    for(auto gone:{std::pair{0,0},{-1,0},{0,-1},{-1,-1}}) {
        World w;OceanShore s;
        w.fill(s,0,0);
        w.unloaded.insert(gone);
        w.step(s,5,0);
        assert(!s.retained() && !s.view(1,5,0)); // on the tick it is replaced
        World v;OceanShore t;bridge(v,t);
        v.unloaded.insert(gone);
        v.step(t,5,0);
        assert(!t.retained()); // while it is answering
        for(int i=0;i<4;++i) v.step(t,5,0);
        assert(t.view(1,5,0));
    }
    World w;OceanShore s;
    w.fill(s,0,0);w.unloaded.insert({4,4});w.step(s,5,0);
    assert(s.retained()); // outside everything the old field can answer for
}
void edits() {
    for(auto c:{OceanColumn{},OceanColumn{3,false,false,3,32},OceanColumn{0,true}}) {
        World w;OceanShore s;
        w.fill(s,0,0);
        w.edits[{5,0}]=c;             // on the tick the field is replaced
        w.step(s,5,0);
        assert(s.retained() && same(s.view(1,5,0)->column(5,0),c));
        // Distances must follow the edit too.
        OceanMask fresh;
        fresh.update(5,0,62,8,[&](int a,int,int b){return w.at(a,b);});
        for(int i=-3;i<=13;++i) assert(s.view(1,i,0)->texture(i,0)==fresh.texture(i,0));
        World v;OceanShore t;bridge(v,t,12);
        v.edits[{12,0}]=c;            // while it is answering
        v.step(t,12,0);
        assert(t.retained() && same(t.view(1,12,0)->column(12,0),c));
    }
    {   // Anywhere in the usable area, an edit arrives with the rolling refresh.
        World w;OceanShore s;
        w.fill(s,0,0);
        w.edits[{7,-6}]={};w.edits[{-8,8}]={4,false,false,4,32};
        int ticks=0;
        do {w.step(s,0,0);++ticks;} while(!same(s.view(1,7,-6)->column(7,-6),w.at(7,-6)) ||
                                         !same(s.view(1,-8,8)->column(-8,8),w.at(-8,8)));
        assert(ticks<=103 && compare(w,s,0,0)==17*17);
    }
}
void expiry() {
    // Keep replacing the new field so it cannot finish.
    World w;OceanShore s;
    bridge(w,s,12);
    int answered=1;
    for(int i=0;i<40;++i) {w.step(s,i%2?12:-12,i%2?12:-12);if(!s.retained()) break;++answered;}
    assert(answered<=OceanShore::holdTicks);
}
void bounds() {
    size_t const before=live;
    peak=live;
    OceanMask one;
    {World w;int i=0;do one.update(0,0,62,8,[&](int a,int,int b){return w.at(a,b);},384);while(!one.ready() && ++i<50);}
    size_t const single=live-before,singlePeak=peak-before;
    one=OceanMask{};
    size_t const start=live;
    peak=live;
    size_t settled=0;
    {
        World w;OceanShore s;
        w.fill(s,0,0);
        for(int t=0;t<20000;++t) {
            w.step(s,t%997,-(t*3%1501)/2);
            if(t==2000) settled=live-start;
        }
        size_t const end=live-start;
        std::printf("memory: one mask %zu bytes (peak %zu), pair %zu bytes after 2000 ticks, %zu after 20000, peak %zu\n",
            single,singlePeak,settled,end,peak-start);
        assert(peak-start<512*1024);
        s.clear();
    }
    assert(live==start);
}
}
int main() {
    {
        World w;
        OceanShore s;
        w.fill(s,0,0);
        s.dry(1,1,0);
        assert(!s.view(1,0,0));
        w.step(s,0,0);
        assert(s.view(1,0,0));
        s.dry(1,1,0);
        w.unloaded.insert({-1,-1});
        w.step(s,0,0);
        assert(!s.view(1,0,0));
        w.unloaded.clear();
        w.fill(s,0,0);
        for(int i=0;i<=OceanShore::holdTicks;++i)s.dry(1,0,0);
        w.step(s,0,0);
        assert(!s.view(1,0,0));
    }
    movement();teleports();dimensions();chunks();edits();expiry();bounds();
    std::puts("Shoreline continuity, teleports, dimensions, unloaded chunks, edits and bounds passed.");
}
