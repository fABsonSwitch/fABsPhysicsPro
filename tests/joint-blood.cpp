#include "JointBlood.h"
#include "MobFragments.h"
#include <cassert>
#include <cstdio>

namespace rg=physics_pro::ragdoll;
namespace blood=rg::blood;
using rg::Vec;
using rg::Separation;
using Triangle=rg::mesh::Triangle;
static rg::Settings const enabled{rg::Mode::BreakableBlood};
static Separation const split[]{{0,1,{3,2,1},1,0}};
static bool near(Vec a,Vec b) {return (a-b).sq()<1.e-16;}
static void distribution() {
    blood::Burst burst;
    unsigned index=0;
    float const stream[]{0.f, .5f,.25f,.5f, .5f,.75f,.5f,.5f, .25f,.5f,.75f};
    assert(burst.spawn(split,enabled,[&]{return stream[index++];},{1}));
    assert(index==11 && burst.requested()==8 && burst.particles().size()==1);
    auto const& drop=burst.particles().front();
    assert(drop.separation==0 && drop.lifetime==1.6f && drop.seed.size.x==double(.095f));
    assert(near(drop.seed.position,{3,2,1}));
    assert(near(drop.seed.velocity,{0,2,0}) && near(drop.seed.angular,{1,2,3}));
    assert(std::lround(drop.tint.x*255.)==166 && std::lround(drop.tint.y*255.)==21 && drop.tint.z==drop.tint.y);
    assert(burst.spawn(split,enabled,[]{return .5f;}));
    assert(burst.particles().size()==14);
    for(auto const& p:burst.particles()) assert(p.seed.velocity.sq()==0. && near(p.seed.angular,{2,2,2}));
    assert(burst.spawn(split,enabled,[]{return std::nextafter(1.f,0.f);}));
    assert(burst.requested()==19);
    for(auto const& p:burst.particles()) {
        assert(std::abs(std::sqrt(p.seed.velocity.sq())-3.)<1.e-6 && p.seed.angular.x<4.);
        assert(p.seed.size.x<=.111 && p.lifetime<=3.1f);
    }
}
static void safety() {
    blood::Burst burst;
    auto settings=enabled;
    auto zero=[] {return 0.f;};
    assert(!burst.spawn(split,{},zero));
    assert(!burst.spawn(split,{rg::Mode::Breakable},zero));
    assert(!burst.spawn({},settings,zero));
    settings.jointBlood=.01f;
    assert(!burst.spawn(split,settings,zero));
    settings.jointBlood=0;
    assert(!burst.spawn(split,settings,zero));
    settings.jointBlood=.5f;
    auto events=std::array{split[0],Separation{1,2,{3,2,3},0,1}};
    assert(burst.spawn(events,settings,zero,{6}));
    assert(burst.requested()==8 && burst.particles().size()==6);
    assert(burst.particles()[4].separation==1 && near(burst.particles()[4].seed.position,{3,2,3}));
    events[1].position.x=std::numeric_limits<double>::quiet_NaN();
    assert(!burst.spawn(events,settings,zero));
    assert(!burst.spawn(split,settings,[]{return 1.f;}));
    assert(!burst.spawn(split,settings,zero,{rg::partCap+1}));
    assert(burst.particles().size()==6 && burst.requested()==8);
}
static void render() {
    blood::Burst burst;
    assert(burst.spawn(split,enabled,[]{return 0.f;},{1}));
    auto const& drop=burst.particles().front();
    assert(drop.remaining==.5f && drop.seed.size.x==double(.08f));
    physics_pro::debris::Air air;
    rg::mesh::Vertex a,b,c;
    unsigned faces=0;
    auto check=[&](Triangle const& t,Vec tint,float opacity) {
        assert(t.texture==7 && t.source==0 && near(tint,drop.tint) && opacity==1.f);
        auto const& v=t.vertices;
        if(faces%2==0) {a=v[0];b=v[1];c=v[2];}
        else {
            auto const d=v[2];
            assert(near(a.position,v[0].position) && near(c.position,v[1].position));
            assert(near(a.position+c.position,b.position+d.position));
            assert(near((b.position-a.position).cross(a.position-d.position).unit(),a.normal));
            assert(a.u==0 && a.v==0 && c.u==1 && c.v==1);
            assert(std::abs(std::sqrt((b.position-a.position).sq())-.04)<1.e-6);
        }
        ++faces;
    };
    assert(burst.advance(.25,air).steps==10);
    assert(burst.draw(.5,check,7) && faces==12);
    assert(burst.advance(.25,air).steps==10 && burst.expired());
    assert(burst.draw(1.,check,7) && faces==12);
}
struct Floor {
    bool visit(physics_pro::debris::Bounds,auto&& callback) const {
        callback(rg::Plane{{0,1,0},0});
        return true;
    }
};
static void trigger() {
    rg::Part pieces[2]{};
    pieces[0].offset={.5,0,0};pieces[1].offset={-.5,0,0};
    rg::Connection edges[]{{0,1}};
    rg::Seed seeds[]{{{.5,1,0},{1,1,1},{1,0,0}},{{-.5,1,0},{1,1,1},{-1,0,0}}};
    rg::Dynamics sim;
    assert(sim.initialize(*rg::load(pieces,edges,enabled),seeds));
    physics_pro::debris::Air air;
    assert(sim.advance(.025,air).broken==1);
    blood::Burst burst;
    assert(burst.spawn(sim.breaks(),enabled,[]{return .5f;},{2}));
    assert(sim.advance(.025,air).broken==0 && sim.breaks().empty());
    assert(near(burst.particles()[0].seed.position,{0,1,0}));
    Floor floor;
    unsigned contacts=0;
    for(int i=0;i<20;++i) contacts+=burst.advance(.05,floor).contacts;
    assert(contacts>0);
}
static void cutFaces() {
    namespace mf=rg::fragments;
    std::array<rg::mesh::Face,6> faces{};
    constexpr int corners[6][4]={{6,7,3,2},{0,1,5,4},{0,1,3,2},{5,4,6,7},{4,0,2,6},{1,5,7,3}};
    for(unsigned i=0;i<6;++i) for(unsigned j=0;j<4;++j) {
        int const n=corners[i][j];
        faces[i].texture=i;
        faces[i].vertices[j]={{n&1?.5:0,n&2?.5:0,n&4?.5:0},{},j==1||j==2?1.f:0.f,j>=2?1.f:0.f};
    }
    mf::Cuboid cubes[]{{faces,{.5,.5,.5}}};
    for(auto mode:{mf::Mode::Fractured,mf::Mode::FracturedBlood}) {
        mf::Model model;
        assert(model.bind(mode,cubes,{},.5f,[]{return .5f;}));
        rg::Dynamics sim;
        assert(sim.initialize(model.rig(),model.seeds()) && sim.breaks().empty());
        unsigned cuts=0,exterior=0;
        assert(model.draw(sim,1.,[&](Triangle const& t,Vec tint,float) {
            if(tint.y==0.) {
                assert(near(tint,{.6,0,0}) && t.texture==3);
                ++cuts;
            } else {assert(near(tint,{1,1,1}));++exterior;}
        }));
        assert((cuts>0)==(mode==mf::Mode::FracturedBlood) && exterior>0);
    }
}
int main() {
    distribution();safety();render();trigger();cutFaces();
    std::puts("joint blood passed: spawn, packed color, launch, expiry, terrain, native quads and fractured tint");
}
