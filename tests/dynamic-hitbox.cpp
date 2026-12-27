// Hitboxes of mapped plants against v190b. Expected sizes restate
// BoxRigidBody.createFromConvexWithOffset: an axis under 0.02 grows by 0.02
// on each side, the others keep the mesh size, then the hitbox scale applies.
#include "VegetationMesh.h"
#include <cstdio>
#include <set>

using namespace physics_pro;
using vines::Box;
using vines::Vec;
namespace db=dynamic_blocks;

static int failures=0;
#define CHECK(x) do {if(!(x)) {if(++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)

struct Scene {
    std::vector<Box> solid;
    std::optional<vines::MovingBox> actor;
    template<class Emit> bool visit(Box,Emit emit) {
        for(auto const& b:solid) emit(b);
        if(actor) emit(*actor);
        return true;
    }
};
static Vec java(Vec mesh,Vec scale) {
    for(int k=0;k<3;++k) if(std::abs(mesh[k])<.02) mesh[k]+=.04;
    return mesh.times(scale);
}
static bool column(vines::Chain& chain,db::Rule const& rule,Vec offset,Vec size,int length) {
    db::VineBinding const binding(rule);
    std::vector<vines::Block> cells;
    for(int i=0;i<length;++i) cells.push_back(binding.segment({0,i,0},offset,size,unsigned(i)));
    return chain.initialize(cells,binding.rules);
}
// How far a resting box can stay from the second segment and still touch it.
static double reach(db::Rule const& rule,Vec size,int axis) {
    double lo=0,hi=8;
    for(int n=0;n<30;++n) {
        double const gap=(lo+hi)*.5;
        vines::Chain chain;
        if(!column(chain,rule,{.5,.5,.5},size,2)) return -1;
        Vec low{-20,.4,-20},high{21,.6,21};
        // Along Y the hook side is above, so approach the hanging end.
        if(axis==1) {low.y=.5-gap-.5;high.y=.5-gap;}
        else {low[axis]=.5+gap;high[axis]=1.+gap;}
        Scene scene;
        scene.solid={{low,high}};
        (chain.advance(.025,scene).contacts?lo:hi)=gap;
    }
    return lo;
}
static void sizes() {
    std::puts("Reach of the hitbox: mesh, scale, axis, v190b box, port box");
    auto rule=db::newRule(db::Type::Vine);
    Vec const meshes[]{{1,1,0},{0,1,1},{1,0,1},{.8,1,.01},{0,1,0},{.5,.75,.25},{1,1,.02}};
    Vec const scales[]{{1,1,1},{.1,.1,.1},{1.64,1,1},{1.5,1,1.5},{10,1,10}};
    double worst=0;
    for(auto mesh:meshes) for(auto scale:scales) {
        rule.scale=scale;
        auto const want=java(mesh,scale);
        db::VineBinding const binding(rule);
        auto const got=vines::Block{{},{},{.5,.5,.5},binding.size(mesh)}.size.times(binding.rules.hitboxScale);
        bool const flat=mesh.x<.02 || mesh.y<.02 || mesh.z<.02;
        for(int axis=0;axis<3;++axis) {
            // An explicit size never uses the thin mesh rule in any version.
            auto plain=rule;
            plain.scale={1,1,1};
            Vec explicitSize=want;
            if(std::max({want.x,want.y,want.z})>8 || std::min({want.x,want.y,want.z})<.02) continue;
            double const a=reach(plain,explicitSize,axis),b=reach(rule,mesh,axis);
            worst=std::max(worst,std::abs(a-b));
            CHECK(std::abs(a-b)<1e-6);
            if(flat && scale.x==1 && mesh.y && mesh.z==0 && mesh.x) std::printf(
                "  %.2f %.2f %.2f  x%.0f  %c  %.3f  reach %.3f, %.3f\n",mesh.x,mesh.y,mesh.z,scale.x,"XYZ"[axis],want[axis],a,b);
        }
        CHECK((got-want).sq()<1e-10 || !flat);
        CHECK(flat || (got-mesh.times(scale)).sq()<1e-10);
        // The smallest editor scale must still build a column.
        vines::Chain chain;
        CHECK(column(chain,rule,{.5,.5,.5},mesh,3));
    }
    std::printf("  largest reach error %.4f blocks\n",worst);
    // Only a missing mesh becomes a full block, scaled like any other.
    rule.scale={2,1,1};
    db::VineBinding const empty(rule);
    CHECK((empty.size({0,0,0}).times(empty.rules.hitboxScale)-Vec{2,1,1}).sq()<1e-10);
}

