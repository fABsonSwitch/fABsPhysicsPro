// A small rig driven in the order of the 26.60 client's animator: once per
// frame every bone's transform is reset from its rest transform, then
// animated, then composed down the parents. Two players share one geometry.
#include "WearableMask.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>
namespace m=physics_pro::wearables::masking;
static int failures=0;
#define CHECK(x) do {if(!(x)) {++failures;std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
struct Bone {
    std::string name;int parent;glm::vec3 pivot;
    glm::vec3 angle{},scale{1},restAngle{},restScale{1};
    glm::mat4 matrix{1};
};
struct Player {std::vector<Bone> bones;int lastFrame=-1;};
static std::vector<Bone> const geometry{ // shared, must never change
    {"root",-1,{0,0,0}},{"body",0,{0,24,0}},{"rightLeg",0,{-1.9f,12,0}},{"leftLeg",0,{1.9f,12,0}},
    {"rightPants",2,{-1.9f,12,0}},{"leftPants",3,{1.9f,12,0}},{"rightShin",2,{-1.9f,6,0}},{"rightArm",1,{-5,22,0}},{"addonToe",6,{-1.9f,1,-2}}};
static void animate(Player& p,int frame,float swing,float extra=1) {
    if(p.lastFrame!=frame) {
        p.lastFrame=frame;
        for(auto& b:p.bones) {b.angle=b.restAngle;b.scale=b.restScale;}
        for(auto& b:p.bones) {
            if(b.name=="rightLeg")b.angle.x+=swing;
            if(b.name=="leftLeg")b.angle.x-=swing;
            if(b.name=="rightLeg")b.scale*=extra;
        }
    }
    for(auto& b:p.bones) {
        // Vertices are given relative to the bone's own pivot.
        glm::vec3 const above=b.parent<0?glm::vec3(0):p.bones[size_t(b.parent)].pivot;
        glm::mat4 local=glm::translate(glm::mat4(1),b.pivot-above);
        local=glm::scale(glm::rotate(local,b.angle.x,glm::vec3(1,0,0)),b.scale);
        b.matrix=b.parent<0?local:p.bones[size_t(b.parent)].matrix*local;
    }
}
static float length(Bone const& b) { // a 12 pixel limb below the pivot
    auto at=[&](float y){return glm::vec3(b.matrix*glm::vec4(0,y,0,1));};
    return glm::length(at(0)-at(-12));
}
struct Edit {size_t index;m::RestScale rest;int root=-1;};
static bool rightLeg(std::string const& raw) {auto n=m::part(raw);return n=="right_leg" || n=="right_pants";}
static std::vector<Edit> hide(Player& p) {
    std::vector<Edit> out,below;
    for(int i=0,n=int(p.bones.size());i<n;++i) {
        int const root=m::hiddenRoot(i,n,[&](int j){return p.bones[size_t(j)].parent;},
            [&](int j){return rightLeg(p.bones[size_t(j)].name);});
        if(root<0)continue;
        auto& b=p.bones[size_t(i)];
        Edit e{size_t(i),{},root==i?-1:root};
        if(root!=i)below.push_back(e);
        else if(e.rest.hide(b.restScale,b.scale))out.push_back(e);
    }
    out.insert(out.end(),below.begin(),below.end());
    return out;
}
static int restore(Player& p,std::vector<Edit> const& edits) {
    int fresh=0;
    for(auto e=edits.rbegin();e!=edits.rend();++e) {
        auto& b=p.bones[e->index];
        if(e->root>=0) {b.matrix=m::RestScale::follow(p.bones[size_t(e->root)].matrix,b.matrix);continue;}
        fresh+=!e->rest.restore(b.restScale,b.scale);
        b.matrix=m::RestScale::pin(b.matrix);
    }
    return fresh;
}
int main() {
    { // The former edit, on the live scale only, is lost in the reset.
        Player p{geometry};
        m::DrawScale old;
        CHECK(old.shrink(p.bones[2].scale));
        animate(p,1,.4f);
        std::printf("Former live edit: leg drawn %.4f px of 12, edit still there %d\n",length(p.bones[2]),old.restore(p.bones[2].scale));
        CHECK(length(p.bones[2])>11.99f);
    }
    Player wearer{geometry},other{geometry},plain{geometry};
    float hidden=0,arm=0,leg=0,pose=0;
    for(int frame=1;frame<=500;++frame) {
        float const swing=.7f*std::sin(frame*.21f),extra=frame%50?1.f:1.37f;
        animate(plain,frame,swing,extra);
        // Two draws in one frame: the second finds the animation already done.
        for(int pass=0;pass<2;++pass) {
            auto edits=hide(wearer);
            CHECK(edits.size()==4);
            animate(wearer,frame,swing,extra);animate(other,frame,swing,extra);
            for(size_t i:{size_t(2),size_t(4),size_t(6),size_t(8)})hidden=std::max(hidden,length(wearer.bones[i]));
            for(size_t i:{size_t(0),size_t(1),size_t(3),size_t(5),size_t(7)})CHECK(wearer.bones[i].matrix==plain.bones[i].matrix);
            for(size_t i=0;i<geometry.size();++i)CHECK(other.bones[i].matrix==plain.bones[i].matrix);
            CHECK(restore(wearer,edits)==0);
            // Attachments and the next frame see the ordinary pose again.
            for(size_t i:{size_t(2),size_t(4),size_t(6),size_t(8)})for(int j=0;j<4;++j)
                pose=std::max(pose,glm::length(wearer.bones[i].matrix[j]-plain.bones[i].matrix[j])*(j<3?12.f:1.f));
            for(size_t i=0;i<geometry.size();++i) {
                CHECK(wearer.bones[i].restScale==geometry[i].restScale);
                CHECK(wearer.bones[i].scale==plain.bones[i].scale);
            }
        }
        arm=length(wearer.bones[7]);leg=length(wearer.bones[3]);
    }
    std::printf("500 frames, 2 draws each: hidden leg %.5f px, other leg %.3f, arm %.3f, attachment pose error %.2g px\n",hidden,leg,arm,pose);
    CHECK(hidden<.005f && pose<2e-2f);
    // Disabled: the next frame is ordinary without further work.
    animate(wearer,501,.3f);animate(plain,501,.3f);
    for(size_t i=0;i<geometry.size();++i)CHECK(wearer.bones[i].matrix==plain.bones[i].matrix);
    { // Rig rebuilt from the geometry in the middle of a draw.
        Player p{geometry};
        auto edits=hide(p);
        p.bones=geometry;animate(p,1,.2f);
        CHECK(restore(p,edits)==1);
        for(size_t i=0;i<geometry.size();++i)CHECK(p.bones[i].restScale==geometry[i].restScale && p.bones[i].scale==geometry[i].scale);
    }
    { // Unusual rest scales survive exactly, unusable ones are left alone.
        glm::vec3 rest{.9375f,-1.1f,.3f},live=rest;auto const want=rest;
        m::RestScale e;CHECK(e.hide(rest,live) && e.restore(rest,live) && rest==want && live==want);
        glm::vec3 zero{0,1,1},one{1};m::RestScale z;CHECK(!z.hide(zero,one) && zero==glm::vec3(0,1,1) && one==glm::vec3(1));
        glm::vec3 nan{NAN,1,1};CHECK(!m::RestScale{}.hide(nan,one));
        // A nested draw finds the bone hidden already and must not shrink it twice.
        m::RestScale a,b;glm::vec3 r{1},l{1};CHECK(a.hide(r,l) && !b.hide(r,l) && a.restore(r,l) && r==glm::vec3(1));
    }
    {
        std::vector<std::pair<int,int>> rigs{{37,5},{13,2}};
        CHECK(m::findRig(rigs,13)->second==2);
        rigs.pop_back();
        CHECK(m::findRig(rigs,13)==rigs.end());
        m::RestScale edit;
        glm::vec3 rest{1},live{1};
        CHECK(edit.hide(rest,live));
        rest=glm::vec3(1);
        auto const changed=live;
        CHECK(!edit.restore(rest,live) && live==changed && rest==glm::vec3(1));
    }
    {
        std::vector<std::string> rig{"body","leftArm","rightArm","leftLeg","rightLeg","rightShin"};
        auto identity=[](auto const& s){return s;};
        auto posed=[](std::string const& s){return glm::vec3(s=="rightLeg"?-1.9f:1.9f,12.f,0.f);};
        CHECK(!m::playerRig(rig,identity,posed));
        rig.push_back("head");
        CHECK(!m::playerRig(rig,identity,[](auto const&){return glm::vec3{};}));
        CHECK(m::playerRig(rig,identity,posed)==1);
        rig.push_back("rightforearm");
        CHECK(m::playerRig(rig,identity,posed)==2);
        rig[4]="rightPants";
        CHECK(!m::playerRig(rig,identity,posed));
    }
    // Armour: head 1, chest 2, legs 4, feet 8.
    for(unsigned worn=0;worn<16;++worn)for(unsigned off=0;off<16;++off)
        CHECK(m::legHideable(worn,off)==(!((worn&4)&&!(off&4)) && !((worn&8)&&!(off&8))));
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
