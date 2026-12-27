#include "RagdollRoles.h"
#include "UndeadLayers.h"
#include <cassert>
#include <cstdio>

namespace rg=physics_pro::ragdoll;
namespace roles=rg::roles;
namespace mesh=rg::mesh;
using Name=std::string_view;
using Vec=rg::Vec;
using Src=mesh::Source;

// Synthetic faces only. Names, pivot samples and face counts come from
// dev.69. Distinct texture IDs make a reorder visible to the test.
struct Fixture {
    std::array<std::vector<mesh::Face>,16> storage;
    std::vector<Src> raw;
    void part(Name name,Vec pivot={},size_t count=6,unsigned cube=0) {
        auto const index=raw.size();
        auto& faces=storage[index];
        for(size_t i=0;i<count;++i) {
            mesh::Face f;
            f.texture=uint32_t(index);
            Vec const p=pivot+Vec{-.1,-.1,i%2?.2:0};
            f.vertices={mesh::Vertex{p},{p+Vec{.2,0,0}},{p+Vec{.2,.2,0}},{p+Vec{0,.2,0}}};
            faces.push_back(f);
        }
        raw.push_back({name,pivot,faces,cube});
    }
    void verify(Name type,size_t triangleCount,size_t bodyCount) const {
        auto b=roles::map(type,raw);
        assert(b && b->sources.size()==raw.size());
        mesh::Mesh model;
        assert(b->bind(model,{rg::Mode::Breakable,2}));
        assert(model.rig().limits.breakForce==2 && model.rig().bodies.size()==bodyCount);
        assert(model.triangleCount()==triangleCount);
        rg::Dynamics d;
        assert(d.initialize(model.rig(),model.seeds()));
        size_t seen=0;
        assert(model.draw(d,1.,[&](mesh::Triangle const& t) {
            assert(t.texture==raw[t.source].faces[0].texture);
            ++seen;
        }));
        assert(seen==triangleCount);
    }
};

