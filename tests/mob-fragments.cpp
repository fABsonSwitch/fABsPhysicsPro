#include "MobFragments.h"
#include <cassert>
#include <cstdio>
#include <fstream>

namespace rg=physics_pro::ragdoll;
namespace mf=rg::fragments;
namespace mesh=rg::mesh;
using rg::Vec;
using Mode=mf::Mode;
struct Box {
    std::array<mesh::Face,6> faces{};
    Vec size;
    explicit Box(Vec s={.5,.5,.5},bool mirror=false):size(s) {
        constexpr unsigned corners[6][4]={{6,7,3,2},{0,1,5,4},{0,1,3,2},{5,4,6,7},{4,0,2,6},{1,5,7,3}};
        for(unsigned i=0;i<6;++i) {
            auto& f=faces[i];
            f.texture=i;f.material=i+20;
            for(unsigned j=0;j<4;++j) {
                auto n=corners[i][(j+i)%4];
                Vec p=Vec{n&1?1.:0.,n&2?1.:0.,n&4?1.:0.}.times(s);
                if(mirror) p.x=-p.x;
                f.vertices[j]={{p.z+.4,p.y-.1,-p.x+.8},{},.25f+(j==1||j==2?.125f:0.f),.1f+(j>=2?.25f:0.f)};
            }
        }
    }
    mf::Cuboid cube() const {return {faces,size};}
};
static void checkPattern(unsigned variant,mf::Patterns const* imported) {
    Box box({.5,.5,.5},true);
    mf::Cuboid cubes[]{box.cube()};
    mf::Model model;
    unsigned calls=0;
    auto unit=[&]{return calls++==0?(float(variant)+.5f)/3.f:.75f;};
    assert(model.bind(Mode::FracturedBlood,cubes,{},.5f,unit,imported));
    assert(model.parts().size()==(variant?7:8) && model.rig().joints.empty());
    assert(calls==model.parts().size()+4);
    double mass=0;
    for(auto const& p:model.parts()) {
        mass+=p.mass;
        assert(p.seed.angular.sq()==0 && p.lifetime==6.25f);
        assert(p.seed.velocity.x==(p.begin==0?2.25:0.));
        auto const s=p.seed.size;
        assert(std::abs(.1*s.x*s.y*s.z-p.mass)<1.e-12);
    }
    double const volumes[]{.881298486667041,.9022902119238397,.8906293929217716};
    size_t const expected[]{272,194,238};
    if(imported) assert(model.triangleCount()==expected[variant]);
    assert(std::abs(mass-.0125*(imported?volumes[variant]:1.))<1.e-8);
    rg::Dynamics d;
    assert(d.initialize(model.rig(),model.seeds()));
    unsigned sides=0,inside=0;
    assert(model.draw(d,.5,[&](mesh::Triangle const& t,Vec tint,float opacity) {
        assert(t.material==t.texture+20 && t.texture<6 && opacity==1.f);
        if(tint.y==0.) {assert(tint.x==.6 && tint.z==0 && t.texture==3);++inside;}
        else sides|=1u<<t.texture;
        auto const& f=box.faces[t.texture].vertices;
        auto const h=f[1].position-f[0].position,v=f[3].position-f[0].position;
        for(auto const& p:t.vertices) {
            assert(std::abs(p.normal.sq()-1.)<1.e-9);
            assert(p.u>=.25f && p.u<=.375f && p.v>=.09999f && p.v<=.35001f);
            if(tint.y!=0.) {
                auto q=f[0].position+h*((p.u-.25)/.125)+v*((p.v-.1)/.25);
                assert((p.position-q).sq()<(imported?1.e-5:1.e-12));
            }
        }
    }));
    assert(sides==63 && inside>0);
    std::printf("%s variant %u pieces %zu triangles %zu cuts %u\n",imported?"private":"generated",variant,
                model.parts().size(),model.triangleCount(),inside);
}
static void limits() {
    Box big,small({.25,.25,.5}),tiny({.01,.01,.01});
    mf::Cuboid cubes[]{big.cube(),small.cube(),tiny.cube()};
    mf::Model model;
    auto unit=[] {return .25f;};
    assert(model.bind(Mode::Blocky,cubes,{},.5f,unit));
    assert(model.parts().size()==3 && model.triangleCount()==36);
    for(auto const& p:model.parts()) assert(p.seed.velocity.y==-2.25);
    assert(model.bind(Mode::Fractured,cubes,{},.5f,unit));
    assert(model.parts().size()==9 && model.parts().back().cuboid==1);
    rg::Dynamics d;
    assert(d.initialize(model.rig(),model.seeds()));
    assert(model.draw(d,0.,[](auto const&,Vec tint,float){assert(tint.x==1 && tint.y==1 && tint.z==1);}));
    assert(!model.bind(Mode::Fractured,cubes,{},.5f,[]{return 1.f;}));
    assert(model.parts().size()==9);
    std::swap(big.faces[0],big.faces[2]);
    assert(!model.bind(Mode::Blocky,cubes,{},.5f,unit));
    assert(!model.bind(Mode::Fractured,{cubes+2,1},{},.5f,unit));
    // Only pre-pose volume selects the branch. A float .04 lies just
    // below the double literal used by the mod. The next float splits.
    auto edge=small.cube();
    edge.size={1.,1.,.04f};
    assert(model.bind(Mode::Fractured,{&edge,1},{},.5f,unit) && model.parts().size()==1);
    edge.size.z=std::nextafter(.04f,1.f);
    assert(model.bind(Mode::Fractured,{&edge,1},{},.5f,unit) && model.parts().size()==8);
    edge.size.z=.0001f;
    assert(!model.bind(Mode::Fractured,{&edge,1},{},.5f,unit));
    edge.size.z=std::nextafter(.0001f,1.f);
    assert(model.bind(Mode::Fractured,{&edge,1},{},.5f,unit) && model.parts().size()==1);
}
static void fade() {
    Box box;
    mf::Cuboid cubes[]{box.cube(),box.cube()};
    mf::Model m;
    rg::Settings settings;
    settings.lifetime=.5;settings.variance=1.;
    unsigned draws=0;
    assert(m.bind(Mode::Blocky,cubes,settings,.5f,[&]{return draws++==4?.25f:0.f;}));
    assert(m.parts()[0].lifetime==.5f && m.parts()[1].lifetime==.75f);
    rg::Dynamics d;
    assert(d.initialize(m.rig(),m.seeds()));
    m.advanceTime(.5);
    assert(!m.expired());
    unsigned visible=0;
    assert(m.draw(d,1.,[&](mesh::Triangle const& t,Vec,float opacity){
        assert(t.source==1 && opacity==.5f);
        for(auto const& p:t.vertices) assert(std::abs((p.position-d.pose(1)->position).sq()-.046875)<1.e-10);
        ++visible;
    },{.5f,rg::policy::AnimationType::ShrinkAndVanish}));
    assert(visible==12);
    m.advanceTime(.25);
    assert(m.expired());
    assert(m.draw(d,1.,[](auto const&,Vec,float){assert(false);}));
}
int main(int argc,char** argv) {
    limits();fade();
    mf::Patterns assets;
    assert(!assets.load(0,"o test\nv 0 1 nan\nf 1/2/3\n") && !assets.loaded(0));
    for(unsigned i=0;i<3;++i) {
        checkPattern(i,nullptr);
        if(argc==4) {
            std::ifstream stream(argv[i+1],std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(stream)),{});
            assert(assets.load(i,bytes));
            assert(!assets.load(i,"") && assets.loaded(i));
            checkPattern(i,&assets);
        }
    }
    std::puts("mob fragments passed");
}
