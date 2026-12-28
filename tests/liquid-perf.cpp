// Run through tools/compare_liquid.py to inject the pre-change solver.
#include "LiquidSolver.h"
#if __has_include("LiquidPerfBaseline.h")
#include "LiquidPerfBaseline.h"
#endif
#include <bit>
#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace physics_pro::liquid;
using physics_pro::Vector;
struct Scene {
    int mode{};
    uint64_t trace=987654321,reads=0,sinks=0;
    void add(uint64_t n) {trace=(trace^n)*1099511628211ull;}
    void key(BlockKey k){add(uint32_t(k.x));add(uint32_t(k.y));add(uint32_t(k.z));}
    Voxel read(BlockKey k) {
        ++reads;key(k);
        if(mode==0 || mode==3 || mode==4 || mode==6) return Voxel::Empty;
        if(mode==5) {
            if(k.x>=2 && k.z>=0) return Voxel::Water;
            if(k.x>=2) return Voxel::Magma;
            if(k.y<0) return Voxel::Missing;
            return Voxel::Empty;
        }
        if(mode==7 && k.y<0) return Voxel::Partial;
        if(k.y<0 || (mode==2 && k.x>=3 && k.y<4)) return Voxel::Solid;
        return Voxel::Empty;
    }
    void position(Vector p) {
        add(std::bit_cast<uint64_t>(p.x));add(std::bit_cast<uint64_t>(p.y));add(std::bit_cast<uint64_t>(p.z));
    }
    template<class Sim>
    void step(Sim& solver,unsigned n) {
        if(mode==3) {
            for(int i=0;i<4;++i) add(solver.enqueue({{i*200-300,1,i*127-200},Outlet(i),13}));
        } else if(mode==6) {
            // The first source sets the origin, the others sit at its range limit.
            constexpr BlockKey at[]{{0,0,0},{-65500,65500,-65500},{65500,-65500,65500},{65500,65500,-65500}};
            for(int i=0;i<4;++i) add(solver.enqueue({at[i],Outlet(i),13}));
        } else if(mode==4) {
            if(n==0) add(solver.enqueue({{0,1,0},Outlet::East,3072}));
            else add(solver.enqueue({{0,1,0},Outlet::East,320}));
        } else add(solver.enqueue({{0,1,0},Outlet::East,52}));
        auto sink=[&](Contact c,Vector p){
            ++sinks;key(c.key);add(uint32_t(c.type));position(p);
        };
        struct Shapes {
            Scene& owner;
            Voxel operator()(BlockKey k) {return owner.read(k);}
            std::span<Box const> boxes(BlockKey) const {
                static constexpr Box steps[]{{{0,0,0},{1,.5f,1}},{{.5f,.5f,0},{1,1,1}}};
                return steps;
            }
        } shapes{*this};
        auto t=mode>=7 ? solver.advance(shapes,sink) : solver.advance([&](BlockKey k){return read(k);},sink);
        add(t.admitted);add(t.expired);add(t.water);add(t.magma);add(t.missing);add(t.retired);
    }
    template<class Sim>
    void render(Sim const& solver) {
        solver.positions([&](Instance const& i){
            position(i.previous);position(i.position);add(std::bit_cast<uint32_t>(i.radius));add(i.id);
        });
    }
};
#if __has_include("LiquidPerfBaseline.h")
static bool exact(V a,V b){
    for(int i=0;i<3;++i) if(std::bit_cast<uint32_t>(a[i])!=std::bit_cast<uint32_t>(b[i])) return false;
    return true;
}
#endif
template<class Sim>
double run(Sim& s,Scene& scene,unsigned n) {
    auto const start=std::chrono::steady_clock::now();
    scene.step(s,n);
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
}
static void compare(int mode,uint32_t size,float radius,int warm,int runs,uint64_t expected) {
    Config c;c.capacity=size;c.radius=radius;
    if(mode==6) c.gravity={};
    if(mode==4) {c.gravity={};c.viscosity=.68f;c.friction=1.f;}
    if(mode==5) {c.shrink=.09f;c.lifetime=.95f;c.variance=.1f;}
    Solver b(c);
    b.setThreads(4);
    Scene y{mode};
#if __has_include("LiquidPerfBaseline.h")
    LegacySolver a(c);
    auto matchThreads=[]<class S>(S& s) {if constexpr(requires {s.setThreads(4);}) s.setThreads(4);};
    matchThreads(a);
    Scene x{mode};
    std::vector<double> oldTime,newTime;
    size_t compared=0;
#endif
    for(int i=0;i<runs+warm;++i) {
#if __has_include("LiquidPerfBaseline.h")
        double before,after;
        if(i%2) {before=run(a,x,i);after=run(b,y,i);}
        else {after=run(b,y,i);before=run(a,x,i);}
        if(i>=warm) {oldTime.push_back(before);newTime.push_back(after);}
        if(a.origin()!=b.origin() || a.data().size()!=b.data().size()) throw std::runtime_error("wrong count/origin");
        compared+=a.data().size();
        for(size_t j=0;j<a.data().size();++j) {
            auto const& p=a.data()[j];auto const& q=b.data()[j];
            if(!exact(p.position,q.position) || !exact(p.previous,q.previous) || !exact(p.velocity,q.velocity) ||
               p.identity!=q.identity || std::bit_cast<uint32_t>(p.life)!=std::bit_cast<uint32_t>(q.life)) {
                std::printf("mode %d step %d particle %zu\n",mode,i,j);
                throw std::runtime_error("particle mismatch");
            }
        }
        x.render(a);y.render(b);
        if(x.trace!=y.trace || x.reads!=y.reads || x.sinks!=y.sinks) throw std::runtime_error("side effects mismatch");
#else
        y.step(b,i);
        y.render(b);
#endif
    }
    if(expected && y.trace!=expected) throw std::runtime_error("Liquid render or callback digest mismatch");
#if __has_include("LiquidPerfBaseline.h")
    std::sort(oldTime.begin(),oldTime.end());
    std::sort(newTime.begin(),newTime.end());
    auto const middle=runs/2,high=runs*9/10;
    char const* names[]={"air","floor","wall","wide","dense","sinks","far","steps","cubes"};
    std::printf("%-5s %4u %.3f checked %zu  median %.3f -> %.3f  p90 %.3f -> %.3f  speedup %.2fx  hash %llx\n",
        names[mode],size,radius,compared,oldTime[middle],newTime[middle],oldTime[high],newTime[high],
        oldTime[middle]/newTime[middle],x.trace);
#endif
}
}
int main(){
    compare(0,3072,.075f,74,41,0x87ee3c7a95d579a9ull);
    // Floor and wall traces include the box-local contact rounding from v190b.
    compare(1,3072,.075f,74,41,0x2b542973a13e0297ull);
    compare(2,3072,.075f,74,41,0x144a8b4eba90ffffull);
    compare(3,3072,.075f,74,41,0x53c887290afd6fd3ull);
    compare(4,3072,.25f,3,11,0x37822265ba53d995ull);
    compare(5,3072,.075f,26,31,0x8692a4dea4bd4633ull);
    compare(0,4096,.025f,82,21,0x3c799482709936ceull);
    compare(2,1024,.145f,23,21,0xfc7b5aa04405921full);
    compare(3,6144,.025f,120,9,0x0b0f7ca585b73cd7ull);
    compare(6,2048,.025f,45,11,0xe09eba2d1183b7e8ull);
    compare(7,3072,.075f,74,61,0xdd90ec8422f27a91ull);
    compare(8,3072,.075f,74,61,0xb1f287d5eec6c072ull);
    std::puts("Liquid render and callback digests passed.");
}
