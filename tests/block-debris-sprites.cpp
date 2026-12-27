#include "BlockDebrisSprites.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::debris;
int main() {
    draw::Skin skin;
    for(unsigned i=0;i<6;++i) skin.tiles[i]={{i/8.,.25},{(i+1)/8.,.5},i%5};
    World world;
    Break event{{13.,65.,-5.},"minecraft:oak_planks"};
    event.rule.mode=Mode::Blocky;
    event.model.max.y=.5;
    world.spawn({&event,1},event.block);
    auto const& cube=world.bodies().front();
    skin.region=event.model;
    auto b=draw::snapshot(cube,0,.75);
    b.sky=0;b.blockLight=9;
    auto frame=particles::prepare({&b,1},{&skin,1},.5);
    assert(frame.faces.size()==6 && frame.bodies==1 && !frame.skipped);
    double area=0;
    for(unsigned i=0;i<frame.faces.size();++i) {
        auto const& s=frame.faces[i];
        auto const& tile=skin.tiles[i];
        assert(particles::valid(s) && draw::face(s.normal)==i);
        assert(s.sky==0 && s.blockLight==9);
        assert(s.normal.dot(s.center-b.p)>0 && s.color.x==.75*particles::directional(s.normal));
        assert(std::min(s.lo.u,s.hi.u)>=tile.lo.u && std::max(s.lo.u,s.hi.u)<=tile.hi.u);
        assert(std::min(s.lo.v,s.hi.v)>=tile.lo.v && std::max(s.lo.v,s.hi.v)<=tile.hi.v);
        assert(s.lo.u!=s.hi.u && s.lo.v!=s.hi.v);
        area+=s.halfWidth*s.halfHeight*4;
    }
    assert(area==4.);
    assert(particles::directional({0,-1,0})==.4 && particles::directional({0,1,0})==1.);
    assert(std::abs(particles::directional({1,0,0})-(.4+.12/std::sqrt(1.53)))<1.e-12);
    assert(std::abs(particles::directional({0,-1,0},true)-(.4+.6/std::sqrt(1.53)))<1.e-12);
    assert(frame.faces[0].color.x<frame.faces[1].color.x && frame.faces[0].alpha==1.);
    auto rotating=b;
    rotating.q={{0,1,0},0};
    for(unsigned i=0;i<=100;++i) {
        double const t=i/100.;
        auto spin=particles::prepare({&rotating,1},{&skin,1},t);
        assert(spin.faces.size()==6 && !spin.skipped);
        for(size_t j=0;j<6;++j) {
            assert(std::abs(frame.faces[j].halfWidth-spin.faces[j].halfWidth)<1.e-10);
            assert(std::abs(frame.faces[j].halfHeight-spin.faces[j].halfHeight)<1.e-10);
        }
    }
    rotating.q={{0,0,0},-1};
    assert((rotating.prior.between(rotating.q,.5).apply({1,0,0})-Vec{1,0,0}).sq()<1.e-16);
    b.q.advance({0,2,4},.25);
    b.scale=.5;b.alpha=.2;
    frame=particles::prepare({&b,1},{&skin,1},1.);
    assert(frame.faces.size()==6 && std::abs(frame.faces[1].alpha-.2)<1.e-12 &&
           std::abs(frame.faces[1].halfWidth-.25)<1.e-12);
    assert((frame.faces[1].normal-b.q.apply({0,1,0})).sq()<1.e-15);
    assert(particles::prepare({&b,1},{&skin,1},.5,false,5).skipped==1);
    b.alpha=std::numeric_limits<double>::quiet_NaN();
    assert(particles::prepare({&b,1},{&skin,1},1.).faces.empty());
    world.clear();
    event.model={};event.rule.mode=Mode::Fractured;skin.region=event.model;
    world.spawn({&event,1},event.block);
    std::vector<draw::Instance> instances;
    for(auto const& piece:world.bodies()) instances.push_back(draw::snapshot(piece,0,1.));
    auto box=particles::prepare(instances,{&skin,1},1.);
    assert(box.approximated==instances.size() && box.faces.size()==6*instances.size());
    auto strips=particles::prepare(instances,{&skin,1},1.,true);
    assert(!strips.skipped && strips.faces.size()>box.faces.size());
    double reference=0,spriteArea=0;
    for(auto const& piece:world.bodies())
        for(auto const& tri:piece.shape->faces)
            reference+=.5*std::sqrt((tri.b-tri.a).cross(tri.c-tri.a).sq());
    for(auto const& s:strips.faces) spriteArea+=4*s.halfWidth*s.halfHeight;
    assert(std::abs(reference-spriteArea)<1.e-8);
    auto limited=particles::prepare(instances,{&skin,1},1.,true,31);
    assert(limited.skipped>0 && limited.faces.size()<=31);
    std::printf("%zu fragments, %zu box faces, %zu strips, area %.5f / %.5f\n",
        instances.size(),box.faces.size(),strips.faces.size(),spriteArea,reference);
}
