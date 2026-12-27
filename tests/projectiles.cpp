#include "Projectiles.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <limits>
#include <sstream>

namespace p=physics_pro::projectiles;
using p::Kind;
using p::Model;
using p::Impact;
using p::Settings;
using p::Shot;
using p::Vec;
using p::Library;
using p::Remnant;
using Bounds=physics_pro::debris::Bounds;
using Air=physics_pro::debris::Air;
using Triangle=p::mesh::Triangle;
constexpr physics_pro::debris::Dimension zero{{},{}};
constexpr Shot sample{Kind::Snowball,0,20,{1,1,5},{2,1,5}};
static float half(){return .5f;}
static bool close(Vec a,Vec b,double epsilon=1.e-6){return (a-b).sq()<=epsilon*epsilon;}

struct Renderer {
    bool quads{},shade{},lit{};
    size_t count{};
    Vec sum{},lastColor{};
    Triangle previous{};
    void operator()(Triangle const& t,Vec rgb,float alpha) {
        assert(rgb.valid() && alpha>0.f && alpha<=1.f);
        for(int k=0;k<3;++k) assert(rgb[k]>=0. && rgb[k]<=1.);
        for(auto const& vertex:t.vertices) {
            assert(vertex.position.valid() && std::abs(vertex.normal.sq()-1.)<.001);
            if(!close(vertex.normal,{0,1,0})) lit=true;
            sum=sum+vertex.position;
        }
        if(quads && count%2) {
            auto const a=previous.vertices[0].position,b=previous.vertices[1].position;
            auto const c=previous.vertices[2].position,d=t.vertices[2].position;
            assert(close(rgb,lastColor) && close(a,t.vertices[0].position) && close(c,t.vertices[1].position));
            assert(close(a+c,b+d,1.e-5) && std::abs((b-a).dot(a-d))<1.e-6);
            if(shade) assert((b-a).cross(a-d).dot(t.vertices[0].normal)>0.);
        }
        lastColor=rgb;
        previous=t;
        ++count;
    }
};
struct Terrain {
    Bounds solid{{-8,-2,-8},{8,0,8}};
    bool available=true;
    template<class Emit> bool visit(Bounds area,Emit&& emit) {
        assert(area.valid());
        if(!available) return false;
        emit(solid);
        return true;
    }
};

static void standalone() {
    Settings cfg;
    assert(cfg.model==Model::Voxel && cfg.impact==Impact::Bounce && !cfg.shade && !p::triangulated(cfg));
    p::detail::Random rf(0),rd(0);
    assert(rf.nextFloat()==.73096776f && rf.nextFloat()==.831441f && rf.nextFloat()==.24053639f);
    assert(rd.nextDouble()==.730967787376657 && rd.nextDouble()==.24053641567148587);
    auto const a=p::detail::orientation(sample,.5,false),b=p::detail::orientation(sample,0.,true);
    assert(!close(a.apply({1,0,0}),b.apply({1,0,0})));
    Library missing;
    Renderer renderer;
    assert(!missing.flight(sample,cfg,0.,renderer));
    std::istringstream broken("FPPPRJ01");
    assert(!missing.read(broken));
    assert(renderer.count==0);
    Terrain scene;
    p::detail::Sphere sphere;
    sphere.pose.position={0,.3,0};
    sphere.v={1,-20,0};
    auto stats=sphere.advance(.025,scene,zero);
    assert(stats.steps==1 && stats.contacts==1 && sphere.v.y>14. && sphere.pose.position.y>p::detail::radius);
    assert(sphere.w.sq()>0 && sphere.w.sq()<39.48);
    scene.solid={{1,-1,-1},{1.01,1,1}};
    sphere.pose.position={0,0,0};
    sphere.v={80,0,0};
    stats=sphere.advance(.025,scene,zero);
    assert(stats.contacts==1 && sphere.pose.position.x<.86 && sphere.v.x<0.);
    p::detail::Sweep noHit{{0,1.12,1.12},{2,0,0}};
    noHit.test(scene.solid);
    assert(!noHit.hit.normal.sq()); // outside the swept rounded corner
    p::detail::Sweep clipped{{0,1.05,1.05},{2,0,0}};
    clipped.test(scene.solid);
    assert(clipped.hit.normal.x<0. && clipped.hit.normal.y>0. && clipped.fraction<.5);
    p::detail::Sweep plane{{0,1,0},{0,-2,0}};
    plane.test(physics_pro::ragdoll::Plane{{0,1,0},0.});
    assert(std::abs(plane.fraction-(1.-p::detail::radius)/2.)<1.e-7);
}

