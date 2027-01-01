#include "client/WearableMask.h"
#include <cassert>
#include <cstdio>

namespace m=physics_pro::wearables::masking;
namespace a=physics_pro::cloth::assignments;
static void poseOwnership() {
    // A previously evaluated combat variant can retain a valid hip span
    // when the renderer has switched back to the visible skin (QA382).
    struct Bone {std::string_view name;glm::vec3 position;};
    using Rig=std::vector<Bone>;
    Rig skin={{"head",{}},{"body",{}},{"leftArm",{}},{"rightArm",{}},
            {"rightLeg",{-2.f,12.f,0.f}},{"leftLeg",{2.f,12.f,0.f}}};
    Rig split=skin;
    split.push_back({"rightForearm",{}});
    skin.resize(17);split.resize(75);
    auto classify=[](auto const& rig) {return m::playerRig(rig,
        [](auto const& b){return b.name;},[](auto const& b){return b.position;});};
    assert(classify(skin)==1 && classify(split)==2);
    for(int visible:{52,84,85}) {
        for(int alternate:{52,84,85})if(visible!=alternate) {
            assert(m::drawPriority(true,false,false)>m::drawPriority(false,true,true));
            assert(m::drawPriority(false,true,false)>m::drawPriority(false,false,true));
            auto rank=[&](int key){return m::drawPriority(key==visible,key==alternate,key==52);};
            assert(rank(visible)>rank(alternate));
        }
    }
    assert(!m::drawPriority(false,false,false));
    assert(m::anchor(a::playerPart("rightarm"))==2);
    assert(m::anchor(a::playerPart("rightLeg"))==4);
    assert(m::anchor("head")==0 && m::anchor("rightForearm")==6);
    assert(m::recentDraw(true,310,311,8420,8421));
    assert(!m::recentDraw(false,310,311,8420,8421));
    assert(!m::recentDraw(true,310,312,8420,8421));
    assert(!m::recentDraw(true,310,309,8420,8421));
    assert(!m::recentDraw(true,310,310,8430,8421));
    int calls=0;
    auto q=[&](uint32_t slot,uint64_t actor,int32_t tick){
        ++calls;
        return uint32_t(slot==2 && actor==52 && tick==7784);
    };
    assert(!m::hideDraw(false,1,2,52,7784,q));
    assert(m::hideDraw(true,0,2,52,7784,q));
    assert(!m::hideDraw(true,2,2,52,7784,q));
    assert(!calls);
    assert(m::hideDraw(true,1,2,52,7784,q));
    assert(!m::hideDraw(true,1,1,52,7784,q));
    assert(!m::hideDraw(true,1,2,52,7785,q));
    assert(!m::hideDraw(true,1,2,53,7784,q));
    assert(calls==4);
    std::puts("Visible 17/75 selection, stale frames and local camera masks passed.");
}
static void crowdedWorld() {
    using physics_pro::cloth::Route;
    for(auto route:{Route::Stock,Route::AssignedBack,Route::AssignedElytra,Route::StaticCape,Route::DynamicCape}){
        a::Plan plan;
        plan.cape=route;
        for(size_t i=0;i<m::layerLimit;++i)plan.layers.push_back({"body","scarf",true});
        m::includeSkinCape(plan);
        bool const cape=route==Route::StaticCape || route==Route::DynamicCape;
        assert(plan.layers.size()==m::layerLimit+size_t(cape));
        assert(plan.layers.front().name.empty()==cape);
        if(cape)assert(plan.layers.front().dynamic==(route==Route::DynamicCape));
    }
    // Reorder a full server roster with 32 possible local positions. Verify
    // no player gets two updates and an empty local outfit consumes no slot.
    std::array<int,32> roster{};
    for(int i=0;i<32;++i)roster[i]=i;
    for(int index=-1;index<32;++index)for(int localLayers:{0,1,5,16,21}){
        int* local=index<0?nullptr:&roster[index];
        std::array<int,32> calls{},used{};
        size_t active=0;
        m::visitWearers(local,[&](int& player){
            ++calls[player];
            auto count=player==index?localLayers:1;
            for(int i=0;i<count && active<m::layerLimit;++i){
                ++used[player];++active;
            }
        },[&](auto&& visit){for(auto& player:roster)visit(player);});
        for(int c:calls)assert(c==1);
        assert(active==m::layerLimit);
        if(local)assert(used[index]==(std::min)(localLayers,int(m::layerLimit)));
    }
}
int main(){
    crowdedWorld();
    poseOwnership();
    using physics_pro::cloth::Route;
    assert(m::replacesCape(Route::AssignedBack));
    for(auto r:{Route::Stock,Route::DynamicCape,Route::StaticCape,Route::AssignedElytra})
        assert(!m::replacesCape(r));
    for(auto name:{"cape","Cape"})assert(m::capeBone(name) && m::part(name)=="cape");
    for(auto name:{"body","capeMount","leftWing","rightWing","elytra","jacket"})
        assert(!m::capeBone(name));
    a::Names hide{"right_leg","right_pants"};
    for(auto name:{"rightLeg","rightPants","rightShin","rightKnee","rightKneeFront","rightHip",
                   "rightLowerPants","rightKneePants","rightKneeFrontPants","rightHipPants",
                   "rightleg","rightpants","right_knee","rightshin","right_lower_pants"})
        assert(a::includesPart(hide,m::part(name)));
    for(auto name:{"leftLeg","leftPants","leftHip","rightArm","rightItem","rightSleeve","head","body"})
        assert(!a::includesPart(hide,m::part(name)));
    assert(a::playerPart("rightShin")!="right_leg");
    glm::mat4 saved{1.f};
    saved[3]={1.9f,12.f,0.f,1.f};
    for(int i=0;i<500;++i) {
        m::DrawScale draw;
        glm::vec3 original{1.f,.875f,-1.f},scale=original;
        assert(draw.shrink(scale));
        assert(draw.pin(saved,saved)==saved);
        float angle=i*.01f;
        glm::mat4 world{1.f};
        world[0]={std::cos(angle),0.f,-std::sin(angle),0.f};
        world[2]={std::sin(angle),0.f,std::cos(angle),0.f};
        world[3]={1.9f,12.f,.1f*i,1.f};
        auto rebuilt=world,shown=world;
        for(int j=0;j<3;++j){
            rebuilt[j]*=scale[j];
            shown[j]*=original[j];
        }
        assert(m::DrawScale::basis(rebuilt)<.001f);
        assert(draw.pin(saved,rebuilt)==shown);
        assert(draw.pin(saved,shown)==shown);
        auto child=rebuilt;
        for(int j=0;j<3;++j)child[j]*=m::DrawScale::factor;
        assert(draw.pin(saved,child)==saved);
        assert(draw.restore(scale) && scale==original);
        assert(!draw.restore(scale));
        saved=shown;
    }
    m::DrawScale draw;
    glm::vec3 zero{0.f},bad{NAN};
    assert(!draw.shrink(zero) && !draw.shrink(bad));
    glm::vec3 v{1.f};
    assert(draw.shrink(v));
    v=glm::vec3{.75f};
    assert(!draw.restore(v) && v==glm::vec3(.75f));
    std::puts("Player leg aliases and 500 animated pin recoveries passed.");
}
