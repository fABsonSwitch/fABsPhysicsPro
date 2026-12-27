#include "Plants.h"
#include <cassert>
#include <cstdio>

using namespace physics_pro::plants;
static bool near(Vec a,Vec b,double epsilon=1.e-7) {return (a-b).sq()<epsilon*epsilon;}
struct Scene {
    Wind air{};
    FluidCell water{};
    std::optional<MovingBox> obstacle;
    int visits{};
    Wind wind(Vec) const {return air;}
    auto fluid(Vec p) const {return physics_pro::plants::fluid(p,water);}
    template<class Emit> bool visit(Box box,Emit emit) {
        assert(box.valid());
        ++visits;
        if(obstacle) emit(*obstacle);
        return true;
    }
};
static std::array<Block,2> pairOf(Kind kind) {
    return {Block{{0,-2,0},kind,{.5,.5,.5},{1,1,1},7},
            Block{{0,-1,0},kind,{.5,.5,.5},{1,1,1},8}};
}
static void ids() {
    constexpr Kind legacy[]={Kind::Sunflower,Kind::Lilac,Kind::TallGrass,Kind::LargeFern,Kind::RoseBush,Kind::Peony};
    constexpr char const* ids[]={"sunflower","lilac","tall_grass","large_fern","rose_bush","peony"};
    for(int i=0;i<6;++i) {
        assert(classify("minecraft:double_plant",i)==legacy[i] && classify(ids[i])==legacy[i]);
        auto r=defaults(legacy[i]);
        assert(r.bottomFixed && r.noGravity && r.linkedPhysics && !r.sideConnection);
        assert(r.stiffness==110.f && r.damping==48.f && near(r.hitboxScale,{1,1,1}));
    }
    assert(!classify("double_plant") && !classify("double_plant",6));
    assert(!classify("tallgrass") && !classify("short_grass") && !classify("fern"));
    assert(!classify("custom:kelp") && !classify("poppy") && !classify("vine"));
    assert(classify("minecraft:kelp")==Kind::Kelp && classify("kelp_plant")==Kind::Kelp);
    assert(classify("reeds")==Kind::SugarCane && classify("minecraft:sugar_cane")==Kind::SugarCane);
    assert(classify("minecraft:seagrass",1)==Kind::TallSeagrass && classify("seagrass",2)==Kind::TallSeagrass);
    assert(!classify("seagrass") && !classify("seagrass",0) && !classify("seagrass",3));
    assert(classify("tall_seagrass")==Kind::TallSeagrass);
    auto const k=defaults(Kind::Kelp),s=defaults(Kind::TallSeagrass),c=defaults(Kind::SugarCane);
    assert(k.bottomFixed && !k.noGravity && k.stiffness==45 && k.damping==45);
    assert(s.bottomFixed && !s.noGravity && s.stiffness==110 && s.damping==48);
    assert(c.bottomFixed && c.noGravity && c.stiffness==2300 && c.damping==90);
}
static void water() {
    using physics_pro::debris::acceleration;
    Vec p{.5,-.25,.5};
    FluidCell f{.75,false,{.3,-1,.4}};
    assert(!fluid(p,f).wet && fluid({0,-.25001,0},f).wet);
    f.sameFluidAbove=true;
    auto current=fluid(p,f);
    assert(current.wet && near(current.flow,{.3,0,.4}));
    assert(near(acceleration({},current),{1.38,2,1.84}));
    f.bubble=Bubble::DragDown;
    assert(fluid(p,f).flow.y==-2.);
    f.bubble=Bubble::Lift;
    assert(fluid(p,f).flow.y==8.);
    f.bubble=Bubble::None;
    f.wave=Vec{0,-.01,0};
    assert(!fluid(p,f).wet && near(acceleration({},fluid(p,f)),{0,-9.81,0}));
    f.wave=Vec{.5,.25,-.5};
    assert(near(acceleration({},fluid(p,f)),{-.12,2.5,3.34}));
    f.ownHeight=-1.;
    assert(fluid(p,f).wet && near(fluid(p,f).flow,{}));
    f.wave=Vec{0,0,0};
    assert(fluid(p,f).wet);
    f.wave=Vec{0,NAN,0};
    assert(!fluid(p,f).wet && !fluid(p,f).wave);
}
static void dynamics() {
    Scene scene;
    Chain c;
    double grass=0.,cane=0.;
    for(auto kind:{Kind::TallGrass,Kind::LargeFern,Kind::Sunflower,Kind::Lilac,Kind::RoseBush,Kind::Peony,
                   Kind::SugarCane,Kind::Kelp,Kind::TallSeagrass}) {
        auto blocks=pairOf(kind);
        assert(follows(blocks[0],blocks[1]));
        assert(c.initialize(blocks));
        assert(c.block(1)->kind==kind && c.block(1)->model==8 && !c.block(2));
        assert(near(*c.hookPosition(),{.5,-2,.5}));
        scene={};
        scene.water.ownHeight=aquatic(kind)?1.:-1.;
        c.setFrozen(true);
        assert(!c.advance(.05,scene).steps && !scene.visits);
        c.setFrozen(false);
        assert(c.advance(.05,scene).steps==2 && scene.visits==2);
        assert(near(c.pose(1)->position,{.5,-.5,.5}));
        if(aquatic(kind)) scene.water.flow={.5,0,0};
        else scene.air={{1,0,0},.25f};
        for(int i=0;i<10;++i) assert(c.advance(.05,scene).steps==2);
        double const bend=c.pose(1)->position.x-.5;
        assert(bend>0. && near(*c.worldPoint(0,{.5,0,.5}),*c.hookPosition()));
        assert(near(*c.worldPoint(0,{.5,1,.5}),*c.worldPoint(1,{.5,0,.5})));
        if(kind==Kind::TallGrass) grass=bend;
        if(kind==Kind::SugarCane) cane=bend;
        assert(c.initialize(blocks));
        scene.air={};
        scene.water.flow={};
        scene.obstacle=MovingBox{{{-.5,-.8,0},{.05,-.2,1}},{2,0,0}};
        assert(c.advance(.025,scene).contacts && c.pose(1)->position.x>.5);
    }
    assert(cane<grass);
}
static void growth() {
    Chain c,fallen;
    auto kelp=pairOf(Kind::Kelp);
    assert(c.initialize(kelp));
    auto other=kelp;
    other[1].kind=Kind::TallSeagrass;
    assert(!follows(other[0],other[1]) && !c.initialize(other) && !c.refresh(other[1]));
    assert(!c.extend({{0,0,0},Kind::TallSeagrass}));
    assert(!c.extend({{0,-3,0},Kind::Kelp}));
    assert(c.extend({{0,0,0},Kind::Kelp}));
    kelp[1].model=99;
    assert(c.refresh(kelp[1]) && c.block(1)->model==99);
    assert(c.detach({0,-1,0},fallen,{.5f}) && fallen.detached() && !fallen.hookPosition());
    assert(c.size()==1 && fallen.size()==2 && fallen.block(0)->kind==Kind::Kelp);
    assert(fallen.block(1)->cell.y==0 && fallen.remaining()==5.5f);
    Scene scene;
    scene.water.ownHeight=1.;
    assert(fallen.advance(.05,scene).steps==2 && fallen.pose(0)->position.y>-.5);
    scene.water.ownHeight=-1.;
    assert(fallen.advance(.25,scene).steps==10 && fallen.pose(0)->position.y<-.5);
    assert(near(*c.hookPosition(),{.5,-2,.5}));
}
int main() {
    ids();
    water();
    dynamics();
    growth();
    std::puts("Plants: nine families, fluid rules, anchored movement, contacts and growth passed");
}
