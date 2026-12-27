#ifdef NDEBUG
#undef NDEBUG
#endif
#include "Tessellation.h"
#include "OceanClassic.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>

namespace ts=physics_pro::tessellation;
namespace classic=physics_pro::classic;
namespace {
constexpr ts::Settings enabled{true,64};
constexpr float bad=std::numeric_limits<float>::quiet_NaN();

ts::Quad unit(float x=0) {
    return {{{{x+1,0,1},.5f},{{x+1,0,0},.75f},{{x,0,0},1.f},{{x,0,1},.25f}}};
}

void distances() {
    auto q=unit();
    assert(ts::plan(q,{}).horizontal()==1);
    auto const levels=ts::plan(q,{},enabled);
    for(auto e:levels.outer) assert(e==4);
    auto edge=[](float length,float cameraY,int distance=64){
        return ts::edgeLevel({-.5f*length,0,0},{.5f*length,0,0},{0,cameraY,0},{true,distance});
    };
    assert(edge(1,32)==4 && edge(1,48)==3 && edge(1,64)==1);
    assert(edge(1,12,1)==3 && edge(1,512,1024)==1);
    assert(edge(20,0)==8 && edge(.125f,0)==1);
    assert(edge(.375f,0)==2 && edge(.375f,64)==1);
    assert(edge(1,bad)==1);
    assert(ts::edgeLevel({0,0,0},{0,1,1},{},enabled)==6);
    for(int i=0;i<128;++i) {
        ts::Point const offset{.5f,float(i)*.5f,.75f};
        auto right=ts::plan(unit(1),offset,enabled);
        auto left=ts::plan(q,offset,enabled);
        assert(left.outer[2]==right.outer[0]);
    }
}

void verify(ts::Levels levels) {
    ts::Topology mesh;
    assert(mesh.build(levels));
    assert(mesh.vertexCount<=81 && mesh.indexCount<=384 && mesh.indexCount%3==0);
    int edges[81][81]{};
    double area=0;
    for(int i=0;i<mesh.indexCount;i+=3) {
        auto ia=mesh.indices[i],ib=mesh.indices[i+1],ic=mesh.indices[i+2];
        assert(ia<mesh.vertexCount && ib<mesh.vertexCount && ic<mesh.vertexCount);
        auto a=mesh.uv[ia],b=mesh.uv[ib],c=mesh.uv[ic];
        double const twice=(b.u-a.u)*(c.v-a.v)-(c.u-a.u)*(b.v-a.v);
        assert(twice>0);
        area+=twice*.5;
        assert(++edges[ia][ib]==1 && ++edges[ib][ic]==1 && ++edges[ic][ia]==1);
    }
    assert(std::abs(area-1.)<1.e-6);
    std::array<int,4> sides{};
    int boundary=0;
    for(int i=0;i<mesh.vertexCount;++i) {
        auto a=mesh.uv[i];
        assert(a.u>=0 && a.u<=1 && a.v>=0 && a.v<=1);
        for(int j=0;j<mesh.vertexCount;++j) {
            auto b=mesh.uv[j];
            if(i!=j) assert(a.u!=b.u || a.v!=b.v);
            if(!edges[i][j] || edges[j][i]) continue;
            int const side=a.u==0 && b.u==0 ? 0 : a.v==0 && b.v==0 ? 1 :
                           a.u==1 && b.u==1 ? 2 : a.v==1 && b.v==1 ? 3 : -1;
            assert(side>=0);
            float const size=std::abs(a.u-b.u)+std::abs(a.v-b.v);
            assert(std::abs(size*levels.outer[side]-1)<1.e-6);
            ++sides[side];
            ++boundary;
        }
    }
    assert(sides==levels.outer);
    assert(mesh.indexCount/3==2*mesh.vertexCount-boundary-2);
}

void topology() {
    for(int a=1;a<=8;++a) for(int b=1;b<=8;++b)
        for(int c=1;c<=8;++c) for(int d=1;d<=8;++d) verify({{a,b,c,d}});
    ts::Topology mesh;
    assert(mesh.build({{8,8,8,8}}) && mesh.vertexCount==81 && mesh.indexCount==384);
    assert(!mesh.build({{8,8,0,8}}) && !mesh.vertexCount && !mesh.indexCount);
    assert(!mesh.build({{8,9,1,8}}));
}

void seams() {
    auto a=unit(),b=unit(1);
    a[0].base.y=.125f;
    a[1].base.y=.375f;
    b[3]=a[0];
    b[2]=a[1];
    auto move=[](ts::Point p,float weight) {
        float const wave=classic::vertexHeight(classic::initialState,p.x,p.z,0,0,weight);
        return ts::Point{.125f*weight,wave,.25f*weight};
    };
    for(int level=1;level<=8;++level) {
        ts::Topology left,right;
        assert(left.build({{1,6,level,2}}) && right.build({{level,4,8,3}}));
        int matches=0;
        for(int i=0;i<left.vertexCount;++i) {
            auto const l=left.uv[i];
            if(l.u!=1) continue;
            for(int j=0;j<right.vertexCount;++j) {
                auto const r=right.uv[j];
                if(r.u!=0 || r.v!=l.v) continue;
                auto p=ts::evaluate(a,l,move),q=ts::evaluate(b,r,move);
                assert(p && q && p->weight==q->weight);
                assert(p->position.x==q->position.x && p->position.y==q->position.y &&
                       p->position.z==q->position.z);
                ++matches;
            }
        }
        assert(matches==level+1);
    }
}

void evaluation() {
    auto q=unit();
    auto identity=[](ts::Point,float){return ts::Point{};};
    std::array<ts::UV,4> corners{{{1,0},{1,1},{0,1},{0,0}}};
    for(int i=0;i<4;++i){
        auto v=ts::evaluate(q,corners[i],identity);
        assert(v && v->position.x==q[i].base.x && v->position.z==q[i].base.z);
        assert(v->weight==q[i].weight);
    }
    auto shift=[](ts::Point p,float w){return ts::Point{p.z,w,-p.x};};
    auto center=ts::evaluate(q,{.5f,.5f},shift);
    assert(center && center->weight==.625f && center->position.x==1 && center->position.z==0);
    auto displaced=ts::evaluate(q,{.5f,.5f},[](ts::Point p,float w) {
        return ts::Point{0,classic::vertexHeight(classic::initialState,p.x,p.z,0,0,w),0};
    });
    assert(displaced && displaced->position.y==classic::vertexHeight(classic::initialState,.5,.5,0,0,.625f));
    assert(!ts::evaluate(q,{bad,0},identity));
    assert(!ts::evaluate(q,{.5f,.5f},[](ts::Point,float){return ts::Point{0,bad,0};}));
    std::array<ts::Point,4> coarse{};
    std::array<ts::Clip,4> clip{};
    for(int i=0;i<4;++i) {
        coarse[i]=q[i].base;
        clip[i]={q[i].base.x,3,q[i].base.z,1};
    }
    std::array<float,16> mvp{1,0,0,0, 0,2,0,.5f, 0,0,1,0, 10,20,30,1};
    auto corrected=ts::correctedClip({.5f,.5f},center->position,coarse,clip,mvp);
    assert(corrected && (*corrected)[0]==1.f && (*corrected)[1]==4.25f);
    assert((*corrected)[2]==0.f && (*corrected)[3]==1.3125f);
}

void timing() {
    ts::Topology mesh;
    auto start=std::chrono::steady_clock::now();
    std::uint64_t indices=0;
    for(int i=0;i<50000;++i) {
        auto const q=unit(float(i%64));
        assert(mesh.build(ts::plan(q,{},enabled)));
        indices+=mesh.indexCount;
    }
    auto const ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::printf("50000 patch plans and topology builds %.2f ms, %llu indices.\n",ms,
                static_cast<unsigned long long>(indices));
}
}

int main() {
    distances();
    topology();
    seams();
    evaluation();
    timing();
    std::puts("All 4096 quad edge combinations, winding, seams, displacement and clip checks passed.");
}
