#ifdef NDEBUG
#undef NDEBUG
#endif
#include "OceanMesh.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <utility>

using namespace physics_pro::classic;
namespace {
constexpr auto sea=[](int,int,int){return 32;};
constexpr auto flat=[](int,int,int){return 8.f/9.f;};
using Key=std::pair<int,int>;
bool near(float a,float b){return std::abs(a-b)<2e-6f;}
bool same(OceanVertex const& a,OceanVertex const& b) {
    return a.x==b.x && a.z==b.z && a.y==b.y && a.baseY==b.baseY && a.weight==b.weight &&
           a.nx==b.nx && a.ny==b.ny && a.nz==b.nz;
}

std::set<Key> topology(OceanMesh const& mesh) {
    auto const v=mesh.vertices();
    auto const ids=mesh.indices();
    std::set<Key> unique,faces;
    std::set<uint32_t> used;
    for(auto const& p:v) {
        assert(unique.emplace(p.x,p.z).second);
        assert(std::isfinite(p.y) && std::isfinite(p.baseY) && p.weight>=-1 && p.weight<=1);
        assert(near(p.nx*p.nx+p.ny*p.ny+p.nz*p.nz,1.f) && p.ny>0.f);
    }
    assert(ids.size()%6==0);
    for(auto id:ids) {
        assert(id<v.size());
        used.insert(id);
    }
    assert(used.size()==v.size());
    for(size_t i=0;i<ids.size();i+=6) {
        auto const& a=v[ids[i]];
        auto const& b=v[ids[i+1]];
        auto const& c=v[ids[i+2]];
        auto const& d=v[ids[i+4]];
        assert(ids[i+3]==ids[i+2] && ids[i+5]==ids[i]);
        assert(c.x+1==a.x && c.z+1==a.z && b.x==a.x && b.z==c.z && d.x==c.x && d.z==a.z);
        assert(faces.emplace(c.x,c.z).second);
    }
    return faces;
}

void moving() {
    OceanMask m;
    OceanMesh mesh;
    assert(!mesh.prepare(m,0,0,2,2) && !mesh.update(initialState,0,0));
    int const x=29999890,z=-29999920;
    m.update(x,z,62,24,sea);
    assert(mesh.prepare(m,x-8,z-7,16,14));
    assert(mesh.layerY()==62 && mesh.revision()==m.revision());
    assert(mesh.vertices().size()==17*15 && topology(mesh).size()==16*14);
    auto const* points=mesh.vertices().data();
    auto const* ids=mesh.indices().data();
    FppWaveStateV1 state=initialState;
    assert(advance(state,.05,1.f,1.f));
    assert(mesh.update(state,x,z,0.f));
    std::vector<float> heights;
    for(auto const& p:mesh.vertices()) {
        assert(near(p.baseY,stillVertexY) && p.weight==vertexWeight(32));
        assert(p.y==p.baseY+vertexHeight(state,p.x,p.z,x,z,p.weight));
        heights.push_back(p.y);
    }
    assert(mesh.update(state,x,z));
    size_t i=0;
    for(auto const& p:mesh.vertices()) {
        auto const expected=sample(state,p.x,p.z,x,z,p.weight);
        assert(p.y==heights[i++] && p.nx==expected.nx && p.ny==expected.ny && p.nz==expected.nz);
    }
    for(int frame=0;frame<12;++frame) {
        assert(advance(state,1./60.,.75f,.6f));
        assert(mesh.update(state,x,z));
        assert(mesh.vertices().data()==points && mesh.indices().data()==ids);
    }
    assert(!near(heights[0],points[0].y));
    assert(topology(mesh).size()==16*14);

    auto const before=points[0];
    auto reject=[&](FppWaveStateV1 bad){assert(!mesh.update(bad,x,z) && same(before,points[0]));};
    auto bad=state; bad.ocean_time=NAN; reject(bad);
    bad=state; bad.ocean_time=std::numeric_limits<float>::max(); reject(bad);
    bad=state; bad.height_factor=INFINITY; reject(bad);
    bad=state; bad.height_multiplier=-1.f; reject(bad);
    bad=state; bad.horizontal_scale=0.f; reject(bad);
    bad=state; bad.reserved=1; reject(bad);
    assert(!mesh.update(state,x,z,NAN) && !mesh.update(state,x,z,1.2f));
    assert(!mesh.update(state,INT32_MAX,z) && same(before,points[0]));
    assert(!mesh.prepare(m,INT32_MAX,0,4,4) && mesh.vertices().empty() && mesh.indices().empty());
    assert(!mesh.prepare(m,INT32_MIN,0,2,1) && !mesh.prepare(m,0,0,0,1));
    assert(!mesh.prepare(m,0,0,1,OceanMesh::maxSide+1));
}

void gates() {
    OceanMask mask;
    OceanMesh mesh;
    mask.update(0,0,62,8,sea,1);
    assert(!mask.ready() && mesh.prepare(mask,-2,-2,5,5));
    assert(topology(mesh)==std::set<Key>({{0,0}}));
    mask.update(0,0,62,8,sea);
    int reads=0;
    auto missing=[&](int x,int y,int z) {
        ++reads;
        assert(y==62);
        return x==0 && z==0?NAN:flat(x,y,z);
    };
    assert(mesh.prepare(mask,-2,-2,5,5,missing) && reads==7*7);
    auto const faces=topology(mesh);
    assert(faces.size()==16);
    for(auto [x,z]:faces) assert(std::abs(x)==2 || std::abs(z)==2);
    assert(mesh.update(initialState,0,0) && reads==49);
    mask.invalidate(0,0);
    mask.update(0,0,62,8,sea,0);
    assert(mesh.prepare(mask,-2,-2,5,5) && topology(mesh).size()==24);
    mask.update(0,0,62,8,[](int,int,int){return OceanColumn{32,true};});
    assert(mesh.prepare(mask,-2,-2,5,5) && mesh.update(initialState,0,0));
    assert(!topology(mesh).contains({0,0}));
    bool flow=false;
    for(auto const& p:mesh.vertices()) if(!p.x && !p.z) {
        flow=true;
        assert(p.weight==-1.f && p.y==p.baseY);
    }
    assert(flow);
    mask.invalidate(0,0);
    mask.update(0,0,62,8,[](int,int,int){return OceanColumn{32,false,true};});
    assert(mesh.prepare(mask,0,0,1,1) && topology(mesh).contains({0,0}));
    assert(mesh.vertices()[2].weight==0.f);
    mask.update(0,0,63,8,[](int x,int,int z){return !x && !z?32:0;});
    assert(mesh.prepare(mask,0,0,1,1,[](int x,int,int z) {
        if(!x && !z) return 8.f/9.f;
        if(x==1 && !z) return 1.f;
        if(!x && z==-1) return 5.f/9.f;
        return x<0?-1.f:0.f;
    }));
    auto v=mesh.vertices();
    assert(v.size()==4 && v[0].baseY==0.999f && v[1].baseY==0.999f);
    assert(v[2].baseY==cornerY(8.f/9.f,5.f/9.f,-1.f,-1.f));
    assert(v[3].baseY==cornerY(8.f/9.f,0.f,-1.f,-1.f));
    mask.clear();
    assert(mesh.update(initialState,0,0) && topology(mesh).size()==1);
    mesh.clear();
    assert(!mesh.update(initialState,0,0) && mesh.indices().empty());
    mask.update(0,0,5,8,[](int,int,int){return 0;});
    assert(mesh.prepare(mask,0,0,1,1) && topology(mesh).empty() && mesh.update(initialState,0,0));
}

void seams() {
    OceanMask mask;
    mask.update(-16,-32,81,48,[](int x,int,int z) {
        return (x+3*z)%17==0?0:32;
    });
    auto read=[](int x,int,int z) {
        return (x+3*z)%17==0?-1.f:float(1+std::abs(x-z)%8)/9.f;
    };
    OceanMesh whole,part;
    auto state=initialState;
    state.ocean_time=2.375;
    assert(whole.prepare(mask,-32,-48,32,32,read) && whole.update(state,-32,-48));
    auto const expected=topology(whole);
    std::map<Key,OceanVertex> reference;
    for(auto const& v:whole.vertices()) reference.emplace(Key(v.x,v.z),v);
    std::set<Key> actual;
    size_t shared=0;
    for(int z:{-48,-32}) for(int x:{-32,-16}) {
        assert(part.prepare(mask,x,z,16,16,read) && part.update(state,-32,-48));
        for(auto const& v:part.vertices()) {
            assert(same(v,reference.at({v.x,v.z})));
            if(v.x==-16 || v.z==-32) ++shared;
        }
        for(auto face:topology(part)) assert(actual.insert(face).second);
    }
    assert(shared>80 && actual==expected);
}

void extremes() {
    OceanMask mask;
    OceanMesh mesh;
    mask.update(0,0,62,130,sea);
    assert(mesh.prepare(mask,-128,-128,256,256));
    assert(mesh.vertices().size()==257*257 && mesh.indices().size()==256*256*6);
    assert(*std::max_element(mesh.indices().begin(),mesh.indices().end())==257*257-1);
    auto const* points=mesh.vertices().data();
    auto const* ids=mesh.indices().data();
    mask.invalidate(0,0);
    mask.update(0,0,62,130,[](int,int,int){return 0;});
    assert(mesh.prepare(mask,-127,-129,256,256) && mesh.indices().size()==(256*256-1)*6);
    assert(mesh.vertices().data()==points && mesh.indices().data()==ids);
    Settings high;
    high.oceanBaseSpeed=high.oceanWeatherClear=high.oceanWeatherRain=high.oceanWeatherThunder=3.f;
    high.oceanWaveHeightMultiplier=high.oceanHorizontalWaveScale=2.f;
    auto state=initialState;
    for(int i=0;i<100;++i) assert(advance(state,.25,1.f,1.f,high));
    assert(mesh.prepare(mask,-5,-5,10,10) && mesh.update(state,0,0));
    assert(topology(mesh).size()==99);
}

void bench(int side,float detail) {
    using Clock=std::chrono::steady_clock;
    OceanMask m;
    OceanMesh mesh;
    m.update(0,0,62,side,sea);
    auto state=initialState;
    auto prepare=[&](){return mesh.prepare(m,-side/2,-side/2,side,side);};
    assert(prepare() && mesh.update(state,0,0,detail));
    auto const* points=mesh.vertices().data();
    auto const* ids=mesh.indices().data();
    auto const start=Clock::now();
    for(int i=0;i<25;++i) assert(prepare());
    auto const us=std::chrono::duration<double,std::micro>(Clock::now()-start).count()/25.;
    std::array<double,51> times{};
    double check=0.;
    for(auto& ms:times) {
        state.ocean_time+=1./60.;
        auto const t=Clock::now();
        assert(mesh.update(state,0,0,detail));
        ms=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
        assert(mesh.vertices().data()==points && mesh.indices().data()==ids);
        for(auto const& v:mesh.vertices()) check+=v.y+v.nx+v.nz;
    }
    std::sort(times.begin(),times.end());
    std::printf("%dx%d %d bands, %zu vertices, prepare %.1f us, update median %.3f ms p95 %.3f ms, checksum %.4f\n",
        side,side,pixelBands(detail),mesh.vertices().size(),us,times[25],times[48],check);
}
}
int main() {
    moving();
    gates();
    seams();
    extremes();
    std::puts("Ocean mesh checks passed");
    for(int side:{8,16,32,64}) for(float detail:{0.f,1.f}) bench(side,detail);
}
