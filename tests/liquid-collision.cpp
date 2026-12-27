#include "LiquidSolver.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::liquid;

int main() {
    using namespace collision;
    VoxelFrame frame;
    uint32_t rawCalls=0;
    Voxel type=Voxel::Solid;
    auto block=[&](BlockKey key){
        ++rawCalls;
        return key==BlockKey{} ? type : Voxel::Empty;
    };
    auto cached=frame.begin(block);
    for(int i=0;i<100;++i) {
        assert(cached({})==Voxel::Solid);
        assert(cached.solidMask({})==0);
    }
    assert(rawCalls==7);
    type=Voxel::Water;
    auto next=frame.begin(block);
    assert(next({})==Voxel::Water && rawCalls==8);
    V p{1.125f,.5f,.5f};
    Contact sink{};
    Normals normals{};
    assert(process<Stage::Final>(p,p,.125f,{},next,&sink,&normals,.2f));
    p.x=1.12499f;
    assert(!process<Stage::Final>(p,p,.125f,{},next,&sink,&normals,.2f));
    assert(sink.type==Voxel::Water && sink.key==BlockKey{});
    p={1.5f,.5f,.5f};
    assert(!process<Stage::Integrate>(p,{-.5f,.5f,.5f},.125f,{},next,&sink));
    assert(process<Stage::Apply>(p,{-.5f,.5f,.5f},.125f,{},next));
    auto floor=[](BlockKey key){return key.y<0 ? Voxel::Solid : Voxel::Empty;};
    auto solid=frame.begin(floor);
    p={1,.08f,0};
    assert(process<Stage::Final>(p,p,.05f,{},solid,&sink,&normals,.15f));
    assert(normals.count==1 && normals.data[0].y==1.f);
    p={.99f,-.025f,.5f};
    assert(process<Stage::Integrate>(p,{1.01f,.25f,.5f},.05f,{},solid,&sink));
    assert(p.y>=.04999f && p.y<.0502f && p.x==.99f);

    // Differential comparison against the direct scanner. Exercise repeated
    // hash collisions, mixed solid/sink cells and negative coordinates.
    auto scene=[](BlockKey k){
        uint32_t const bits=mixBits(spatialHash(k))%11u;
        return bits<4 ? Voxel::Solid : bits==4 ? Voxel::Water : bits==5 ? Voxel::Magma :
            bits==6 ? Voxel::Missing : Voxel::Empty;
    };
    auto view=frame.begin(scene);
    uint32_t seed=1;
    auto random=[&]{return unitFloat(seed++);};
    auto compare=[&]<Stage stage>(V a,V guide,float radius,BlockKey origin){
        V b=a;
        Contact c{},d{};
        Normals l{},r{};
        bool first=process<stage>(a,guide,radius,origin,scene,&c,&l,radius+.09f);
        bool second=process<stage>(b,guide,radius,origin,view,&d,&r,radius+.09f);
        assert(first==second && (a-b).square()==0 && c.key==d.key && c.type==d.type);
        assert(l.count==r.count);
        for(int j=0;j<l.count;++j) assert((l.data[j]-r.data[j]).square()==0);
    };
    for(int i=0;i<20000;++i) {
        V a{random()*20-10,random()*10-5,random()*20-10};
        auto guide=a+V{random()-.5f,random()-.5f,random()-.5f};
        auto radius=.02f+.15f*random();
        BlockKey origin{(i%32)*7-80,i%4,-i%23};
        compare.template operator()<Stage::Integrate>(a,guide,radius,origin);
        compare.template operator()<Stage::Apply>(a,guide,radius,origin);
        compare.template operator()<Stage::Final>(a,a,radius,origin);
    }
    std::puts("60000 collision comparisons, per-step invalidation, tangency and seams passed");
}
