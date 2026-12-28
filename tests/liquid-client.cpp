#include "client/LiquidClient.h"
#include <cassert>
#include <iostream>

using namespace physics_pro::liquid;
using physics_pro::Vector;

static void input() {
    ClientUse c;
    using Path=ClientUse::Path;
    auto tap=[&] {c.event(1,false);c.event(0,false);};
    auto tick=[&] {return c.sample(10,42,true,false);};
    auto const a=blockTarget({1,10,3},5);
    auto const b=blockTarget({7,12,6},1);
    auto const late=blockTarget({22,5,15},0);
    constexpr Outlet order[]{Outlet::Down,Outlet::Up,Outlet::North,Outlet::South,Outlet::West,Outlet::East};
    for(unsigned i=0;i<6;++i) assert(blockTarget({},i)->face==order[i]);
    assert(!blockTarget({},6) && !blockTarget({},255) && !blockTarget({30000001,0,0},0));
    c.request(10,42,Path::Build,a);
    assert(!tick().native); // no owner before first sample
    tap();
    c.request(10,42,Path::Build,b);
    c.request(10,42,Path::ItemOn,a);
    c.request(10,42,Path::Air);
    auto frame=tick();
    assert(frame.use.presses==1 && frame.native && frame.count==1 && !frame.ambiguous);
    assert(frame.target(0,late)->block==a->block && frame.target(1,late)->block==late->block);
    Sources sources;
    auto apply=[&](unsigned i) {
        return sources.input(frame.use.down,frame.use.blocked,true,true,frame.target(i,late),{},{},frame.use.presses!=0);
    };
    assert(apply(0).change==Change::Added);
    assert((sources.active()[0].key==BlockKey{2,10,3}));
    c.request(10,42,Path::Build,a);
    frame=tick();
    assert(frame.use.down && !frame.use.presses && apply(0).change==Change::None);
    tap();c.request(10,42,Path::Build,a);
    tap();c.request(10,42,Path::Build,b);
    frame=tick();
    assert(frame.count==2 && apply(0).change==Change::Removed && apply(1).change==Change::Added);
    assert((sources.active()[0].key==BlockKey{7,13,6}));
    tap();tap();c.request(10,42,Path::Build,a);
    frame=tick();
    assert(frame.ambiguous && !frame.count && frame.target(0,late)->block==late->block);
    for(unsigned i=0;i<9;++i){tap();c.request(10,42,Path::Build,b);}
    frame=tick();
    assert(frame.ambiguous && !frame.count && frame.use.overflow==1);
    c.request(10,42,Path::Air);
    frame=tick();
    assert(frame.use.down && !frame.target(0,{}));
    assert(!tick().use.down);
    c.request(11,42,Path::Build,b);
    c.request(10,41,Path::Build,b);
    assert(!tick().native);
    tap();c.request(10,42,Path::Build,b);
    frame=c.sample(10,41,true,false);
    assert(!frame.native && !frame.count && !frame.use.down);
    tick();tap();c.request(10,42,Path::Build,b);
    assert(c.sample(10,42,false,false).use.blocked);
    assert(!tick().use.down);
    tap();c.request(10,42,Path::Build,b);
    c.clear();
    assert(!tick().use.down);
    c.event(1,true);
    frame=tick();
    assert(!frame.use.down && frame.use.cancelled==1);
}

static void water() {
    unsigned calls=0;
    auto wet=[&]{++calls;return true;};
    assert(waterCell(true,false,wet) && !waterCell(false,true,wet) && !calls);
    assert(waterCell(false,false,wet) && calls==1);
    assert(!waterCell(false,false,[]{return false;}));
    assert(boundaryVoxel({},[](BlockKey){return Voxel::Water;})==Voxel::Empty);
    for(auto d:offsets)
        assert(boundaryVoxel({},[&](BlockKey k){return d==k?Voxel::Solid:Voxel::Water;})==Voxel::Water);
    for(auto v:{Voxel::Magma,Voxel::Solid,Voxel::Missing,Voxel::Empty})
        assert(boundaryVoxel({},[&](BlockKey){return v;})==v);
}

struct History {
    std::vector<Instance> samples;
    auto const& data() const {return samples;}
    template<class Draw> void positions(Draw draw) const {for(auto const& i:samples) draw(i);}
};