static void humanoid() {
    Fixture f;
    for(auto name:{"body","head","leftarm","leftleg","rightarm","rightleg"}) f.part(name);
    f.verify("minecraft:husk",72,6);
    f.raw[2].role="leftArm";f.raw[5].role="right_leg";
    auto b=roles::map("minecraft:zombie",f.raw);
    assert(b && b->sources[2].role=="left_arm" && b->sources[5].role=="right_leg");
    f.part("hat");
    f.verify("minecraft:skeleton",84,6);
    f.part("leftSleeve");f.part("rightPants");f.part("jacket");
    f.verify("minecraft:player",120,6);
    assert(!roles::map("minecraft:skeleton",f.raw));
    f.part("head",{},6,1);
    f.verify("minecraft:player",132,6);
    f.raw.back().cube=2;
    assert(!roles::map("minecraft:player",f.raw));
    f.raw.back().cube=0;
    assert(!roles::map("minecraft:player",f.raw));
}
static void quadrupeds() {
    for(Name type:{"minecraft:pig","minecraft:cow","minecraft:creeper"}) {
        bool const pig=type=="minecraft:pig",cow=type=="minecraft:cow";
        Fixture f;
        f.part("body",{},cow?18:pig?12:6);
        f.part("head",{},cow?24:pig?12:6);
        for(auto n:{"leg0","leg1","leg2","leg3"}) f.part(n);
        auto b=roles::map(type,f.raw);
        assert(b && b->family==(cow||pig?roles::Family::Quadruped:roles::Family::Creeper));
        assert(b->sources[2].role=="right_hind_leg" && b->sources[3].role=="left_hind_leg");
        assert(b->sources[4].role=="right_front_leg" && b->sources[5].role=="left_front_leg");
        f.verify(type,cow?132:pig?96:72,6);
        f.raw[4].role="front_leg0";
        f.raw[3].role="leftHindLeg";
        f.raw[2].role="hindLeg0";
        f.raw[5].role="left_front_leg";
        f.verify(type,cow?132:pig?96:72,6);
        f.raw[4].role="leg0";
        assert(!roles::map(type,f.raw));
    }
}
static void spider() {
    Fixture f;
    f.part("body0",{0,.562,0});f.part("body1",{-.556,.562,-.083});f.part("head",{.185,.562,.028});
    f.part("leg0",{-.160,.562,.229});f.part("leg1",{-.087,.562,-.266});
    f.part("leg2",{-.099,.562,.238});f.part("leg3",{-.025,.562,-.256});
    f.part("leg4",{-.037,.562,.247});f.part("leg5",{.037,.562,-.247});
    f.part("leg6",{.025,.562,.256});f.part("leg7",{.099,.562,-.238});
    // Verify side and hind-to-front sequence independently of the name map.
    Vec const forward=f.raw[2].pivot-f.raw[0].pivot;
    Vec const right=forward.cross({0,1,0});
    double previous=-100;
    for(size_t i=3;i<11;i+=2) {
        assert((f.raw[i].pivot-f.raw[i+1].pivot).dot(right)>0);
        double const next=(f.raw[i].pivot+f.raw[i+1].pivot).dot(forward);
        assert(next>previous);
        previous=next;
    }
    f.verify("minecraft:spider",132,11);
    std::reverse(f.raw.begin(),f.raw.end());
    f.verify("minecraft:cave_spider",132,11);
    auto b=roles::map("spider",f.raw);
    assert(b && b->edges.size()==10);
    mesh::Mesh model;
    assert(b->bind(model));
    std::array<Name,11> const javaNames{"head","right_front_leg","right_hind_leg","left_middle_front_leg",
        "body0","body1","left_hind_leg","right_middle_hind_leg","right_middle_front_leg","left_middle_hind_leg","left_front_leg"};
    std::array<rg::Part,11> parts{};
    auto java=rg::loadJavaSpider(parts).value();
    for(size_t i=0;i<10;++i) {
        auto const& a=model.rig().joints[i];
        auto const& j=java.joints[i];
        assert(model.role(a.parent)==javaNames[j.parent] && model.role(a.child)==javaNames[j.child]);
        assert(a.stopCollision==j.stopCollision);
    }
    assert(model.role(0)=="left_front_leg" && model.role(7)=="right_hind_leg");
    f.raw.front().role="leg8";
    assert(!roles::map("spider",f.raw));
}
static void fallback() {
    Fixture f;
    for(auto n:{"head","body","right_arm","left_arm","right_leg","left_leg"}) f.part(n);
    assert(!roles::map("other:zombie",f.raw));
    assert(!roles::map("minecraft:unknown",f.raw));
    assert(!roles::map("minecraft:creeper",f.raw));
    assert(!roles::map("minecraft:spider",f.raw));
    assert(roles::map(roles::Family::Humanoid,f.raw));
    f.part("cape");
    assert(!roles::map("player",f.raw));
    f.raw.pop_back();
    f.raw.back().faces={};
    mesh::Mesh model;
    auto b=roles::map("husk",f.raw);
    assert(b && !b->bind(model));
    f.raw.pop_back();
    assert(!roles::map("husk",f.raw));
}
static void undeadLayers() {
    Fixture f;
    for(auto name:{"body","head","leftarm","leftleg","rightarm","rightleg","hat","head","hat"})f.part(name);
    UaPresentationV1 ua{0,UA_ENTITY|UA_EMISSIVE,UA_MOTION_VANILLA,220000};
    rg::undead::Layers merged;
    assert(merged.collect(ua,f.raw) && merged.sources.size()==7);
    auto binding=roles::map(roles::Family::Humanoid,merged.sources);
    mesh::Mesh model;
    assert(binding && binding->bind(model) && model.rig().bodies.size()==6);
    rg::Dynamics d;
    assert(d.initialize(model.rig(),model.seeds()));
    unsigned mask=0;
    assert(model.draw(d,1.,[&](mesh::Triangle const& t){mask|=1u<<t.texture;}));
    assert(mask==511 && model.triangleCount()==108);
    for(auto joint:{"elbow","elbow2","knee","knee2"})f.part(joint);
    assert(!rg::undead::Layers{}.collect(ua,f.raw));
    ua.motion=UA_MOTION_BUNDLED;
    assert(rg::undead::Layers{}.collect(ua,f.raw));
    f.raw[7].pivot.x=1.;
    assert(!rg::undead::Layers{}.collect(ua,f.raw));
    ua.motion=UA_MOTION_EXTERNAL;
    assert(!rg::undead::supported(ua));
}
int main() {
    undeadLayers();
    humanoid();quadrupeds();spider();fallback();
    std::puts("ragdoll roles passed: dev.69 shapes, shuffled spider, overlays, ambiguous and unknown inputs");
}