static void allModels(Library& lib) {
    constexpr size_t whole[]={464,60,276,120,360,192},parts[]={169,32,65,70,99,23};
    constexpr size_t triangles[]={2028,1310,780,2630,1188,900};
    Air air;
    for(unsigned i=0;i<6;++i) {
        Shot shot=sample;
        shot.kind=Kind(i/2);
        Settings cfg{Model(i%2),Impact::Bounce,true};
        Renderer flight{!p::triangulated(cfg),true};
        assert(lib.flight(shot,cfg,.25,flight));
        assert(flight.count==whole[i] && flight.lit);
        assert(close(flight.sum*(1./double(3*flight.count)),{1.25,1,5}));
        Remnant r;
        assert(r.spawn(lib,shot,cfg,air,half));
        assert(r.triangulated()==bool(i%2) && r.bounce() && !r.expired());
        assert(r.lifetimes().size()==1 && r.lifetimes()[0]==4.5f);
        auto origin=r.pose(0)->position;
        assert(r.advance(.05,air,zero).steps==2);
        double const factor=1.-.9f*.025;
        assert(close(r.pose(0)->position-origin,{.25*factor*(1.+factor),0,0}));
        Renderer bounce{!r.triangulated(),true};
        assert(r.draw(.5,bounce) && bounce.count==whole[i]);
        cfg.shade=false;
        cfg.impact=Impact::Shatter;
        assert(r.spawn(lib,shot,cfg,air,half) && !r.bounce());
        assert(r.lifetimes().size()==parts[i] && !r.pose(parts[i]));
        origin=r.pose(0)->position;
        assert(r.advance(.05,air,zero).steps==2);
        assert(close(r.pose(0,.5)->position-origin,{.25,0,0}));
        Renderer broken{!r.triangulated()};
        assert(r.draw(1.,broken) && !broken.lit && broken.count==triangles[i]);
        cfg.impact=Impact::Disappear;
        Renderer disappearing{!p::triangulated(cfg)};
        assert(lib.flight(shot,cfg,.5,disappearing) && disappearing.count==whole[i]);
        assert(!r.spawn(lib,shot,cfg,air,half) && r.lifetimes().size()==parts[i]);
        cfg={Model::Classic,Impact::Bounce};
        assert(!lib.flight(shot,cfg,.5,disappearing) && !r.spawn(lib,shot,cfg,air,half));
        assert(disappearing.count==whole[i]);
    }
}

static void failuresAndAge(Library const& lib) {
    Remnant r;
    Terrain scene;
    Settings cfg;
    auto shot=sample;
    shot.previous={0,.8,0};
    shot.position={0,.3,0};
    cfg.lifetime=0.;
    cfg.variance=0.;
    assert(!r.spawn(lib,shot,cfg,scene,[]{return 1.f;}));
    assert(r.spawn(lib,shot,cfg,scene,half));
    assert(r.lifetimes()[0]==.5f);
    assert(r.advance(.05,scene).contacts>=1);
    for(int i=0;i<10;++i) r.advance(.05,scene);
    assert(r.expired());
    scene.available=false;
    assert(r.spawn(lib,shot,cfg,scene,half));
    assert(r.advance(.05,scene).unavailable && r.expired());
    cfg.impact=Impact::Shatter;
    cfg.variance=4.;
    size_t n=0;
    assert(r.spawn(lib,shot,cfg,scene,[&](){return n++?.5f:0.f;}));
    Air air;
    r.advance(.25,air);
    r.advance(.25,air);
    r.advance(.05,air);
    assert(!r.pose(0) && r.pose(1) && !r.expired());
    assert(r.advance(std::numeric_limits<double>::quiet_NaN(),air).invalid && r.expired());
    shot.kind=Kind(255);
    assert(!r.spawn(lib,shot,cfg,scene,half));
}
static void contacts(Library const& lib) {
    Terrain scene;
    for(Model model:{Model::Voxel,Model::Round}) {
        Shot shot{Kind::Enderpearl,-71,7,{0,1.75,0},{0,.25,0}};
        Remnant r;
        assert(r.spawn(lib,shot,{model,Impact::Shatter},scene,half));
        auto stats=r.advance(.05,scene);
        assert(stats.steps==2 && stats.contacts && !stats.invalid && !stats.unavailable);
        for(size_t i=0;i<r.lifetimes().size();++i) assert(r.pose(i)->position.y>0.);
        shot.previous=shot.position;
        assert(r.spawn(lib,shot,{model,Impact::Bounce},scene,half));
        auto before=r.pose(0)->position;
        assert(r.advance(.05,scene,zero).steps==2 && close(r.pose(0)->position,before));
    }
}
int main(int argc,char** argv) {
    standalone();
    if(argc==1) {
        std::puts("Projectile policy and sphere tests passed. Supply the optional private .bin for mesh coverage.");
        return 0;
    }
    std::ifstream input(argv[1],std::ios::binary);
    Library lib;
    assert(lib.read(input));
    std::istringstream truncated("FPPPRJ01");
    assert(!lib.read(truncated));
    allModels(lib);
    failuresAndAge(lib);
    contacts(lib);
    std::puts("Projectiles passed: six models, 458 pieces, 10308 triangles, modes, rotation, bounce and cleanup.");
}
