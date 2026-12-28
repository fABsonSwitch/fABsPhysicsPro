#include "client/WearableMask.h"
#include <cassert>
#include <cstdio>

namespace m=physics_pro::wearables::masking;
namespace a=physics_pro::cloth::assignments;
int main(){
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
