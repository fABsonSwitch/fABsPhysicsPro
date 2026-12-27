// Liquid against slabs, stairs, fences and other partial shapes. Expected
// contacts restate v190b: pbf_integrate.comp resolveLocalBox over a list of
// boxes, before the voxel grid. Shapes are the game's own, in cell units.
#include "LiquidSolver.h"
#include <chrono>
#include <cstdio>
#include <functional>

using namespace physics_pro;
using namespace physics_pro::liquid;
constexpr Outlet east{0},down{3}; // order of the solver's outlet normals
static int failures=0;
#define CHECK(x) do {if(!(x) && ++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);} while(0)

using Shape=std::vector<Box>;
struct Named {char const* name;Shape shape;};
static Named const shapes[]{
    {"bottom slab",{{{0,0,0},{1,.5f,1}}}},{"top slab",{{{0,.5f,0},{1,1,1}}}},
    {"stairs",{{{0,0,0},{1,.5f,1}},{{.5f,.5f,0},{1,1,1}}}},{"fence",{{{.375f,0,.375f},{.625f,1.5f,.625f}}}},
    {"joined fence",{{{.375f,0,0},{.625f,1.5f,1}}}},{"carpet",{{{0,0,0},{1,.0625f,1}}}},
    {"cactus",{{{.0625f,0,.0625f},{.9375f,.9375f,.9375f}}}},{"thin wall",{{{0,0,.8125f},{1,1,1}}}}};

struct World {
    std::function<Shape const*(BlockKey)> partial;
    std::function<bool(BlockKey)> solid;
    bool cubes=false; // the previous rule: any blocking shape is a full block
    Voxel operator()(BlockKey k) const {
        if(solid && solid(k)) return Voxel::Solid;
        auto const* s=partial(k);
        return !s?Voxel::Empty:cubes?Voxel::Solid:shapeVoxel(*s);
    }
    std::span<Box const> boxes(BlockKey k) const {return *partial(k);}
};

// resolveLocalBox and sweptLocalBoxHit, box centred, written out separately.
static V javaBox(V position,V guide,Box b,float radius) {
    V const center=(b.lo+b.hi)*.5f,half=(b.hi-b.lo)*.5f;
    V p=position-center,g=guide-center,near=p;
    for(int i=0;i<3;++i) near[i]=std::clamp(p[i],-half[i],half[i]);
    V const apart=p-near;
    float const d2=apart.square();
    if(d2>=radius*radius) {
        float entry=0,exit=1;
        V normal{},way=p-g;
        for(int i=0;i<3;++i) {
            float const lo=-half[i]-radius,hi=half[i]+radius;
            if(std::abs(way[i])<1e-8f) {if(g[i]<lo || g[i]>hi) return position;continue;}
            float a=(lo-g[i])/way[i],c=(hi-g[i])/way[i];
            if(a>c) std::swap(a,c);
            if(a>entry) {entry=a;normal={};normal[i]=way[i]>0?-1.f:1.f;}
            exit=std::min(exit,c);
            if(entry>exit) return position;
        }
        if(normal.square()<.5f) return position;
        V const contact=g+way*std::max(entry-1e-4f,0.f);
        V rest=p-contact;
        float const into=rest.dot(normal);
        if(into<0) rest=rest-normal*into;
        return center+contact+rest+normal*1e-4f;
    }
    if(d2>1e-12f) return center+near+apart*(radius/std::sqrt(d2));
    for(int i=0;i<3;++i) {
        if(g[i]<=-half[i]-radius) {p[i]=-half[i]-radius;return center+p;}
        if(g[i]>=half[i]+radius) {p[i]=half[i]+radius;return center+p;}
    }
    float best=1e20f;int face=0;
    for(int i=0;i<3;++i) {
        if(p[i]+half[i]<best) {best=p[i]+half[i];face=2*i;}
        if(half[i]-p[i]<best) {best=half[i]-p[i];face=2*i+1;}
    }
    p[face/2]=face%2?half[face/2]+radius:-half[face/2]-radius;
    return center+p;
}

static void contacts() {
    uint32_t seed=1;
    auto random=[&]{return unitFloat(seed++);};
    double worst[2]{}; // one box, several boxes
    long moved=0,normals=0;
    for(auto const& s:shapes) for(int n=0;n<20000;++n) {
        BlockKey const origin{(n%16)*9-70,n%5,-(n%23)},at{n%2,-(n%2),0};
        World world{[&](BlockKey k){return k==plus(origin,at)?&s.shape:nullptr;},{}};
        static VoxelFrame shared;
        auto read=shared.begin(world);
        V const guide{random()*3-1.f+at.x,random()*3.2f-.9f+at.y,random()*3-1.f+at.z};
        V const p=guide+V{random()-.5f,random()-.5f,random()-.5f};
        float const r=.02f+.16f*random();
        V want=p,got=p;
        V const shift{float(at.x),float(at.y),float(at.z)};
        for(auto b:s.shape) want=javaBox(want,guide,{b.lo+shift,b.hi+shift},r);
        collision::resolvePartials(got,guide,r,origin,read);
        auto& w=worst[s.shape.size()>1];
        w=std::max(w,double(std::sqrt((want-got).square())));
        moved+=(want-p).square()>0;
        // Every touching box counts in the final pass, and no other.
        int expected=0,found=0;
        for(auto b:s.shape) expected+=(p-collision::nearest(p,{b.lo+shift,b.hi+shift})).square()<=(r+.09f)*(r+.09f);
        collision::partials(p,p,r+.09f,origin,read,[&](Box b){V normal;found+=collision::touch(p,b,r+.09f,normal);});
        CHECK(expected==found);
        normals+=found;
        // The voxel pass must leave a partial cell alone.
        V same=p;
        CHECK(collision::process<collision::Stage::Integrate>(same,guide,r,origin,read) && (same-p).square()==0);
    }
    std::printf("Contacts: %zu against v190b's box rule, %ld moved, largest difference %.7f (stairs %.7f), %ld normals\n",
        std::size(shapes)*20000,moved,worst[0],worst[1],normals);
    // Two stair boxes share a face: rounding decides whether the second one
    // adds the reference's own 1e-4 skin.
    CHECK(worst[0]<2e-5 && worst[1]<1.6e-4 && moved>5000 && normals>5000);
    CHECK(shapeVoxel(Shape{})==Voxel::Empty && shapeVoxel(Shape{{{0,0,0},{1,1,1}}})==Voxel::Solid);
    CHECK(shapeVoxel(shapes[2].shape)==Voxel::Partial);
}

