#include "ClothBanner.h"
#include <cassert>
#include <chrono>
#include <cstdio>

namespace c=physics_pro::cloth;
namespace b=c::banner;
using c::Vec;

// Clip triangles against the interior of the two rendered wooden beams.
// This detects an edge cutting across the post between collision points.
static bool enters(std::array<Vec,3> const& tri,Vec lo,Vec hi) {
    std::array<Vec,12> in{},out{};
    std::copy(tri.begin(),tri.end(),in.begin());
    unsigned count=3;
    for(int axis=0;axis<3;++axis) for(int side:{1,-1}) {
        auto const face=side>0?lo[axis]+1.e-6:hi[axis]-1.e-6;
        unsigned n=0;
        for(unsigned i=0;i<count;++i) {
            auto a=in[i],d=in[(i+1)%count];
            double const u=(a[axis]-face)*side,v=(d[axis]-face)*side;
            if(u>=0) out[n++]=a;
            if((u<0)!=(v<0)) out[n++]=a+(d-a)*(u/(u-v));
        }
        if(!n) return false;
        count=n;
        std::copy_n(out.begin(),count,in.begin());
    }
    return true;
}
static void direct() {
    b::Pole pole;
    b::Placement at{10,77,-30,b::Mount::Standing,7};
    auto pose=b::beamPose(at);
    pole.place(pose);
    assert((pose.origin-Vec{10.5,77,-29.5}).sq()<1.e-18);
    auto point=pose.apply({0,-.25,0});
    assert(pole.project(point) && pose.local(point).z<-.13749);
    auto free=pose.apply({.4,-.25,.25});
    assert(!pole.project(free));
    auto behind=pose.apply({0,-1,.7});
    assert(pole.project(behind) && pose.local(behind).z<-.13749);
    assert(!pole.clearRectangle(pose.apply({0,-.4,0}),{.1,0,0},{0,.1,0}));
    assert(pole.clearRectangle(pose.apply({0,-.4,-.5}),{.1,0,0},{0,.1,0}));
    std::array<Vec,153> nodes{};
    for(size_t i=0;i<nodes.size();++i) nodes[i]=pose.apply({i%9<4?-.3:.3,-1.,i<9?-.2:.02});
    auto pin=nodes[3],edge=nodes[9];
    assert(pole.separate([&](unsigned i)->Vec&{return nodes[i];})==32);
    assert((nodes[3]-pin).sq()==0 && (nodes[9]-edge).sq()==0);
    assert(pose.local(nodes[12]).z<-.07 && pose.local(nodes[13]).z<-.07);
}
static void stress(){
    physics_pro::WindNoise noise(88);
    unsigned contacts=0,intersections=0,triangles=0;
    double stepTime=0;
    for(unsigned rotation=0;rotation<16;++rotation) {
        b::Placement at{13,80,-9,b::Mount::Standing,rotation};
        b::Banner flag;
        assert(flag.initialize(at));
        auto pose=b::support(at);
        pose.origin=at.block()+Vec{.5,0,.5};
        auto pin=*flag.position(4),initial=*flag.position(148);
        double movement=0;
        for(int tick=0;tick<48;++tick) {
            b::Environment env;
            env.windStrength=1.4f;
            env.windDirection=pose.rotation.apply({tick<24?.45:-.45,0,tick<36?1.:-1.});
            env.gameTime=tick;
            c::Pose player{pose.apply({0,-1,-.4})};
            c::Collider part{player,player,{{-.19,-.45,-.19},{.19,.45,.19}}};
            if(tick>=12 && tick<20) {env.nearestPlayer=player.origin;env.parts={&part,1};}
            auto start=std::chrono::steady_clock::now();
            assert(flag.step(env,noise));
            stepTime+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
            assert(flag.stats().iterations==25 && (*flag.position(4)-pin).sq()<1.e-15);
            contacts+=flag.stats().bodyContacts;
            movement=std::max(movement,(*flag.position(148)-initial).sq());
            b::Layer layer;
            for(double t:{.25,.5,.75,1.}) {
                assert(flag.draw(t,{&layer,1},[&](c::mesh::Triangle const& face,Vec,float){
                    std::array<Vec,3> local;
                    for(unsigned i=0;i<3;++i) {
                        local[i]=pose.local(face.vertices[i].position)*16.;
                        assert(local[i].valid() && local[i].sq()<16000.);
                    }
                    ++triangles;
                    if(enters(local,{-1,-42,-1},{1,0,1}) || enters(local,{-10,-44,-1},{10,-42,1}))
                        ++intersections;
                },tick%2!=0));
            }
        }
        assert(movement>.01);
    }
    std::printf("%u triangles, %u wood intersections, %.1f us per banner tick\n",
        triangles,intersections,stepTime/(16*48));
    assert(contacts && intersections==0);
}
int main(){
    direct();
    stress();
}
