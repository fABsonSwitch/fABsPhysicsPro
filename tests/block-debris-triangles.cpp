#include "BlockDebrisTriangles.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace physics_pro::debris;
using namespace physics_pro::debris::particles;
int main() {
    Sprite tag{};
    assert(triangles::encode({.2,.375},{.21,.369},{.19,.389},tag));
    auto decoded=[](Sprite const& s,bool x,bool y) {
        auto corner=triangles::decode(float(x?s.hi.u:s.lo.u),float(y?s.hi.v:s.lo.v),s.marker);
        assert(corner && corner->x==x && corner->y==y);
        return corner->uv;
    };
    auto closeUV=[](draw::UV a,draw::UV b) {
        return std::abs(a.u-b.u)<=.5/1024 && std::abs(a.v-b.v)<=.5/1024;
    };
    assert(closeUV(decoded(tag,false,false),{.2,.375}));
    assert(closeUV(decoded(tag,true,false),{.21,.369}));
    assert(closeUV(decoded(tag,false,true),{.19,.389}));
    auto d=decoded(tag,true,true);
    assert(std::abs(d.u-.2)<.0015 && std::abs(d.v-.383)<.0015);
    assert(!triangles::decode(.25f,.25f,{251,132,189,255}));
    assert(!triangles::decode(.25f,.25f,{106,177,219,64}));
    assert(!triangles::decode(.25f,.25f,{247,32,32,127}));
    assert(!triangles::decode(.2502f,.25f,tag.marker));
    assert(!triangles::decode(.25f,.25f,{247,47,255,255}));
    assert(!triangles::encode({0,1},{1,.4},{0,1},tag));
    assert(!triangles::encode({std::numeric_limits<double>::quiet_NaN(),0},{0,0},{0,0},tag));
    for(int i=0;i<=2048;++i) {
        float u=i/2048.f;
        assert(!triangles::decode(u,1-u) && !triangles::decode(u,1728.f/2048));
    }
    assert(!triangles::decode(64,128) && !triangles::decode(384,512));
    // Retained vertices and both choices of quad diagonal must stay inside
    // one tile even when D itself extends into a neighboring frame.
    size_t samples=0,oldSeams=0;
    for(int x=0;x<=1000;x+=25) for(double offset:{0.,.00003,.0004}) {
        double const left=x/1024.+offset,top=.25+offset;
        draw::Tile const tile{{left,top},{left+8./1024.,top+16./1024.},0};
        for(unsigned corner=0;corner<4;++corner) {
            double x0=corner&1?tile.lo.u:tile.hi.u,x1=corner&1?tile.hi.u:tile.lo.u;
            double y0=corner&2?tile.lo.v:tile.hi.v,y1=corner&2?tile.hi.v:tile.lo.v;
            oldSeams+=(std::floor(tile.hi.u*1024)+.5)/1024>tile.hi.u;
            assert(triangles::encode({x0,y0},{x1,y1},{x1,y0},tag,tile));
            auto A=decoded(tag,false,false),B=decoded(tag,true,false);
            auto C=decoded(tag,false,true),D=decoded(tag,true,true);
            assert(D.u<tile.lo.u || D.u>tile.hi.u);
            for(int i=0;i<=16;++i) for(int j=0;j<=16-i;++j) {
                double tx=i/16.,ty=j/16.;
                auto check=[&](double a,double b,double c,double e,double lo,double hi) {
                    auto const f=a+(b-a)*tx+(c-a)*ty;
                    auto const g=tx>=ty ? a+(b-a)*tx+(e-b)*ty : a+(c-a)*ty+(e-c)*tx;
                    assert(std::abs(f-g)<1.e-10 && f>=lo+(hi-lo)/16 && f<=hi-(hi-lo)/16);
                };
                check(A.u,B.u,C.u,D.u,tile.lo.u,tile.hi.u);
                check(A.v,B.v,C.v,D.v,tile.lo.v,tile.hi.v);
                ++samples;
            }
        }
    }
    assert(oldSeams>0);
    assert(!triangles::encode({0,0},{0,0},{0,0},tag,{{0,0},{.00001,.00001},0}));
    std::printf("%zu in-tile UV samples, %zu former upper-edge violations\n",samples,oldSeams);
    World world;
    Break event{{13.,65.,-5.},"minecraft:oak_planks"};
    event.rule.mode=Mode::Fractured;
    world.spawn({&event,1},event.block);
    std::vector<draw::Instance> bodies;
    draw::Skin skin;
    for(unsigned i=0;i<6;++i) skin.tiles[i]={{i/8.,.25},{i/8.+.015625,.2578125},i%5};
    std::vector<draw::Vertex> vertices;
    constexpr double t=.37;
    for(auto const& piece:world.bodies()) {
        auto b=draw::snapshot(piece,0,.83);
        b.sky=3;
        b.blockLight=11;
        b.size={1,.83,.54};
        b.q.advance({0,2,4},.25);
        b.scale=.87;
        b.alpha=.4;
        b.old=b.p-Vec{.7,.9,.35};
        assert(draw::append(vertices,b,skin,{},t,50000));
        bodies.push_back(b);
    }
    assert(!vertices.empty());
    auto build=triangles::prepareTagged(bodies,{&skin,1},t);
    assert(!build.skipped && !build.approximated && build.bodies==bodies.size());
    double area=0,reference=0;
    for(size_t i=0;i<vertices.size();i+=3) {
        auto a=vertices[i].position;
        reference+=std::sqrt((vertices[i+1].position-a).cross(vertices[i+2].position-a).sq())*.5;
    }
    for(auto const& s:build.faces) {
        assert(valid(s) && s.marker[0]==247);
        assert(s.sky==3 && s.blockLight==11);
        auto const base=triangles::decode(float(s.lo.u),float(s.lo.v),s.marker);
        assert(base && std::abs(base->light-s.color.x)<=.5/15 && std::abs(base->alpha-s.alpha)<=.5/7);
        for(double coord:{s.lo.u,s.lo.v,s.hi.u,s.hi.v})
            assert(coord*2048==std::floor(coord*2048));
        assert(std::abs(s.right.dot(s.up))<1.e-9);
        Vec const a=s.center-s.right*s.halfWidth+s.up*s.halfHeight;
        Vec const b=a+s.right*(s.halfWidth*2.),c=a-s.up*(s.halfHeight*2.);
        auto const A=decoded(s,false,false),B=decoded(s,true,false),C=decoded(s,false,true),D=decoded(s,true,true);
        assert(std::abs(B.u+C.u-A.u-D.u)<1.e-10 && std::abs(B.v+C.v-A.v-D.v)<1.e-10);
        bool matched=false;
        for(size_t i=0;i<vertices.size() && !matched;i+=3) {
            if(vertices[i].normal.dot(s.normal)<.9999999) continue;
            auto has=[&](Vec p,draw::UV uv){
                for(size_t j=i;j<i+3;++j)
                    if((vertices[j].position-p).sq()<1.e-18 &&
                       std::abs(uv.u-vertices[j].uv.u)<=1.5/1024 &&
                       std::abs(uv.v-vertices[j].uv.v)<=1.5/1024) return true;
                return false;
            };
            if(has(b,B) && has(c,C) && std::abs(s.normal.dot(vertices[i].position-a))<1.e-9) matched=true;
        }
        assert(matched);
        area+=s.halfWidth*s.halfHeight*2.;
    }
    assert(std::abs(reference-area)<1.e-8);
    auto limited=triangles::prepareTagged(bodies,{&skin,1},t,false,6*bodies.size());
    assert(limited.faces.size()==6*bodies.size() && limited.approximated==bodies.size());
    for(auto const& s:limited.faces) assert(valid(s) && s.marker[0]==0);
    skin.tint={.55,.77,.36};
    auto tinted=triangles::prepareTagged(bodies,{&skin,1},t);
    assert(tinted.approximated==bodies.size() && tinted.faces[0].marker[0]==0);
    skin.tint={1,1,1};
    std::vector<draw::Instance> burst(512,bodies.front());
    auto bounded=triangles::prepareTagged(burst,{&skin,1},t);
    assert(!bounded.skipped && bounded.bodies==512 && bounded.faces.size()<=faceCap &&
           bounded.approximated>0 && bounded.approximated<512);
    triangles::allocateDetail(burst);
    assert(!burst.front().simplified && burst.back().simplified);
    auto saved=draw::snapshot(world.bodies().front(),0,1.,&burst.back());
    assert(saved.simplified);
    triangles::allocateDetail({&saved,1});
    assert(saved.simplified);
    for(double phase:{.01,.25,.51,.99}) {
        auto fixed=triangles::prepareTagged(burst,{&skin,1},phase);
        assert(fixed.bodies==512 && fixed.approximated && fixed.faces.size()<=faceCap);
        auto lone=triangles::prepareTagged({&saved,1},{&skin,1},phase);
        assert(lone.faces.size()==6 && lone.approximated==1);
    }
    auto plain=prepare(burst,{&skin,1},t);
    assert(plain.faces.size()==3072 && plain.approximated==512);
    for(auto const& s:plain.faces) assert(valid(s) && !triangles::decode(float(s.lo.u),float(s.lo.v)));
    burst.front().shape=mesh::cube();
    auto cube=triangles::prepareTagged({burst.data(),1},{&skin,1},t);
    assert(cube.faces.size()==6 && cube.approximated==0);
    for(auto const& s:cube.faces) assert(valid(s));
    for(auto& tile:skin.tiles) tile={{0,0},{1,1},0};
    auto fallback=triangles::prepareTagged(bodies,{&skin,1},t);
    assert(!fallback.skipped && fallback.approximated>0);
    bodies.front().size.x=-1;
    assert(triangles::prepareTagged(bodies,{&skin,1},t).skipped==1);
    std::printf("%zu fragments, %zu mesh triangles, %zu clipped quads, area %.8f / %.8f\n",
        bodies.size(),vertices.size()/3,build.faces.size(),area,reference);
}