// Pour onto a floor of one shape. Solid ground lies one cell further down.
struct Pour {double low=1e9,high=-1e9,share=0;size_t count=0;bool finite=true;};
static Pour pour(World& world,Outlet outlet,BlockKey from,int ticks,std::function<bool(Vector)> counts) {
    Config config;
    config.lifetime=30;config.variance=0;config.capacity=600;
    Solver solver(config);
    for(int i=0;i<ticks;++i) {
        if(i<60) solver.enqueue({from,outlet,2});
        solver.advance(world,[](Contact,Vector){});
    }
    Pour out;
    for(auto const& p:solver.data()) {
        auto const at=solver.world(p.position);
        out.finite=out.finite && std::isfinite(at.x+at.y+at.z);
        if(counts(at)) ++out.count;
        out.low=std::min(out.low,at.y);out.high=std::max(out.high,at.y);
    }
    out.share=solver.data().empty()?0:double(out.count)/double(solver.data().size());
    return out;
}
static void scenes() {
    std::puts("Lowest droplet after 5 s on a floor of one shape (previous rule, new rule, surface)");
    float const r=Config{}.radius*.72f;
    for(auto const& s:shapes) {
        std::string_view const name=s.name;
        if(name!="bottom slab" && name!="carpet" && name!="stairs" && name!="top slab") continue;
        double low[2]{};
        for(int next=0;next<2;++next) {
            World world{[&](BlockKey k){return k.y==0?&s.shape:nullptr;},[](BlockKey k){return k.y<0;},!next};
            auto const p=pour(world,down,{0,3,0},200,[](Vector){return true;});
            CHECK(p.finite);
            low[next]=p.low-r;
        }
        double const surface=name=="carpet"?.0625:name=="top slab"?1.:.5;
        std::printf("  %-12s %.3f  %.3f  %.4f\n",s.name,low[0],low[1],surface);
        CHECK(std::abs(low[1]-surface)<.02);
        CHECK(std::abs(low[0]-1.)<.02);
    }
    // A stream under a row of top slabs, and past fence posts in a row.
    double through[2][2]{};
    for(int kind=0;kind<2;++kind) for(int next=0;next<2;++next) {
        auto const& shape=shapes[kind?3:1].shape;
        World world{[&](BlockKey k){return k.y==0 && k.x==2 && (kind==0 || k.z!=99)?&shape:nullptr;},[](BlockKey k){return k.y<0;},!next};
        auto const p=pour(world,east,{0,0,0},200,[](Vector v){return v.x>3;});
        through[kind][next]=p.share;
        CHECK(p.finite);
    }
    std::printf("Droplets past a top slab row %.0f%%, %.0f%%; past a row of fence posts %.0f%%, %.0f%%\n",
        through[0][0]*100,through[0][1]*100,through[1][0]*100,through[1][1]*100);
    CHECK(through[0][0]<.02 && through[0][1]>.2 && through[1][0]<.02 && through[1][1]>.2);
    // One droplet falling onto a joined fence stops at 1.5, not at 1.
    World fence{[&](BlockKey k){return k.y==0 && k.x==0?&shapes[4].shape:nullptr;},{}};
    VoxelFrame frame;
    auto read=frame.begin(fence);
    V p{.5f,1.45f,.5f};
    collision::resolvePartials(p,{.5f,1.9f,.5f},.054f,{},read);
    std::printf("Fence top holds a droplet at %.3f\n",p.y-.054f);
    CHECK(std::abs(p.y-1.554f)<1e-4f);
}
static void cost() {
    // Ordinary ground must not pay much for the extra pass.
    Config config;
    config.lifetime=30;config.capacity=3000;
    double ms[2]{};
    for(int kind=0;kind<2;++kind) {
        World world{[&](BlockKey k){return kind && k.y==0?&shapes[2].shape:nullptr;},[](BlockKey k){return k.y<0;}};
        Solver solver(config);
        for(int i=0;i<300;++i) {solver.enqueue({{(i%9)-4,3,(i/9%9)-4},down,10});solver.advance(world,[](Contact,Vector){});}
        auto const start=std::chrono::steady_clock::now();
        for(int i=0;i<100;++i) solver.advance(world,[](Contact,Vector){});
        ms[kind]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/100;
    }
    std::printf("One step with 3000 droplets: %.2f ms on full blocks, %.2f ms on stairs\n",ms[0],ms[1]);
}
int main() {
    contacts();
    scenes();
    cost();
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
