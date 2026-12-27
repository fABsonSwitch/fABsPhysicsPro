#include "Hanging.h"
#include "Hinges.h"
#include "HardwareCapture.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::hardware;
static bool near(Vec a,Vec b,double eps=1.e-7) {return (a-b).sq()<eps*eps;}
struct Scene {
    int calls=0;
    bool available=true;
    std::optional<MovingBox> obstacle;
    Wind field{};
    Wind wind(Vec) const {return field;}
    template<class Emit> bool visit(Box box,Emit emit) {
        assert(box.valid());
        ++calls;
        if(obstacle) emit(*obstacle);
        return available;
    }
};
static void names() {
    State y{true},h{false,true,false,8};
    assert(classify("chain",y)==Kind::Chain && classify("minecraft:iron_chain",y)==Kind::Chain);
    assert(!classify("chain",{}) && !classify("lantern",y));
    assert(classify("soul_lantern",h)==Kind::Lantern && classify("lantern",h)==Kind::Lantern);
    assert(classify("waxed_weathered_copper_chain",y)==Kind::Chain);
    assert(classify("oxidized_copper_lantern",h)==Kind::Lantern);
    assert(!classify("sea_lantern",h) && !classify("custom:lantern",h));
    assert(classify("oak_hanging_sign",h)==Kind::Sign && !classify("oak_hanging_sign",{}));
    assert(!classify("oak_wall_hanging_sign",h) && !classify("poplar_hanging_sign",h));
    assert(leafKind("minecraft:wooden_door")==Leaf::Door && leafKind("trapdoor")==Leaf::Trapdoor);
    assert(leafKind("waxed_exposed_copper_door")==Leaf::Door && leafKind("iron_trapdoor")==Leaf::Trapdoor);
    assert(leafKind("pale_oak_door")==Leaf::Door && leafKind("warped_trapdoor")==Leaf::Trapdoor);
    assert(!leafKind("custom:oak_door") && !leafKind("poplar_door") && !leafKind("door"));
}
static void suspensions() {
    Suspension chain;
    std::array<Segment,3> blocks{{
        {{0,1,0},Kind::Lantern,{.5,.5,.5},{.375,.625,.375},1},
        {{0,2,0},Kind::Chain,{.5,.5,.5},{.2,1,.2},2},
        {{0,3,0},Kind::Chain,{.5,.5,.5},{.2,1,.2},3}}};
    assert(chain.initialize(blocks) && chain.block(0)->model==3);
    assert(chain.motion().drive(0)->stiffness==60 && chain.motion().drive(2)->damping==40);
    assert(near(*chain.motion().anchor(),{.5,4,.5}));
    assert(near(chain.bounds().size(),{1,3,1}));
    Scene scene;
    assert(chain.advance(.05,scene).steps==2 && scene.calls==4);
    chain.setFrozen(true);
    assert(!chain.advance(.05,scene).steps);
    chain.setFrozen(false);
    assert(!chain.moveAnchor({21,4,.5}) && chain.moveAnchor({.6,4,.5}));
    scene.available=false;
    assert(chain.advance(.05,scene).unavailable && near(*chain.motion().anchor(),{.5,4,.5}));
    scene.available=true;
    assert(chain.advance(.05,scene).steps==2 && near(*chain.worldPoint(0,{.5,1,.5}),{.6,4,.5}));
    assert(near(*chain.worldPoint(0,{.5,1,.5},.5),{.55,4,.5}));
    assert(chain.motion().pose(0)->position.x>.5);
    assert(near(*chain.worldPoint(1,{.5,0,.5}),*chain.worldPoint(2,{.5,1,.5})));
    assert(chain.initialize(blocks));
    scene.obstacle=MovingBox{{{-.5,1.3,0},{.23,1.7,1}},{2,0,0}};
    assert(chain.advance(.025,scene).contacts && chain.motion().pose(2)->position.x>.5);
    scene.obstacle.reset();
    Suspension fallen;
    assert(chain.detach({0,2,0},fallen,{.5f}) && fallen.size()==2 && chain.size()==1);
    assert(fallen.recheck(1) && !fallen.recheck(0) && fallen.motion().remaining()==5.5f);
    assert(!fallen.moveAnchor({}) && !fallen.motion().anchor());
    assert(fallen.advance(.05,scene).steps==2 && fallen.motion().pose(0)->position.y<2.5);
    assert(chain.extend(blocks[1]));
    blocks[1].model=98;
    assert(chain.refresh(blocks[1]) && chain.block(1)->model==98);
    blocks[1].kind=Kind::Sign;
    assert(!chain.initialize(blocks) && chain.size()==2 && !chain.extend(blocks[1]));
}
static void signs() {
    for(int rot=0;rot<16;++rot) {
        Segment sign{{3,2,0},Kind::Sign,{.5,.4,.5},{.9,.7,.125},1,false,rot};
        auto d=suspensionDrive(sign,true);
        assert(d.stiffness==10 && d.damping==5 && d.axis==(rot==0 || rot==8?Axis::X:Axis::Z));
        sign.attached=true;
        assert(suspensionDrive(sign,false).axis==Axis::Any);
    }
    Suspension signs;
    Segment lower{{0,1,0},Kind::Sign,{.5,.4,.5},{.9,.7,.125},1,true,4};
    auto upper=lower;
    upper.cell.y=2;
    upper.attached=false;
    upper.rotation=8;
    upper.model=2;
    assert(signs.initialize(std::array{lower,upper}));
    assert(signs.motion().drive(0)->stiffness==10 && signs.motion().drive(1)->stiffness==45);
    Scene scene;
    scene.field={{1,0,1},.15f};
    for(int i=0;i<20;++i) assert(signs.advance(.05,scene).steps==2);
    auto q=signs.motion().pose(0)->rotation;
    assert(scene.calls==80 && std::abs(q.v.x)>1.e-4 && q.v.y==0 && q.v.z==0);
    assert(near(*signs.worldPoint(0,{.5,1,.5}),{.5,3,.5}));
    assert(!signs.extend({{0,0,0},Kind::Chain}));
    upper.attached=true;
    assert(!signs.refresh(upper));
    Suspension loose;
    assert(signs.detach(upper.cell,loose,{}) && !loose.recheck(1));
}
static Box geometry(LeafState s) {
    bool const door=s.kind==Leaf::Door;
    auto const h=hinge(s);
    Vec center=h.pivot;
    Vec extent;
    if(door) {
        center.y=1.;
        if(s.facing==Facing::North || s.facing==Facing::South) {
            center.x=.5;extent={1,2,.1875};
        } else {center.z=.5;extent={.1875,2,1};}
    } else {
        center.x=center.z=.5;extent={1,.1875,1};
    }
    if(s.open) {
        auto q=rotation(h.axis,h.opening);
        center=h.pivot+q.apply(center-h.pivot);
        extent=dyn::absolute(q.apply(extent));
    }
    return {center-extent*.5,center+extent*.5};
}
static void doors() {
    Scene scene;
    assert(near(hinge({Leaf::Door,Facing::North,false,true}).pivot,{.90625,.5,.90625}));
    assert(near(hinge({Leaf::Door,Facing::West,true,false}).pivot,{.90625,.5,.90625}));
    assert(near(hinge({Leaf::Door,Facing::South,false,true}).pivot,{.09375,.5,.09375}));
    assert(near(hinge({Leaf::Door,Facing::East,true,false}).pivot,{.09375,.5,.09375}));
    assert(hinge({Leaf::Door,Facing::East,true,false}).opening==std::numbers::pi/2.);
    assert(hinge({Leaf::Trapdoor,Facing::South,false,false,true}).opening==std::numbers::pi/2.);
    assert(hinge({Leaf::Trapdoor,Facing::West}).opening==-std::numbers::pi/2.);
    for(auto kind:{Leaf::Door,Leaf::Trapdoor}) for(auto f:{Facing::North,Facing::South,Facing::West,Facing::East})
    for(bool bit:{false,true}) for(bool opened:{false,true}) {
        bool const door=kind==Leaf::Door;
        LeafState const state{kind,f,opened,door && bit,!door && bit};
        HingedLeaf leaf;
        Cell lower{4,30,2};
        auto g=geometry(state);
        assert(leaf.initialize(lower,state,g));
        auto const h=hinge(state);
        assert(near(*leaf.motion().anchor(),lower.position()+h.pivot));
        assert(!leaf.setOpen({4,31,2},!opened) && leaf.setOpen(lower,!opened));
        auto const target=(opened?-1.:1.)*h.opening;
        assert(leaf.motion().drive(0)->target==target);
        for(int i=0;i<100;++i) {
            assert(leaf.advance(.05,scene).steps==2);
            assert(near(*leaf.worldPoint(h.pivot,.4),*leaf.motion().anchor()));
        }
        auto const center=*leaf.worldPoint(g.center())-lower.position();
        assert(near(center,h.pivot+rotation(h.axis,target).apply(g.center()-h.pivot),.04));
        if(door) {
            Vec const vec=*leaf.worldPoint(g.max)-*leaf.worldPoint(g.min);
            assert(std::abs(vec.y-2.)<1.e-7);
        } else assert(std::abs(center.y-(opened?h.pivot.y:.5))<.04);
        assert(leaf.setOpen(lower,opened) && leaf.motion().drive(0)->target==0.);
        for(int i=0;i<100;++i) assert(leaf.advance(.05,scene).steps==2);
        assert(near(*leaf.worldPoint(g.center()),lower.position()+g.center(),.04));
    }
    HingedLeaf leaf,loose;
    LeafState state{};
    assert(!leaf.initialize({},LeafState{Leaf::Door,Facing::South,false,false,true},geometry(state)));
    assert(leaf.initialize({},state,geometry(state)));
    assert(leaf.setOpen({},true) && leaf.advance(.05,scene).steps==2);
    auto const during=leaf.motion().pose(0)->position;
    assert(!near(during,geometry(state).center(),.01));
    assert(leaf.setOpen({},false) && near(during,leaf.motion().pose(0)->position));
    for(int i=0;i<100;++i) {
        assert(leaf.advance(.05,scene).steps==2);
        assert(near(*leaf.worldPoint(hinge(state).pivot,.5),hinge(state).pivot));
    }
    assert(near(leaf.motion().pose(0)->position,geometry(state).center(),.01));
    scene.obstacle=MovingBox{{{.65,.5,.6},{.9,1.4,.85}},{0,0,2}};
    assert(leaf.advance(.05,scene).contacts>0 && leaf.motion().pose(0)->position.z>.90625);
    LeafOptions config;
    config.collision=false;
    assert(leaf.initialize({},state,geometry(state),config) && !leaf.advance(.05,scene).contacts);
    assert(leaf.detach({},loose,{.5f}) && loose.motion().remaining()==5.5f && !loose.motion().anchor());
    assert(!loose.setOpen({},true) && loose.advance(.025,scene).contacts>0);
}
static capture::Model panel(Box shape) {
    // Opposite complete local faces give the same captured box as a full
    // six-quad leaf with its shared top/bottom culled.
    auto mesh=std::make_shared<physics_pro::vegetation::Mesh>();
    auto const s=shape.size();
    mesh->center=shape.center();
    mesh->size=s;
    for(int side:{-1,1}) {
        physics_pro::vegetation::Sprite f{};
        f.center=shape.center()+Vec{0,0,s.z*side*.5};
        f.right={1,0,0};f.up={0,1,0};
        f.halfWidth=s.x*.5;f.halfHeight=s.y*.5;
        mesh->quads.push_back(f);
    }
    return mesh;
}
static void captures() {
    for(auto kind:{Leaf::Door,Leaf::Trapdoor}) for(auto facing:{Facing::North,Facing::South,Facing::East,Facing::West})
    for(bool side:{false,true}) for(bool opened:{false,true}) {
        auto const door=kind==Leaf::Door;
        LeafState const bind{kind,facing,opened,door && side,!door && side};
        auto current=bind;
        current.open=!opened;
        auto const g=geometry(bind),target=geometry(current);
        assert(capture::matches(g,capture::expected(bind)));
        auto half=g;
        if(door) half.max.y=1.;
        auto face=panel(half);
        std::array<capture::Model,2> models{face,face};
        auto measured=capture::bounds(std::span{models}.first(door?2:1));
        assert(measured && capture::matches(*measured,g));
        auto upright=bind;
        upright.open=true;
        auto inferred=capture::resolve(kind,opened,bind.right,bind.top,*measured,geometry(upright));
        assert(inferred && inferred->facing==facing);
        if(!door && !opened) assert(!capture::resolve(kind,opened,false,bind.top,g));
        auto const h=hinge(bind);
        auto const q=rotation(h.axis,h.opening*(opened?-1.:1.));
        Vec const origin{32,-10,-72};
        for(unsigned i=0;i<(door?2u:1u);++i) {
            Vec from=g.center(),to=target.center();
            if(door) from.y=to.y=.5+double(i);
            auto first=capture::relative({origin+g.center(),{}},bind,current.open,g.center(),to);
            auto end=capture::relative({origin+target.center(),q},bind,current.open,g.center(),to);
            assert(near(first.position,origin+from) && near(end.position,origin+to));
            assert(near(end.rotation.apply({1,0,0}),{1,0,0}));
            assert(near(first.rotation.apply(to-h.pivot),from-h.pivot));
        }
    }
    assert(!capture::bounds({}));
    auto a=panel({{0,0,0},{1,1,.1875}}),b=panel({{0,0,.8125},{1,1,1}});
    assert(!capture::bounds(std::array{a,b}) && !capture::bounds(std::array{a,capture::Model{}}));
    assert(!capture::resolve(Leaf::Door,false,false,false,{}));
    assert(capture::signRotation(180)==8 && capture::signRotation(-90)==12 && capture::signRotation(360)==0);
    assert(!capture::signRotation(NAN) && !capture::signRotation(84));
    Vec center{10000.5,74.5,-6111.5},camera{9998.25,76.,-6109.1};
    capture::SignDraw sign{99,center,{center,{}},{center+Vec{0,.1,.25},rotation(Axis::X,.4)}};
    auto t=capture::transform(sign,99,1.,camera);
    assert(t && near(t->translation+t->rotation.apply(center-camera),sign.after.position-camera));
    Vec const letter{.25,.125,.03};
    assert(near(t->translation+t->rotation.apply(center+letter-camera),
                sign.after.position-camera+sign.after.rotation.apply(letter)));
    assert(!capture::transform(sign,18,1.,camera) && !capture::transform(sign,99,1.1,camera));
    assert(!capture::transform(sign,99,.5,{}));
}
int main() {
    names();suspensions();signs();doors();captures();
    std::puts("Chains, lanterns, signs and all 32 hinged state transitions passed");
}
