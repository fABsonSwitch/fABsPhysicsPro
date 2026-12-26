#include "SnowTracks.h"
#include "BoatRegistry.h"
#include <cassert>
#include <iostream>
#include <thread>
#include <atomic>
#include <cstring>

using namespace physics_pro;
int main() {
    SnowConfig s;
    assert(validSnow(s) && s.snowPhysics && s.snowTracks && s.snowQuality==0);
    assert(s.snowTrackEntities==6 && s.snowTrackDistance==48.);
    s.snowTrackEntities=61;
    assert(!validSnow(s));
    s={}; s.snowTrackDistance=NAN;
    assert(!validSnow(s));
    s={}; s.snowQuality=-1;
    assert(!validSnow(s));
    s={};
    for(int n:{2,4}) for(int layers=1;layers<=8;++layers) {
        assert(layerCount(layers/8.)==layers);
        auto block=snowBlock({-2,4,5},layers,n);
        for(int j=0;j<n*n*n;++j)
            assert(block.density[j]==(j/(n*n)<int(std::ceil(layers*n/8.))?127:-127));
    }
    assert(!layerCount(NAN) && !layerCount(0) && !layerCount(2));
    SnowBody player{{0.2,1,0.2},{0.8,2.8,0.8},0.,true};
    RoundBox shape(player,2);
    assert(shape.value(0,1,0)==38 && shape.value(0,0,0)==127);
    assert(shape.value(0,2,0)==-38);
    SnowBody wide{{-0.75,0,-0.25},{1.25,2,0.75},0.,false};
    RoundBox a(wide,2);
    wide.yaw=std::numbers::pi/2;
    RoundBox b(wide,2);
    assert(a.value(2,1,0)<0 && b.value(2,1,0)>0);
    SnowTracks tracks;
    std::vector<FppSnowBlockV1> frame;
    assert(!tracks.begin(1,{0,1,0},s));
    assert(tracks.collect(frame) && frame.empty());
    auto tick=[&](Vector eye={0,1,0}) {
        assert(tracks.begin(1,eye,s));
    };
    auto idle=[&](){assert(!tracks.begin(1,{0,1,0},s));};
    auto read=[](SnowKey const& key){return key==SnowKey{0,0,0}?8:0;};
    tick();
    tracks.consider(player);
    tracks.finish(read);
    assert(tracks.collect(frame) && frame.size()==1);
    assert(frame[0].resolution==2 && frame[0].priority);
    for(int i=0;i<8;++i) assert(frame[0].density[i]==(i>=4?38:127));
    idle();tick();
    tracks.consider(player);
    tracks.finish(read);
    assert(!tracks.collect(frame));
    idle();tick();
    tracks.finish([](SnowKey const&){return 4;});
    assert(tracks.collect(frame) && frame.empty());
    s.snowTrackEntities=1;
    idle();tick();
    auto mob=player;
    mob.player=false;
    mob.low.x-=4;mob.high.x-=4;
    tracks.consider(player);
    tracks.consider(mob);
    tracks.finish([](SnowKey const& k){ return k[1]==0 && k[2]==0 && (k[0]==0 || k[0]==-4) ? 8:0; });
    assert(tracks.collect(frame) && frame.size()==1 && frame[0].x==0);
    idle();tick({-4,1,0});
    tracks.consider(player);
    tracks.consider(mob);
    tracks.finish([](SnowKey const& k){ return k==SnowKey{-4,0,0} ? 8:0; });
    assert(tracks.collect(frame) && frame.size()==1 && frame[0].x==-4 && !frame[0].priority);
    idle();tick({100,1,0});
    tracks.consider(player);
    tracks.finish([](SnowKey const&){return 0;});
    assert(tracks.collect(frame) && frame.empty());
    s.snowQuality=1;
    idle();tick();
    tracks.consider(player);
    tracks.finish(read);
    assert(tracks.collect(frame) && frame.size()==1 && frame[0].resolution==4);
    assert(frame[0].density[53]==12);
    auto saved=frame;
    assert(!tracks.begin(2,{0,1,0},s) && tracks.collect(frame) && frame.empty());
    s.snowTracks=false;
    assert(!tracks.begin(2,{0,1,0},s));
    s={};
    assert(!tracks.begin(1,{0,1,0},s));
    tick();
    auto huge=player;
    huge.low.x=huge.low.z=-400;
    huge.high.x=huge.high.z=400;
    tracks.consider(huge);
    int reads=0;
    tracks.finish([&](SnowKey const&){++reads;return 0;});
    assert(reads==2048);
    assert(!fABsPhysicsPro_GetSnowApi(1));
    enableBoats();
    assert(!fABsPhysicsPro_GetSnowApi(2));
    auto* api=fABsPhysicsPro_GetSnowApi(1);
    assert(api && api->version==1 && api->size==sizeof(*api));
    auto copy=saved;
    publishSnow(copy);
    FppSnowBlockV1 out{};
    uint64_t revision=0;
    assert(api->copy(nullptr,0,&revision)==1 && revision!=0);
    assert(api->copy(&out,0,nullptr)==1 && out.layers==0);
    assert(api->copy(&out,1,nullptr)==1 && !std::memcmp(&out,&saved[0],sizeof(out)));
    std::atomic<bool> done=false;
    std::thread reader([&](){
        do {
            uint64_t v=0;
            auto count=api->copy(&out,1,&v);
            assert(v>=revision && count<=1);
            if(count) assert(!std::memcmp(&out,&saved[0],sizeof(out)));
        } while(!done.load());
    });
    for(int i=0;i<1000;++i) {
        clearSnow();
        copy=saved;
        publishSnow(copy);
    }
    done=true;
    reader.join();
    clearSnow();
    assert(!api->copy(nullptr,0,nullptr));
    disableBoats();
    assert(!fABsPhysicsPro_GetSnowApi(1));
    std::cout<<"Snow layers, signed densities, actor order, eviction, bounds and concurrent snapshots passed\n";
}