static void motion() {
    TickTrail trail;
    Solver solver;
    auto read=[](BlockKey){return Voxel::Empty;};
    auto sink=[](Contact,Vector){};
    solver.enqueue({{16000000,64,-20000000},Outlet::Down,1});
    auto const start=solver.world(solver.data().front().position);
    solver.advance(read,sink);
    trail.capture(solver);
    solver.advance(read,sink);
    unsigned count=0;
    solver.positions([&](Instance p){
        ++count;
        auto const joined=trail.joined(p);
        assert(squaredDistance(joined.previous,start)==0.);
        assert(squaredDistance(joined.position,p.position)==0. && joined.id==p.id && joined.radius==p.radius);
        assert(squaredDistance(p.previous,start)>0.);
        auto const marker=billboard(joined);
        assert(squaredDistance(marker.origin,start)==0.);
        assert(std::abs(marker.delta.y-(p.position.y-start.y))<1.e-6);
    });
    assert(count==1);
    History h{{{{},{.1,0,0},.1f,2},{{0,2,0},{.1,2,0},.1f,2}}};
    trail.capture(h);
    Instance p{{.1,0,0},{.2,0,0},.1f,2};
    assert(trail.joined(p).previous.x==0.);
    p.id=3;assert(trail.joined(p).previous.x==.1);
    p.id=2;p.previous.x=.10001;assert(trail.joined(p).previous.x==.10001);
    p.previous.x=.1;p.position.x=0;assert(trail.joined(p).previous.x==.1);
    p.position.x=.2;h.samples.push_back(h.samples[0]);trail.capture(h);
    assert(trail.joined(p).previous.x==.1);
    h.samples={{{},{.7,0,0},.1f,2}};trail.capture(h);
    p.previous.x=.7;p.position.x=1.4;assert(trail.joined(p).previous.x==.7);
    h.samples.resize(maxCpuDroplets+1);trail.capture(h);
    p.previous.x=.7;p.position.x=1.2;p.radius=.4f;assert(trail.joined(p).previous.x==.7);
    trail.clear();assert(trail.joined(p).previous.x==.7);
}

static void renderBudget(unsigned count) {
    History before,after;
    for(unsigned i=0;i<count;++i) {
        Vector const start{.125*(i%144),64.,.125*(i/144)};
        Vector const middle{start.x,63.875,start.z},end{start.x,63.75,start.z};
        before.samples.push_back({start,middle,.12f,mixBits(i)});
        after.samples.push_back({middle,end,.12f,mixBits(i)});
    }
    TickTrail trail;
    trail.capture(before);
    std::reverse(after.samples.begin(),after.samples.end());
    unsigned matched=0;
    for(auto& p:after.samples) {
        p=trail.joined(p);
        matched+=p.previous.y==64.;
    }
    assert(matched==count);
    SurfaceFilter filter;
    auto stats=filter.submit(after,{0,64,0},{1024,32.f,.075f},[](Billboard b){
        assert(b.origin.y==64. && b.delta.y==-.25f);
    });
    assert(stats.ready && stats.seen==count && stats.sent==1024 && stats.overBudget==count-1024);
    unsigned sent=0;
    double last=-1;
    stockParticles(after,[&](Instance const& p){
        ++sent;
        last=p.position.z;
    });
    assert(sent==std::min(count,maxParticleDraws) && last==0.);
    unsigned tail=0;
    filter.submit(after,{0,64,0},{1024,32.f,.075f},[&](Billboard b){
        tail+=b.origin.z<1;
    });
    assert(tail>0);
}

static void outletChanges() {
    Sources s;
    BlockKey const left{-128,64,0},right{128,64,0},center{0,64,0};
    for(auto p:{left,center,right}) assert(s.add(p,Outlet::Up));
    std::vector<BlockKey> removed;
    auto retire=[&](BlockKey k){removed.push_back(k);};
    auto sample=[&](Vector camera,std::optional<SourceCell> cell){
        s.reconcile(camera,[&](BlockKey p)->std::optional<SourceCell>{
            if(p==center) return cell;
            return SourceCell{0,true};
        },retire);
    };
    // Exact inclusive radius, pre-existing occupied outlet, absent chunks.
    sample({0,64,0},SourceCell{1,false});
    sample({0,64,0},{});
    sample({0,64,0},SourceCell{1,false});
    sample({0,64,0},SourceCell{0,true});
    sample({0,64,0},SourceCell{2,true});
    assert(removed.empty());
    sample({.01,64,0},SourceCell{3,false});
    assert(removed.size()==2 && removed[0]==left && removed[1]==center);
    assert(s.active().size()==1 && s.active()[0].key==right);
    sample({-.01,64,0},{});
    assert(s.active().empty() && removed.back()==right);
    assert(s.add(center,Outlet::Down));
    sample({0,64,0},SourceCell{4,false});
    assert(s.active().size()==1);
}

int main() {
    input();water();motion();renderBudget(3072);renderBudget(maxCpuDroplets);outletChanges();
    std::cout<<"Liquid client acquisition, wet boundaries and two-step interpolation passed.\n";
}