// The live path: captured terrain faces, the stock vine mapping, a wall.
static vegetation::Mesh wallVine() {
    using vegetation::Vertex;
    constexpr double z=.05;
    std::array<Vertex,8> face{{{{0,1,z},{.2,.3}},{{1,1,z},{.4,.3}},{{1,0,z},{.4,.5}},{{0,0,z},{.2,.5}},
                               {{0,1,z},{.2,.3}},{{0,0,z},{.2,.5}},{{1,0,z},{.4,.5}},{{1,1,z},{.4,.3}}}};
    auto mesh=vegetation::capture(face);
    CHECK(mesh);
    return mesh?*mesh:vegetation::Mesh{};
}
struct Outcome {double lean=0,worst=0;unsigned contacts=0;bool finite=true;};
static Outcome hang(vegetation::Mesh const& mesh,db::Rule const& rule,Scene scene,int ticks) {
    vines::Chain chain;
    Outcome out;
    if(!column(chain,rule,mesh.center,mesh.size,5)) {out.finite=false;return out;}
    Vec const rest=chain.pose(4)->position;
    for(int i=0;i<ticks;++i) {
        auto const report=chain.advance(.05,scene);
        out.finite=out.finite && report.steps==2 && !report.invalid;
        out.contacts+=report.contacts;
        out.lean=std::sqrt((chain.pose(4)->position-rest).sq());
        out.worst=std::max(out.worst,out.lean);
    }
    return out;
}
static void live() {
    db::Catalog catalog;
    catalog.apply(db::defaults());
    auto const& rule=*catalog.findBedrock("minecraft:vine");
    auto const mesh=wallVine();
    CHECK(mesh.size.x==1 && mesh.size.y==1 && mesh.size.z==0);
    Scene wall;
    for(int y=0;y<5;++y) wall.solid.push_back({{0,double(y),-1},{1,y+1.,0}});
    auto const still=hang(mesh,rule,wall,200);
    std::printf("Five vines hanging on a wall for 10 s: tip pushed %.4f blocks, %u wall contacts\n",still.lean,still.contacts);
    // v190b's box is 0.03 to 0.07 from the wall face, so nothing touches it.
    CHECK(still.finite && still.worst<.02);
    std::puts("Player standing in front of the vines for 2 s: distance, tip moved, contacts");
    for(double gap:{.6,.4,.2}) {
        Scene scene;
        scene.actor=vines::MovingBox{{{.2,0,.05+gap},{.8,1.8,.65+gap}},{}};
        auto const near=hang(mesh,rule,scene,40);
        std::printf("  %.1f  %.4f  %u\n",gap,near.worst,near.contacts);
        CHECK(near.finite && near.worst<.02);
    }
    // Walking into them must still move them.
    Scene push;
    push.actor=vines::MovingBox{{{.2,0,.0},{.8,1.8,.35}},{0,0,-2}};
    auto const moved=hang(mesh,rule,push,10);
    std::printf("Player inside the vines: tip moved %.3f, %u contacts\n",moved.worst,moved.contacts);
    CHECK(moved.finite && moved.contacts>0 && moved.worst>.05);
}

// ConfigVines.loadDefaultConfigSettings: these mappings hang still, all
// others keep normal gravity. The collision size must not change either.
static void gravity() {
    std::set<std::string> const still{"twisting_vines","sugar_cane","rose_bush","tall_grass","large_fern","peony",
                                      "lilac","sunflower"};
    auto const draft=db::defaults();
    CHECK(draft.rows.size()==69);
    size_t found=0;
    for(auto const& row:draft.rows) {
        bool const expected=still.contains(row.id.substr(10));
        CHECK(row.noGravity==expected);
        found+=row.noGravity;
    }
    CHECK(found==still.size());
    for(Vec size:{Vec{1,1,1},Vec{1,1,0}}) {
        vines::Chain chain,loose;
        CHECK(column(chain,db::newRule(db::Type::Vine),{.5,.5,.5},size,1));
        CHECK(chain.detach({0,0,0},loose,{}));
        Scene air;
        double const from=loose.pose(0)->position.y;
        double want=from,speed=0;
        for(int i=0;i<20;++i) {speed-=9.81*.025;want+=speed*.025;}
        for(int i=0;i<10;++i) loose.advance(.05,air);
        CHECK(std::abs(loose.pose(0)->position.y-want)<1e-6);
    }
    std::printf("Gravity: %zu of %zu default mappings hang still, cut vines fall at 9.81\n",found,draft.rows.size());
}
int main() {
    sizes();
    live();
    gravity();
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
