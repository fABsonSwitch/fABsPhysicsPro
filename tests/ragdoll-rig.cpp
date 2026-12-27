#include "RagdollRig.h"
#include <bit>
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro::ragdoll;
static bool equal(Vec a,Vec b) {return (a-b).sq()==0;}

// A separate Java fixture using 26.4's JOML 1.10.9 generated the expected
// raw float sequence checksum. Unrelated transforms reveal swapped scales.
static void compareAnchors() {
    uint32_t sequence=1;
    auto value=[](int i){return ((i*727+227)%4093-2046)/127.;};
    auto vector=[&](int i){return Vec{value(i),value(i+1),value(i+2)};};
    auto absolute=[&](int i){auto v=vector(i);return Vec{std::abs(v.x),std::abs(v.y),std::abs(v.z)};};
    auto part=[&](int i,Vec pivot,Vec scale){
        Vec vertices[24];
        for(int n=0;n<24;++n) vertices[n]=vector(i+3*n);
        return capture(pivot,vertices,scale).value();
    };
    auto record=[&](Vec v) {
        for(int axis=0;axis<3;++axis) sequence=sequence*31u+std::bit_cast<uint32_t>(float(v[axis]));
    };
    for(int i=0;i<257;++i) {
        Part pair[]{part(i+10,vector(i+1),absolute(i+86)+Vec{.1,.2,.3}),
                    part(i+100,{},absolute(i+70)+Vec{.3,.2,.1})};
        Connection links[]{{0,1}};
        auto rig=load(pair,links).value();
        assert(rig.joints.size()==1 && rig.joints[0].parent==1 && rig.joints[0].child==0);
        record(pair[0].offset);record(pair[1].offset);
        record(rig.joints[0].parentAnchor);record(rig.joints[0].childAnchor);
    }
    assert(sequence==0xd878a758u);
}
static void humanoid() {
    // Head, torso and right shoulder offsets in the neutral pose of Java
    // HumanoidModel.createMesh, divided by 16. Other centers are synthetic.
    Bone bones[]{
        {"left_leg",{}},{"right_arm",{{-5./16.,2./16.,0},{-6./16.,6./16.,0}}},
        {"left_arm",{}},{"head",{{},{0,-.25,0}}},{"right_leg",{}},
        {"body",{{},{0,.375,0}}},{"hat",{{},{0,-.24,0}}},{"left_pants",{}},
        {"jacket",{}},{"right_sleeve",{}},{"body",{{},{.5,.375,0}},1},
    };
    auto base=loadNamed(Layout::Humanoid,std::span{bones}.first(6)).value();
    assert(base.bodies.size()==6 && base.joints.size()==5 && base.roots.size()==1 && base.roots[0]==5);
    assert((base.bodies==std::vector<size_t>{5,3,1,2,4,0}));
    auto neck=base.joints[0],arm=base.joints[1];
    assert(equal(neck.childAnchor,{0,.25,0}) && equal(neck.parentAnchor,{0,-.375,0}));
    assert(equal(arm.childAnchor,{1./16.,-.25,0}) && equal(arm.parentAnchor,{-5./16.,-.25,0}));
    for(auto j:base.joints)
        assert(equal(bones[j.child].pose.offset+j.childAnchor,bones[j.parent].pose.offset+j.parentAnchor));
    auto const& settings=base.settings;
    assert(settings.lifetime==4 && settings.variance==3 && settings.mobRagdollLimit==16);
    assert(settings.mode==Mode::Articulated && settings.jointBreakForce==1.f && settings.jointBlood==1.f);
    assert(sampleLifetime(settings,0,.5)==4.f && sampleLifetime(settings,.5f,.5)==5.5f);
    assert(sampleLifetime(settings,.5f,6.)==6.f && !sampleLifetime(settings,1.f,.5));
    auto const limits=base.limits;
    assert(!limits.breakForce && limits.stiffness==1 && limits.damping==1);
    assert(limits.swing1==float(std::numbers::pi/2) && limits.swing1==limits.swing2);
    assert(limits.twistLow==-limits.swing1 && limits.twistHigh==limits.swing1);
    auto player=loadNamed(Layout::Player,bones).value();
    assert(player.bodies.size()==6 && player.joints.size()==5 && player.attachments.size()==5);
    int visual=0;
    for(auto const& a:player.attachments) {
        visual+=a.onlyVisual;
        if(a.child==10) assert(a.parent==5 && !a.onlyVisual && equal(a.shift,{.5,0,0}));
        if(a.child==6) assert(a.parent==3 && a.onlyVisual);
    }
    assert(visual==4);
    assert(!loadNamed(Layout::Humanoid,bones));
    bones[10].cube=2;
    assert(!loadNamed(Layout::Player,bones));
    bones[10].cube=0;
    assert(!loadNamed(Layout::Player,bones));
}
static void indexed() {
    Part pose[4]{{{1,2,3},{.5,.5,.5},{1,2,3}},{{},{0,0,0},{2,3,4}},{{},{1,1,1},{4,3,2}},{}};
    Connection links[]{{0,1},{0,2}};
    auto rig=load(pose,links).value();
    assert((rig.roots==std::vector<size_t>{1,3}));
    assert(rig.joints[1].parent==0 && rig.joints[1].child==2);
    assert(equal(rig.joints[1].parentAnchor,{2,4.5,5}) && equal(rig.joints[1].childAnchor,{0,2,6}));
    for(auto mode:{Mode::Breakable,Mode::BreakableBlood}) {
        Settings cfg;
        cfg.mode=mode;
        for(float force:{-1.f,0.f,.125f,1.f,20.f}) {
            cfg.jointBreakForce=force;
            auto loaded=load(pose,links,cfg);
            assert(loaded && loaded->limits.breakForce.has_value()==(force>0));
            if(force>0) assert(*loaded->limits.breakForce==force);
        }
    }
    Part spider[11]{};
    auto multi=loadJavaSpider(spider).value();
    assert(multi.roots[0]==4 && multi.joints.size()==10);
    static_assert(Joint::stoppedGroup==2 && Joint::stoppedMask==21);
    for(size_t i=0;i<10;++i) assert(multi.joints[i].stopCollision==(i>=2));
    Bone creature[]{{"head",{}},{"body",{}},{"left_front_leg",{}},
                    {"right_front_leg",{}},{"left_hind_leg",{}},{"right_hind_leg",{}}};
    for(auto model:{Layout::Creeper,Layout::Quadruped}) {
        auto quad=loadNamed(model,creature).value();
        assert((quad.bodies==std::vector<size_t>{1,0,3,2,5,4}));
    }
    creature[0].role="unknown";
    assert(!loadNamed(Layout::Quadruped,creature));
}
static void invalid() {
    Part parts[4]{};
    Connection valid[]{{0,1}},self[]{{0,0}},missing[]{{0,4}},cycle[]{{0,1},{1,2},{2,0}};
    Connection duplicate[]{{0,1},{1,0}},nested[]{{1,2,true},{0,1,true}};
    assert(!load(parts,{}) && !load(parts,self) && !load(parts,missing) && !load(parts,cycle));
    assert(!load(parts,duplicate) && !load(parts,nested) && !loadJavaSpider(parts));
    assert(!load(parts,valid,Settings{Mode(5)}));
    assert(!load(std::vector<Part>(partCap+1),valid));
    parts[0].scale.x=0;
    assert(!load(parts,valid));
    double nan=std::numeric_limits<double>::quiet_NaN();
    Vec verts[]{{0,0,0},{nan,0,0}};
    assert(!capture({},verts) && !capture({},{}));
    parts[0].scale.x=1;
    parts[0].pivot.z=nan;
    assert(!load(parts,valid));
    assert(!launch({.09,0,0},{}) && !launch({1,0,0},{1,0,0}));
    auto initial=launch({0,-1,2},{0,.5,.75}).value();
    assert(equal(initial.linear,{0,-1,2}) && equal(initial.angular,{-5,0,2.5}));
}
int main() {
    compareAnchors();
    humanoid();
    indexed();
    invalid();
    std::puts("257 JOML anchor pairs, named rigs, fixed overlays, D6 defaults, launch and graph checks passed");
}
