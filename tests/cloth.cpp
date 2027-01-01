#include "Cloth.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <limits>
#include <sstream>

namespace c=physics_pro::cloth;
using c::Vec;
using c::Pose;
using c::Frame;
using c::Pattern;
using c::Simulation;
using c::Route;
static bool near(Vec a,Vec b,double eps=1.e-8) {return (a-b).sq()<eps*eps;}

static void eligibility() {
    c::Visibility s;
    assert(c::route(s,{},{})==Route::Stock);
    s.skinCape=true;
    assert(c::route(s,{-.01,0,0},{47.99,0,0})==Route::DynamicCape);
    assert(c::route(s,{-.01,0,0},{48,0,0})==Route::StaticCape);
    s.skinCape=false;
    assert(c::route(s,{},{})==Route::Stock);
    s.assignedBack=true;
    assert(c::route(s,{},{})==Route::AssignedBack);
    s.hasElytra=true;
    assert(c::route(s,{},{})==Route::Stock);
    s.assignedElytra=true;
    assert(c::route(s,{},{})==Route::AssignedElytra);
    s.forceArmor=true;
    assert(c::route(s,{},{})==Route::Stock);
    s.hasElytra=false;s.invisible=true;
    assert(c::route(s,{},{})==Route::Stock);
    s.invisible=false;s.enabled=false;
    assert(c::route(s,{},{})==Route::Stock);
}
static void geometry() {
    auto const a=c::playerBody({1,2,3},0.),b=c::playerBody({1,2,3},90.);
    auto const p=c::interpolate(a,b,.5);
    assert(near(a.apply({0,0,1})-a.origin,{0,0,-.9375}));
    assert(near(b.apply({0,0,1})-b.origin,{.9375,0,0}));
    assert(near(p.local(p.apply({.5,.4,.3})),{.5,.4,.3}));
    assert(near(p.apply({0,0,1})-p.origin,Vec{1,0,-1}.unit()*.9375));
    c::Box box{{-1,-1,-1},{1,1,1}};
    auto const bounds=c::detail::enclosing(p,box);
    for(double x:{-1.,1.}) for(double y:{-1.,1.}) for(double z:{-1.,1.})
        assert(c::detail::inside(p.apply({x,y,z}),bounds));
    Vec v{};
    assert(c::detail::collidePart(v,box) && near(v,{1,0,0}));
    assert(!c::detail::collidePart(v,box));
    v={0,0,0};
    assert(c::detail::collideBlock(v,box) && near(v,{0,1.05,0}));
}
static void basic() {
    auto pattern=std::make_shared<Pattern>();
    c::Node nodes[]={{{0,0,0},0,0},{{0,1,0},1,1},{{1,1,0},1,1},{{1,0,0},0,0}};
    c::Face f{{c::Corner{0,0,0},c::Corner{1,0,1},c::Corner{2,1,1},c::Corner{3,1,0}}};
    c::Line extra[]={{0,2}};
    assert(pattern->define(nodes,{&f,1},extra) && pattern->sticks()==7);
    assert(pattern->drawVertices()==6);
    c::Pattern mixed;
    c::Face pair[]{f,f};
    pair[0].count=3;
    assert(mixed.define(nodes,pair) && mixed.drawVertices()==9);
    f.corners[3].point=11;
    assert(!pattern->define(nodes,{&f,1}) && pattern->sticks()==7 && pattern->drawVertices()==6);
    Simulation sim;
    Frame frame{};
    frame.gravity={0,0,0};
    assert(sim.initialize(pattern,{}) && sim.step(frame) && sim.stats().iterations==45);
    assert(near(*sim.position(2),nodes[2].position));
    frame.localPlayer=true;frame.changeInstantly=true;
    frame.anchor.origin={1,2,3};
    assert(sim.step(frame) && sim.stats().iterations==90);
    assert(near(*sim.position(0,0.),frame.anchor.origin));
    assert(near(*sim.position(3),{2,2,3}));
    auto pose=frame.anchor;pose.origin.x=2.;
    size_t drawn=0;
    assert(sim.draw(.5,[&](auto const& tri,Vec rgb,float opacity){
        assert(tri.texture==7 && rgb.x==1. && opacity==1.f);
        assert(near(tri.vertices[0].position,pose.origin));
        ++drawn;
    },true,7,&pose));
    assert(drawn==2);
    assert(c::drawStatic(*pattern,pose,[&](auto const& tri,Vec,float){
        assert(near(tri.vertices[0].position,pose.origin));
        assert(near(tri.vertices[0].normal,{0,0,-1}));
        ++drawn;
    }));
    assert(drawn==4);
    frame.seconds=std::numeric_limits<double>::quiet_NaN();
    assert(!sim.step(frame) && sim.active());
    frame.seconds=.05;
    frame.anchor.origin.x=5000.;
    assert(!sim.step(frame) && !sim.active() && !sim.position(0));
}
static void forces() {
    // An unlinked point isolates Verlet acceleration, memory and restriction.
    auto pattern=std::make_shared<Pattern>();
    c::Node nodes[]={{{0,0,0},0,0},{{1,0,0},0,0},{{0,1,0},1,.25f}};
    c::Line lines[]={{0,1}};
    assert(pattern->define(nodes,{},lines));
    Simulation sim;
    Frame frame{};
    frame.windDirection={1,50,0};frame.windStrength=.5f;
    frame.gravity={0,-10,0};
    assert(sim.initialize(pattern,{}) && sim.step(frame));
    Vec delta=Vec{21,-10,0}*(.05*.05*.75);
    assert(near(*sim.position(2),nodes[2].position+delta));
    frame.windStrength=0.;frame.gravity={};
    assert(sim.step(frame));
    assert(near(*sim.position(2),nodes[2].position+delta*(1.855*.75)));
    frame.underwater=true;frame.waveForce={.1,2,-.1};
    assert(sim.initialize(pattern,{}) && sim.step(frame));
    assert(near(*sim.position(2),nodes[2].position+Vec{1,2,-1}*(.05*.05*.75)));
    c::Box wall{{-.05,.8,-.1},{.01,1.2,.1}};
    frame.underwater=false;frame.world={&wall,1};
    assert(sim.initialize(pattern,{}) && sim.step(frame) && sim.stats().worldContacts==1);
    assert(near(*sim.position(2),{.06,1,0}));
}
static void cape(char const* path) {
    auto pattern=std::make_shared<Pattern>();
    std::ifstream in(path,std::ios::binary);
    assert(pattern->read(in));
    std::istringstream shortRead("FPPCLT01");
    assert(!pattern->read(shortRead));
    assert(pattern->drawVertices()==960);
    assert(pattern->nodes().size()==187 && pattern->faces().size()==160 && pattern->sticks()==960);
    assert(std::count_if(pattern->nodes().begin(),pattern->nodes().end(),[](auto p){return p.locked();})==11);
    Frame frame{};
    frame.windDirection={1,0,0};frame.windStrength=.42f;
    frame.gravity={0,9.81,0};
    Simulation sim;
    // Independent scalar fixture from the two supplied DAE streams. Model
    // coordinates here use +Y down to avoid a second transform in the check.
    assert(sim.initialize(pattern,{}) && sim.step(frame));
    assert(near(*sim.position(1),{.012819960021366,.065466167125898,.134520585351100},1.e-10));
    assert(near(*sim.position(186),{-.267584609178034,1.009213067363574,.298626989528397},1.e-10));
    frame.localPlayer=true;
    assert(sim.initialize(pattern,{}) && sim.step(frame));
    assert(near(*sim.position(1),{.009007356069618,.064511230610768,.134627381845933},1.e-10));
    assert(near(*sim.position(186),{-.266490953598972,1.009295092144411,.298641452662134},1.e-10));
    frame.anchor=c::playerBody({-212.5,71.5,44.5},0.);
    frame.gravity.y=-9.81f;
    c::Collider chest{frame.anchor,frame.anchor,{{-.25,0,-.125},{.25,.75,.125}}};
    frame.parts={&chest,1};
    assert(sim.initialize(pattern,frame.anchor) && sim.step(frame));
    assert(sim.stats().bodyContacts>0);
    for(size_t i=0;i<pattern->nodes().size();++i) {
        auto const& node=pattern->nodes()[i];
        auto local=frame.anchor.local(*sim.position(i));
        if(node.locked()) assert(near(local,node.position));
        else assert(!c::detail::inside(local,c::detail::expand(chest.localBox,.074999)));
    }
    auto t=std::chrono::steady_clock::now();
    for(unsigned i=0;i<60;++i) {
        chest.previous=chest.current;
        frame.anchor=c::playerBody({-212.5+.04*i,71.5,44.5},3.*i);
        chest.current=frame.anchor;
        frame.changeInstantly=i==15;
        assert(sim.step(frame));
    }
    auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count()/60.;
    for(bool smooth:{false,true}) {
        unsigned n=0;
        assert(sim.draw(.25,[&](auto const& triangle,Vec,float){
            for(auto& vertex:triangle.vertices) {
                assert(std::abs(vertex.normal.sq()-1.)<1.e-8);
                assert(vertex.u>0 && vertex.u<.18f && vertex.v>.03f && vertex.v<.54f);
                assert((vertex.position-frame.anchor.origin).sq()<9.);
            }
            ++n;
        },smooth));
        assert(n==320);
    }
    std::printf("Cape passed, 60 local ticks with torso collision averaged %.3f ms/tick.\n",ms);
}
static void constraintOrder() {
    auto trace=[](std::vector<c::Line> const& links,unsigned nodes) {
        std::vector<std::vector<uint64_t>> order(nodes);
        for(auto edge:links) {
            auto key=(uint64_t(edge.a)<<32)|edge.b;
            order[edge.a].push_back(key);
            order[edge.b].push_back(key);
        }
        return order;
    };
    for(unsigned n:{2u,11u,153u,187u,1536u}) {
        std::vector<c::Line> links;
        for(unsigned i=0;i<4096+6*1536;++i) {
            auto a=i%n,b=(a+1+(i*73)%(n-1))%n;
            links.push_back({a,b});
        }
        auto before=trace(links,n);
        c::detail::orderLinks(links,n);
        assert(before==trace(links,n));
    }
}
int main(int argc,char** argv) {
    constraintOrder();eligibility();geometry();basic();forces();
    if(argc>1) cape(argv[1]);
    std::puts("Cloth tests passed.");
}
