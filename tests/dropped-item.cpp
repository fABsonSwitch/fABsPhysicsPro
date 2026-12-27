#include "DroppedItem.h"
#include <bit>
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::dropped;
static uint32_t bits(float value) {return std::bit_cast<uint32_t>(value);}
static bool near(Vec a,Vec b) {return (a-b).sq()<1.e-13;}

static void rotation() {
    float spin=0;
    Input item{.0625,64,1.f,1.f,false,false,"minecraft:apple"};
    struct Step {float partial,speed;bool wet;uint32_t spin,pitch;};
    constexpr Step expected[]{
        {1.f,1.f,false,0x3ccccccd,0x3fcc430e},
        {.125f,1.35f,false,0x3cef5c29,0x3fcccd4c},
        {.82f,0.f,true,0x3d194467,0x3fcdd9fe},
        {.25f,2.f,false,0x3d4c779a,0x3fcf7398}
    };
    for(auto const& s:expected) {
        item.partial=s.partial;
        item.inWater=s.wet;
        auto p=extract(spin,item,{true,s.speed}).value();
        assert(bits(p.spin)==s.spin && bits(p.pitch)==s.pitch && bits(spin)==s.spin);
        assert(p.yaw==1.f && !p.block);
    }
    float prior=spin;
    assert(extract(spin,item,{true,0.f})->spin==prior);
    item.partial=0.f;
    assert(extract(spin,item)->spin==prior);
    item.partial=1.f;
    item.modelDepth=std::nextafter(.0625,1.);
    item.grounded=true;
    auto block=extract(spin,item).value();
    assert(block.block && block.copies==1 && spin==prior && block.translations[0].y==double(-.145f));
    item.typeName="custom:trident";
    assert(extract(spin,item)->spin==prior);
    for(auto name:{"minecraft:trident","minecraft:spyglass","trident","spyglass"}) {
        spin=.45f;
        item.typeName=name;
        auto landed=extract(spin,item).value();
        assert(landed.block && landed.copies==1 && spin==0.f);
    }
    item.modelDepth=.0625;
    item.typeName="minecraft:apple";
    spin=.7f;
    assert(extract(spin,item)->spin==0.f);
}

static void placement() {
    int const counts[]{0,1,2,16,17,32,33,48,49,64,127};
    unsigned const copies[]{0,1,2,2,3,3,4,4,5,5,5};
    for(size_t i=0;i<std::size(counts);++i) assert(displayCount(counts[i])==copies[i]);
    Input item{.03,64,std::numbers::pi_v<float>*.5f,.25f,true,false,{}};
    float spin=.3f;
    auto p=extract(spin,item).value();
    assert(p.copies==5 && near(p.rotate({0,1,0}),{1,0,0}));
    uint32_t const expected[]{0xbe4ccccd,0xbe19999a,0xbdccccce,0xbd4ccccf,0xb2000000};
    for(unsigned i=0;i<p.copies;++i) {
        assert(bits(float(p.translations[i].z))==expected[i]);
        assert(near(p.point({},i),{0,.2-.05*i,0}));
    }
    item.modelDepth=.5;
    auto block=extract(spin,item).value();
    assert(block.copies==1 && near(block.point({}),{-.145,0,0}));
}
static void lifetime() {
    Tracker cache(2);
    Input i{.03,1,.25f,1.f,false,false,"minecraft:apple"};
    assert(cache.sample(21,2,10,i)->spin==.025f);
    assert(cache.sample(21,2,10,i)->spin==.025f);
    assert(cache.sample(21,3,11,i)->spin==.05f);
    assert(!cache.sample(21,4,12,i,{false,1}));
    assert(cache.sample(21,305,8000,i)->spin==.075f); // no offscreen catch-up
    assert(cache.sample(22,1,8000,i)->spin==.025f);
    assert(!cache.sample(23,1,8000,i) && cache.size()==2);
    assert(cache.sample(21,0,8001,i)->spin==.025f);
    i.bobOffset=.5f;
    assert(cache.sample(21,1,8002,i)->spin==.025f);
    assert(cache.retain([](uint64_t id){return id==21;})==1);
    assert(cache.sample(23,1,8002,i) && cache.erase(21));
    i.count=0;
    assert(!cache.sample(23,1,8003,i) && cache.size()==0);
    i.count=1;
    assert(cache.sample(24,1,8004,i));
    cache.clear();
    assert(cache.size()==0 && !cache.sample(0,1,8005,i));
}
static void malformed() {
    float spin=.25f;
    Input i{.0625,1,0,1,true,false,{}};
    assert(!extract(spin,i,{true,-1.f}));
    i.partial=std::numeric_limits<float>::quiet_NaN();
    assert(!extract(spin,i));
    i.partial=.5f;i.modelDepth=-1;
    assert(!extract(spin,i));
    i.modelDepth=std::numeric_limits<double>::infinity();
    assert(!extract(spin,i));
    i.modelDepth=1.;i.count=-1;
    assert(!extract(spin,i) && spin==.25f);
}
int main() {
    rotation();placement();lifetime();malformed();
    std::puts("dropped-item poses passed: angular sequence, landing, stack order, motion, deduplication and cleanup");
}
