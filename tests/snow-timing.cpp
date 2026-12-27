#include "SnowTracks.h"
#include "SnowUpdates.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace physics_pro;
namespace s=physics_pro::snow_terrain;
using Blocks=std::vector<FppSnowBlockV1>;

// Mirror v190b threshold and reset, rather than carrying fractional overshoot.
static bool javaTrack(double& time,double dt) {
    if(dt<=0.) return false;
    time+=dt;
    if(time<.1) return false;
    time=0.;
    return true;
}
static void cadence() {
    double clock=0.;
    assert(!javaTrack(clock,.05) && !javaTrack(clock,0.) && javaTrack(clock,.05));
    assert(javaTrack(clock,.31) && !javaTrack(clock,.01));
    for(int hz:{20,30,60,90,120,144}) {
        double t=0.; int frames=0;
        do ++frames;while(!javaTrack(t,1./hz));
        std::printf("Java equal dt %d Hz -> %d frames, %.2f ms\n",hz,frames,1000.*frames/hz);
    }
}
static int dispatch(bool player,bool corner,int count) {
    s::Changes pending;
    for(int i=0;i<count;++i) pending.touch({-16*(i+1)+8,8,8});
    SnowKey const key=corner?SnowKey{16,16,16}:SnowKey{24,24,24};
    auto b=snowBlock(key,8,2);
    b.priority=player?1:0;
    b.density[5]=-21;
    s::Snapshot frame;
    assert(frame.assign(std::span(&b,1)));
    frame.diff({},pending);
    int tick=0,owner=-1;
    while(pending.pending()) {
        auto n=pending.drain(4,[&](s::Region const& r){
            bool hit=true;
            for(int j=0;j<3;++j) hit&=(key[j]>=r.low[j] && key[j]<=r.high[j]);
            if(hit) {assert(owner==-1);owner=tick;}
            return true;
        });
        assert(n && n<=4);
        ++tick;
    }
    assert(owner>=0);
    std::printf("%s %s LOD pending=%d owner extra dispatch delay=%d ms\n",
        player?"player":"mob",corner?"corner":"inside",count,owner*50);
    assert(owner==0);
    return owner;
}
static std::vector<s::Point> mesh(s::Snapshot const& snaps,int quality) {
    s::Style style;
    style.quality=quality;
    s::SnowModulation density(style.resolution());
    std::vector<s::Point> points;
    auto read=[&](SnowKey k)->std::optional<s::Input> {
        return s::Input{k[1]==0?8:0,snaps.find(k)};
    };
    for(int x=-1;x<7;++x) for(int z=-1;z<2;++z)
        assert(s::buildBlock({x,0,z},style,read,[&](s::Quad const& q) {
            for(auto const& v:q)points.push_back(v.position);
        },true,0,&density));
    assert(!points.empty());
    return points;
}
static void testMoving(bool player,int q) {
    SnowTracks tracks;
    SnowConfig cfg;
    cfg.snowQuality=q;
    s::Snapshot carved;
    auto initial=mesh(carved,q);
    Blocks current;
    double clock=0.;
    auto read=[](SnowKey k){return k[1]==0?8:0;};
    auto sample=[&](int tick) {
        auto ready=tracks.begin(1,{2,2,.5},cfg);
        assert(ready==javaTrack(clock,.05) && ready==(tick%2==0));
        return ready;
    };
    for(int tick=1;tick<=20;++tick) {
        if(!sample(tick)) {if(tick==1) assert(tracks.collect(current) && current.empty());continue;}
        double x=.25*tick;
        tracks.consider({{x-.30,.75,.20},{x+.30,2.55,.80},0.,player});
        tracks.finish(read,true);
        assert(tracks.collect(current));
        assert(carved.assign(current));
        for(auto const& b:current) assert((b.priority!=0)==player);
    }
    auto final=mesh(carved,q);
    assert(initial!=final);
    // No remaining actors. The recorded mesh must survive nearby camera updates.
    for(int tick=21;tick<=1220;++tick) if(sample(tick)) {
        tracks.finish(read,true);
        assert(!tracks.collect(current));
    }
    // A distant change forces a new snapshot after the quiet interval.
    assert(!sample(1221) && sample(1222));
    tracks.consider({{22.2,.75,.2},{22.8,2.55,.8},0.,false});
    tracks.finish(read,true);
    Blocks after;
    assert(tracks.collect(after));
    s::Snapshot later;
    assert(later.assign(after));
    assert(mesh(later,q)==final);
    Blocks saved=current;
    assert(!sample(1223) && sample(1224));
    tracks.consider({{.20,.50,.20},{.80,2.3,.80},0.,false});
    tracks.finish(read,true);
    assert(tracks.collect(current));
    auto revisit=std::find_if(current.begin(),current.end(),[](auto const& b){return b.x==0 && b.y==0 && b.z==0;});
    assert(revisit!=current.end());
    assert(!revisit->priority);
    std::printf("moving %s n=%d stored=%zu vertices=%zu after 60s, mob recarve priority=%u\n",
        player?"player":"mob",cfg.snowQuality?4:2,saved.size(),final.size(),unsigned(revisit->priority));
    // Force a fresh publication without touching the retained route.
    for(auto const& b:saved) if(b.x>=2) {
        auto old=std::find_if(current.begin(),current.end(),[&](auto const& a){return a.x==b.x && a.y==b.y && a.z==b.z;});
        assert(old!=current.end() && !std::memcmp(old->density,b.density,sizeof b.density));
    }
    assert(!tracks.begin(2,{2,2,.5},cfg) && tracks.collect(current) && current.empty());
}
int main() {
    cadence();
    for(bool player:{false,true}) {
        for(bool corner:{false,true}) for(int count:{0,32}) dispatch(player,corner,count);
        for(int q:{0,1}) testMoving(player,q);
    }
    std::puts("PASS");
}
