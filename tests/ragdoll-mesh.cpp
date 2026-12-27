#include "RagdollMesh.h"
#include <cassert>
#include <cstdio>
#include <limits>

namespace rg=physics_pro::ragdoll;
namespace rm=physics_pro::ragdoll::mesh;
using rg::Vec;
static bool near(Vec a,Vec b) {return (a-b).sq()<1.e-18;}
static Vec normal(rm::Triangle const& t) {
    auto const& v=t.vertices;
    return (v[1].position-v[0].position).cross(v[2].position-v[0].position).unit();
}
static rm::Face quad(Vec p,uint32_t material=1,uint32_t texture=3) {
    rm::Face f;
    f.vertices={rm::Vertex{p,{},0,0},{p+Vec{1,0,0},{},1,0},
                {p+Vec{1,1,0},{},1,1},{p+Vec{0,1,0},{},0,1}};
    f.material=material;f.texture=texture;
    return f;
}
static void named() {
    std::string label="hat";
    std::string_view roles[]{"head","body","right_arm","left_arm","right_leg","left_leg",label,"head"};
    rm::Face faces[8];
    rm::Source sources[8];
    for(unsigned i=0;i<8;++i) {
        Vec const point{.125*i,.5*i,.1*i};
        faces[i]=quad(point,9+i,40+i);
        sources[i]={roles[i],point,{&faces[i],1},i==7?1u:0u,{1,1,1},i>=6?Vec{}:Vec{1,1,.25}};
    }
    rm::Mesh model;
    assert(model.bind(rg::Layout::Player,sources));
    assert(model.rig().bodies.size()==6 && model.rig().attachments.size()==2);
    assert(model.triangleCount()==16 && model.sourceCount()==8 && model.cube(7)==1);
    label[0]='X';
    assert(model.role(6)=="hat" && model.role(99).empty());
    Vec const origin{30000001.25,64.,-7000000.5};
    auto seeds=model.seeds(origin);
    assert(near(seeds[0].position,origin+Vec{.5,.5,0}));
    rg::Dynamics d;
    assert(d.initialize(model.rig(),seeds));
    auto const original=faces[6];
    faces[6].vertices[0].u=.5f;
    faces[6].texture=2;
    unsigned emitted=0;
    assert(model.draw(d,1.,[&](rm::Triangle const& t) {
        auto const s=t.source;
        assert(s==emitted/2 && t.material==9+s && t.texture==40+s);
        auto const& face=s==6?original:faces[s];
        unsigned const indices[]{0,1+emitted%2,2+emitted%2};
        for(int k=0;k<3;++k) {
            auto const& src=face.vertices[indices[k]];
            auto const& dst=t.vertices[k];
            assert((src.position+origin-dst.position).sq()<1.e-16);
            assert(dst.u==src.u && dst.v==src.v && near(dst.normal,{0,0,1}));
        }
        ++emitted;
    }));
    assert(emitted==16);
}
static void motion() {
    rm::Face moving=quad({0,0,0},4,17),still=quad({-1,0,0}),hat=quad({.2,.1,.3});
    std::swap(hat.vertices[1],hat.vertices[3]);
    moving.vertices[0].normal={0,3,4};
    hat.count=3;
    hat.vertices[3].position.x=std::numeric_limits<double>::quiet_NaN(); // unused
    rm::Source src[]{
        {"arm",{0,.5,0},{&moving,1},0,{1,1,1},{1,1,.5}},
        {"torso",{},{&still,1},0,{1,1,1},{1,1,.5}},
        {"layer",{},{&hat,1}}
    };
    rg::Connection links[]{{0,1},{2,0,true,true}};
    rm::Mesh model;
    assert(model.bind(links,src,{rg::Mode::Breakable,.01f}));
    assert(model.triangleCount()==5);
    Vec const world{3,2,-1};
    auto seeds=model.seeds(world);
    seeds[0].velocity={5,0,0};
    seeds[0].angular={0,4,0};
    rg::Dynamics d;
    assert(d.initialize(model.rig(),seeds));
    physics_pro::debris::Air air;
    assert(d.advance(.025,air,{{},{}}).broken==1 && d.broken(0));
    for(double alpha:{0.,.5,1.}) {
        auto const pose=d.pose(0,alpha).value();
        unsigned seen=0;
        assert(model.draw(d,alpha,[&](rm::Triangle const& t) {
            if(t.source==0) {
                assert(t.material==4 && t.texture==17);
                assert(near(t.vertices[0].normal,pose.rotation.apply({0,.6,.8})));
                assert(near(normal(t),pose.rotation.apply({0,0,1})));
                assert(near(t.vertices[0].position,pose.position+pose.rotation.apply({-.5,-.5,0})));
            } else if(t.source==1) assert(near(t.vertices[0].position,world+Vec{-1,0,0}));
            else {
                assert(near(normal(t),pose.rotation.apply({0,0,-1})));
                for(unsigned k=0;k<3;++k) {
                    auto const local=hat.vertices[k].position-Vec{.5,.5,0};
                    assert(near(t.vertices[k].position,pose.position+pose.rotation.apply(local)));
                    assert(near(t.vertices[k].normal,normal(t)));
                }
            }
            ++seen;
        }));
        assert(model.draw(d,alpha,[&](rm::Triangle const& t) {
            if(t.source!=2) return;
            auto local=hat.vertices[0].position-Vec{.5,.5,0};
            assert(near(t.vertices[0].position,pose.position+pose.rotation.apply(local*.5)));
        },.5));
        assert(seen==5 && near(pose.position,world+Vec{.5+.125*alpha,.5,0}));
    }
}
static void scaling() {
    Vec const factor{2,.5,3};
    rm::Face faces[]{quad({}),quad({0,0,1})};
    faces[0].vertices[1].normal={1,1,0};
    for(auto& f:faces) for(auto& v:f.vertices) v=rm::scaled(v,factor).value();
    assert(!rm::scaled({},Vec{0,1,1}));
    assert(!rm::scaled({},Vec{1,-1,1}));
    rm::Source sections[]{{"main",{0,0,0},faces,0,factor},{"layer",{},{faces,1}}};
    rg::Connection links[]{{1,0,true,true}};
    rm::Mesh model;
    assert(model.bind(links,sections));
    auto seeds=model.seeds();
    assert(near(seeds[0].position,{1,.25,1.5}) && near(seeds[0].size,factor));
    rg::Dynamics d;
    assert(d.initialize(model.rig(),seeds));
    bool seen=false;
    assert(model.draw(d,1.,[&](rm::Triangle const& t) {
        if(seen) return;
        assert(near(t.vertices[1].position,{2,0,0}));
        assert(near(t.vertices[1].normal,Vec{.5,2,0}.unit()));
        seen=true;
    }));
    assert(seen);
}
static void invalid() {
    rm::Face f=quad({});
    rm::Source src[]{{"base",{},{&f,1},0,{1,1,1},{1,1,.5}},{"fixed",{},{&f,1}}};
    rg::Connection links[]{{1,0,true,true}};
    rm::Mesh model;
    f.vertices[3]=f.vertices[2];
    assert(model.bind(links,src) && model.triangleCount()==2);
    auto seeds=model.seeds();
    assert(std::abs(seeds[0].position.x-2./3.)<1.e-7);
    f.vertices[2]=f.vertices[3]=f.vertices[0];
    assert(!model.bind(links,src) && model.triangleCount()==2);
    f=quad({});
    f.count=5;
    assert(!model.bind(links,src));
    f.count=4;
    f.vertices[0].v=std::numeric_limits<float>::infinity();
    assert(!model.bind(links,src));
    f=quad({});
    src[0].boxSize={};
    assert(!model.bind(links,src));
    rg::Dynamics d;
    auto fail=[](rm::Triangle const&){assert(false);};
    assert(!model.draw(d,1,fail));
    assert(d.initialize(model.rig(),seeds));
    assert(!model.draw(d,std::numeric_limits<double>::quiet_NaN(),fail));
}
static void orientation() {
    for(double sign:{-1.,1.}) for(unsigned angle=0;angle<4;++angle) {
        std::array<Vec,4> square{{{0,1,sign},{1,1,sign},{1,0,sign},{0,0,sign}}};
        std::rotate(square.begin(),square.begin()+angle,square.end());
        auto const first=square[0];
        float u=.25f,w=.5f;
        rm::orient(square,{.5,.5,0},u,w);
        auto n=(square[1]-square[0]).cross(square[0]-square[3]);
        assert(n.z*sign>0.);
        assert(near(first,square[0])?u==.25f:(near(first,square[1]) && u+w==.25f));
    }
}
int main() {
    orientation();
    named();motion();scaling();invalid();
    std::puts("ragdoll mesh pose, overlays, material/UV, winding, scaling, fracture and degenerate checks passed");
}
