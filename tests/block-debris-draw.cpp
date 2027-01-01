#include "BlockDebrisDraw.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace physics_pro::debris;
int main() {
    for(unsigned face=0;face<6;++face){
        assert(draw::textureFace(face,true,false)==0);
        assert(draw::textureFace(face,true,true)==2);
        assert(draw::textureFace(face,false,false)==face);
    }
    assert(draw::tintColor(true,0xff000000).sq()==3);
    assert(draw::tintColor(true,0xff00ff00).y==1);
    assert(draw::tintColor(false,0x112233).sq()==3);
    assert(std::round(draw::fragmentLight(0)*.4*15)>0);
    draw::Skin skin;
    for(unsigned i=0;i<6;++i) skin.tiles[i]={{i/8.,.25},{(i+1)/8.,.5},i};
    assert(skin.valid());
    assert(draw::face({0,-1,0})==0 && draw::face({0,1,0})==1);
    assert(draw::face({0,0,-1})==2 && draw::face({0,0,1})==3);
    assert(draw::face({-1,0,0})==4 && draw::face({1,0,0})==5);
    World world;
    Vec const origin{21000000.,57.,-25000000.};
    Break event{origin,"minecraft:stone"};
    event.rule.mode=Mode::Blocky;
    event.model.max.y=.5;
    skin.region=event.model;
    world.spawn({&event,1},origin);
    auto a=draw::snapshot(world.bodies().front(),0,.75);
    Air scene;
    world.advance(.05,0,scene,[](Impact){});
    auto b=draw::snapshot(world.bodies().front(),0,.5,&a);
    assert((b.old-a.p).sq()==0 && (b.p-a.p).sq()>0);
    std::vector<draw::Vertex> vertices;
    assert(!draw::append(vertices,a,skin,origin,.5,35));
    assert(draw::append(vertices,b,skin,origin,0.,36));
    assert(vertices.size()==36);
    Vec sum{};
    for(auto const& v:vertices) {
        auto const p=v.position;
        assert((p.x==0 || p.x==1) && (p.y==0 || p.y==.5) && (p.z==0 || p.z==1));
        sum=sum+p;
        assert(v.normal.sq()==1 && v.color.x==.5);
        auto const tile=skin.tiles[draw::face(v.normal)];
        assert(v.uv.u>=tile.lo.u && v.uv.u<=tile.hi.u && v.uv.v>=tile.lo.v && v.uv.v<=tile.hi.v);
    }
    assert((sum*(1./36.)-Vec{.5,.25,.5}).sq()<1.e-12);
    auto const nan=std::numeric_limits<double>::quiet_NaN();
    {
        RuleBook rules;
        rules.animations[2]={Curve::Linear,1.f,Despawn::ShrinkAndVanish};
        rules.blocks[event.name].animation=2;
        auto body=world.bodies().front();
        body.life=.25;
        auto const fade=rules.visual(body.name,body.life);
        auto item=draw::snapshot(body,0,1,&b,&fade);
        assert(item.oldScale==1 && item.scale==.25 && item.oldAlpha==1 && item.alpha==.25);
        std::vector<draw::Vertex> fading;
        assert(draw::append(fading,item,skin,origin,.5,36));
        assert(fading.size()==36 && fading.front().alpha==.625);
        auto const overshoot=sample({Curve::Bounce,1.f,Despawn::Shrink},.75f);
        item=draw::snapshot(body,0,1,nullptr,&overshoot);
        assert(item.scale>1 && item.oldScale==item.scale);
        assert(draw::append(fading,item,skin,origin,1,72));
        item.alpha=nan;
        assert(!draw::append(fading,item,skin,origin,1,108));
        item.alpha=0;
        assert(draw::append(fading,item,skin,origin,1,108) && fading.size()==72);
        item.oldScale=nan;
        assert(!draw::append(fading,item,skin,origin,1,108));
    }
    assert(!draw::append(vertices,a,skin,origin,nan,72));
    assert(!draw::append(vertices,a,skin,{nan,0,0},1,72));
    world.clear();
    a.shape.reset();
    assert(draw::append(vertices,b,skin,origin,.5,72));
    assert(vertices.size()==72);
    for(int i=0;i<36;++i)
        assert((vertices[i+36].position-vertices[i].position-(b.p-b.old)*.5).sq()<1.e-14);
    skin.region={};
    for(auto& tile:skin.tiles) tile={{0,0},{1,1},0};
    event.model={};
    for(auto mode:{Mode::Particles,Mode::Fractured,Mode::Crumbled}) {
        world.clear();
        event.rule.mode=mode;
        world.spawn({&event,1},origin);
        vertices.clear();
        for(auto const& body:world.bodies()) {
            auto item=draw::snapshot(body,0,1);
            auto const begin=vertices.size();
            assert(draw::append(vertices,item,skin,origin,1,49152));
            for(size_t i=begin;i<vertices.size();++i) {
                auto const& v=vertices[i];
                assert(v.position.valid() && std::abs(v.normal.sq()-1)<1.e-10);
                assert(v.uv.u>=item.u && v.uv.u<=item.u+item.uvSize);
                assert(v.uv.v>=item.v && v.uv.v<=item.v+item.uvSize);
            }
        }
        std::printf("mode %u, %zu instances, %zu vertices\n",unsigned(mode),world.bodies().size(),vertices.size());
    }
    skin.tiles[2].hi={0,0};
    assert(!skin.valid() && !draw::append(vertices,b,skin,origin,1.,49152));
}
