#include "client/HullMask.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::hull_mask;

namespace {
Point sub(Point a,Point b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Point cross(Point a,Point b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
void near(Point a,Point b){
    Point d=sub(a,b);
    assert(dot(d,d)<1.e-8f);
}

void checkVolume(Patch const& patch,Point center){
    int edges[8][8]{};
    double volume=0;
    for(std::size_t i=0;i<triangles.size();i+=3){
        unsigned a=triangles[i],b=triangles[i+1],c=triangles[i+2];
        assert(a<8 && b<8 && c<8);
        ++edges[a][b]; ++edges[b][c]; ++edges[c][a];
        Point n=cross(sub(patch[b],patch[a]),sub(patch[c],patch[a]));
        float v=dot(n,sub(patch[a],center));
        assert(v>0); // Every nondegenerate triangle faces outwards.
        volume+=v/6.;
    }
    for(unsigned a=0;a<8;++a) for(unsigned b=0;b<8;++b) {
        assert(edges[a][b]<=1 && edges[a][b]==edges[b][a]);
    }
    assert(std::abs(volume-1.75*.1875)<1.e-5);
}
}

int main(){
    Footprint box{-1,-.5,1,.5,.499};
    int reads=0;
    auto level=[&](int x,int y,int z) {
        assert(x>=-1 && x<1 && z>=-1 && z<1 && y==0);
        ++reads;
        return .5f;
    };
    assert(underWater(box,level)==false && reads==4); // Exact threshold.
    box.maxY=.49899;
    assert(underWater(box,level)==true);
    box.maxY=-.0005;
    reads=0;
    assert(underWater(box,[&](int x,int y,int z)->std::optional<float> {
        ++reads;
        assert(y==-1 || y==0);
        if(x==-1) return {};
        if(y==0 && z==0) return .25f;
        return 0.f;
    })==true && reads==8); // The upper row and flowing water both count.
    assert(!underWater(box,[](int,int,int){return std::optional<float>{};}));
    assert(!underWater(box,[](int,int,int){return 1.01f;}));
    assert(underWater(box,[](int,int,int){return 0.f;})==false);
    reads=0;
    box.maxZ=1.e30;
    assert(!underWater(box,level) && reads==0);
    constexpr Point pivot{4.f,-1.f+.125f+.375f,-2.f}; // draw Y + heave + renderer offset
    auto a=makePatch(pivot,0,false);
    assert(a);
    near((*a)[0],{3.5f,-.5f,-2.875f});
    near((*a)[6],{4.5f,-.3125f,-1.125f});
    checkVolume(*a,{4,-.40625f,-2});

    auto b=makePatch(pivot,90,false);
    assert(b);
    near((*b)[0],{4.875f,-.5f,-2.5f});
    near((*b)[6],{3.125f,-.3125f,-1.5f});
    checkVolume(*b,{4,-.40625f,-2});

    // An independent +90 degree rotation about the X axis through pivot.
    constexpr Matrix tilt{1,0,0,0, 0,0,1,0, 0,-1,0,0, 0,-2.5f,-1.5f,1};
    auto t=makePatch(pivot,0,false,tilt);
    assert(t);
    near((*t)[0],{3.5f,.375f,-2});
    near((*t)[6],{4.5f,-1.375f,-1.8125f});
    for(int degrees=-360;degrees<=360;++degrees) {
        auto rotated=makePatch(pivot,float(degrees),false,tilt);
        assert(rotated);
        checkVolume(*rotated,{4,-.5f,-1.90625f});
    }

    constexpr float inf=std::numeric_limits<float>::infinity();
    constexpr float nan=std::numeric_limits<float>::quiet_NaN();
    assert(!makePatch(pivot,12,true));
    assert(!makePatch({inf,0,1},0,false));
    assert(!makePatch({1.e30f,2,1},0,false));
    assert(!makePatch(pivot,nan,false));
    assert(!makePatch({4,-.45f,-2},0,false,tilt)); // Stale pivot.
    for(unsigned i=0;i<16;++i){
        auto bad=tilt;
        bad[i]=nan;
        assert(!makePatch(pivot,0,false,bad));
    }
    for(unsigned i:{0u,1u,3u,12u,15u}){
        auto bad=identity;
        bad[i]+=.25f;
        assert(!makePatch(pivot,0,false,bad));
    }
    auto mirror=identity;
    mirror[0]=-1;
    assert(!makePatch({0,0,0},0,false,mirror));
    std::puts("Hull mask passed (immersion, 721 tilted headings, closed volume, winding and rejection cases).");
}
