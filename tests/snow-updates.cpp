#include "SnowUpdates.h"
#include "SnowTracks.h"
#include <cassert>
#include <iostream>
#include <set>

using namespace physics_pro;
namespace s=snow_terrain;
int main() {
    s::Changes dirty;
    dirty.touch({0,-16,15});
    assert(dirty.pending()==8);
    std::set<SnowKey> cells;
    int attempts=0;
    assert(dirty.drain(2,[&](auto const&){++attempts;return false;})==0 && attempts==2);
    assert(dirty.drain(8,[&](s::Region const& r){
        for(int x=r.low[0];x<=r.high[0];++x)
        for(int y=r.low[1];y<=r.high[1];++y)
        for(int z=r.low[2];z<=r.high[2];++z) assert(cells.insert({x,y,z}).second);
        return true;
    })==8);
    assert(cells.size()==27 && cells.contains({-1,-17,14}) && cells.contains({1,-15,16}));
    std::vector<FppSnowBlockV1> frame{snowBlock({37,2,4},8,2),snowBlock({4,2,4},8,2)};
    frame[0].priority=1;
    s::Snapshot first,second;
    assert(first.assign(frame));
    first.diff(second,dirty);
    assert(dirty.pending()==2);
    assert(dirty.drain(1,[](auto const& r){return r.player && r.low[0]==36;})==1);
    assert(dirty.drain(1,[](auto const& r){return !r.player && r.low[0]==3;})==1);
    frame[0].priority=0;
    frame[1].density[43]=42; // outside 2^3
    assert(second.assign(frame));
    second.diff(first,dirty);
    assert(dirty.pending()==0);
    frame[0].density[5]=-12;
    assert(second.assign(frame));
    second.diff(first,dirty);
    assert(dirty.pending()==1);
    dirty.touch({44,4,4},true);
    assert(dirty.pending()==1);
    assert(dirty.drain(4,[](s::Region r){return r.player && r.low[0]==36 && r.high[0]==45;})==1);
    assert(first.find({4,2,4}) && !first.find({5,2,4}));
    frame[1]=frame[0];
    assert(!second.assign(frame) && second.find({4,2,4}));
    frame[0].resolution=8;
    assert(!second.assign(frame));
    assert(second.assign({}));
    second.diff(first,dirty);
    assert(dirty.pending()==2);
    dirty={};

    for(int quality:{0,1}) {
        SnowConfig config;
        config.snowQuality=quality;
        SnowTracks tracks;
        Vector const eye{0,1,0};
        assert(!tracks.begin(1,eye,config));
        auto ground=[](SnowKey p){return p[1]==0?8:0;};
        s::Snapshot previous;
        for(int tick=0;tick<10;++tick) {
            assert(tracks.begin(1,eye,config));
            // Submit farthest first, including one actor outside the broad search.
            for(int i=8;i>=0;--i) {
                double const x=i==8?100.:10.*i+0.8*tick;
                tracks.consider({{x+0.2,1,0.2},{x+0.8,2.8,0.8},0.,i==0});
            }
            tracks.finish(ground);
            assert(tracks.collect(frame));
            for(auto const& b:frame) assert(b.x<60);
            s::Snapshot current;
            assert(current.assign(frame));
            current.diff(previous,dirty);
            assert(dirty.pending()>0);
            bool priority=false;
            dirty.drain(64,[&](s::Region r){priority|=r.player;return true;});
            assert(priority);
            assert(!dirty.pending());
            previous=std::move(current);
            assert(!tracks.begin(1,eye,config));
        }
        // A player stepping into an identical mob-shaped depression cannot
        // lower the density again. Priority is granted only on a real carve.
        assert(tracks.begin(1,eye,config));
        tracks.consider({{10.2,1,0.2},{10.8,2.8,0.8},0.,true});
        tracks.finish(ground);
        assert(!tracks.collect(frame));
        assert(!tracks.begin(1,eye,config));
        assert(tracks.begin(1,eye,config));
        tracks.finish([](SnowKey){return 0;});
        assert(tracks.collect(frame));
        s::Snapshot removed;
        assert(removed.assign(frame));
        removed.diff(previous,dirty);
        assert(dirty.pending()>0);
        dirty={};
    }
    std::cout<<"Snow edit halo, priority, 20 walking samples, nearest six actors and stale-track removal passed\n";
}
