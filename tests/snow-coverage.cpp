#include "SnowTracks.h"
#include "SnowTerrain.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro;
namespace st=physics_pro::snow_terrain;
using st::SnowSample;
using st::SnowKind;
using Frame=std::vector<FppSnowBlockV1>;

static SnowBody body(double x,bool player=false) {
    return {{x+.2,1.,.2},{x+.8,2.8,.8},0.,player};
}

static void eligibility() {
    int reads=0;
    auto above=[&]{++reads;return "minecraft:snow_layer";};
    for(auto ground:{"grass","minecraft:grass_block","mycelium","minecraft:podzol"}) {
        assert(st::snowCandidate(ground,true) && !st::snowCandidate(ground,false));
        for(auto top:{"minecraft:snow_layer","snow","powder_snow"}) {
            auto const s=st::sampleSnowBlock(ground,1,true,[&]{return top;});
            assert(s.layers==8 && s.kind!=SnowKind::Unknown);
        }
        for(auto top:{"air","stone","other:snow","minecraft:snow_block","grass_block",""})
            assert(!st::sampleSnowBlock(ground,8,true,[&]{return top;}).layers);
        assert(!st::sampleSnowBlock(ground,8,false,above).layers);
    }
    for(auto other:{"other:snow","other:grass","minecraft:dirt","short_grass","other:podzol"})
        assert(!st::sampleSnowBlock(other,8,true,above).layers);
    for(int i=0;i<=9;++i) {
        auto const s=st::sampleSnowBlock("minecraft:snow_layer",i,true,above);
        assert(s.layers==(i>=1 && i<=8 ? i : 0));
    }
    assert(st::sampleSnowBlock("snow",0,false,above).kind==SnowKind::Full);
    assert(st::sampleSnowBlock("powder_snow",0,false,above).kind==SnowKind::Powder);
    assert(!reads);
}

static void flatTops() {
    for(int q:{0,1}) for(bool rounded:{false,true}) for(bool smooth:{false,true})
    for(float size:{0.f,.01f,.5f}) for(int depth=1;depth<=8;++depth) {
        st::Style style{q,rounded,smooth,true,size};
        int const n=style.resolution();
        double const expected=std::ceil(depth*n/8.)/n + (rounded && smooth ? .5*size : 0.);
        int tops=0;
        bool ok=st::buildBlock({-16,0,15},style,[&](st::Cell p){
            return st::Input{p[1]==0 ? depth : 0};
        },[&](st::Quad const& face){
            for(auto const& v:face) if(v.normal[1]>0.) {
                assert(v.normal[1]==1. && std::abs(v.position[1]-expected)<1e-8);
                ++tops;
            }
        });
        assert(ok && tops==4*n*n);
    }
}

static Frame select(std::vector<SnowBody> const& actors,SnowConfig config,Vector eye,
                    Vector const* position=nullptr,int* reads=nullptr) {
    SnowTracks tracks;
    assert(!tracks.begin(1,eye,config));
    assert(tracks.begin(1,eye,config));
    for(auto const& b:actors) {
        if(position) tracks.consider(b,*position);
        else tracks.consider(b);
    }
    tracks.finish([&](SnowKey p){
        if(reads) ++*reads;
        return p[1]==0 && p[2]==0 && (p[0]%3)==0 ? SnowSample{8,SnowKind::Full} : SnowSample{};
    },true);
    Frame frame;
    assert(tracks.collect(frame));
    return frame;
}

static void selection() {
    SnowConfig config;
    auto const player=body(18,true);
    auto f=select({player,body(9),body(6),body(15),body(3),body(12),body(0)},config,{.5,1.,.5});
    assert(f.size()==6);
    for(int i=0;i<6;++i) assert(f[i].x==3*i && !f[i].priority);
    config.snowTrackEntities=1;
    // Equal distances preserve insertion order. The half-voxel shift changes
    // the nearer actor at a point just to the right of the tie.
    f=select({body(0),body(3,true)},config,{1.75,1.,.5});
    assert(f.size()==1 && f[0].x==0);
    f=select({body(0),body(3,true)},config,{1.76,1.,.5});
    assert(f.size()==1 && f[0].x==3 && f[0].priority);
    Vector pos{48.,48.,48.};
    assert(select({body(0)},config,{},&pos).size()==1);
    pos.z+=.00001;
    assert(select({body(0)},config,{},&pos).empty());
    pos.x=std::numeric_limits<double>::quiet_NaN();
    assert(select({body(0)},config,{},&pos).empty());
    // Fair mode should leave the second actor a share of the bounded reads.
    auto huge=body(0);
    huge.low.x=huge.low.z=-400;
    huge.high.x=huge.high.z=400;
    config.snowTrackEntities=2;
    int reads=0;
    f=select({huge,player},config,{},nullptr,&reads);
    assert(reads>1024 && reads<=2048);
    assert(std::any_of(f.begin(),f.end(),[](auto const& e){return e.x==18 && e.priority;}));
}

static void persistence(int quality,double stride) {
    SnowConfig c;
    c.snowQuality=quality;
    SnowTracks tracks;
    Frame frame;
    Vector const eye{.5,2.,.5};
    SnowSample snow{8,SnowKind::Full};
    auto tick=[&](int i) {
        assert(!tracks.begin(1,eye,c));
        assert(tracks.begin(1,eye,c));
        if(i>=0) tracks.consider(body(i*stride,true));
        tracks.finish([&](SnowKey k){return k[1]==0 && k[2]==0 ? snow : SnowSample{};},true);
        return tracks.collect(frame);
    };
    for(int i=0;i<=20;++i) tick(i);
    for(int i=0;i<=int(stride*20);++i) {
        auto at=std::find_if(frame.begin(),frame.end(),[&](auto const& b){return b.x==i;});
        assert(at!=frame.end() && at->priority);
    }
    assert(!tick(-1)); // Motion ending does not refill the depression.
    snow.kind=SnowKind::Powder;
    assert(tick(-1) && frame.empty());
    assert(tick(0) && !frame.empty());
    tracks.invalidate({0,0,0});
    assert(tracks.collect(frame));
    assert(std::none_of(frame.begin(),frame.end(),[](auto const& b){return b.x==0;}));
    assert(tick(0));
    snow={};
    assert(tick(-1) && frame.empty());
}

int main() {
    eligibility();
    flatTops();
    selection();
    for(int q:{0,1}) for(double stride:{.43,.56}) persistence(q,stride);
    std::cout<<"Snow eligibility, 192 flat top checks, nearest six, range, bounded reads and track replacement passed\n";
}
