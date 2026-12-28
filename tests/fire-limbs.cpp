#include "husk-model.h"
#include <cstdio>
#include <map>
using namespace physics_pro;
static int failures=0;
#define CHECK(x) do {if(!(x)) {++failures;std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
struct Run {double rate[4]{};double width=0,peak=0;std::map<int,long> where;};
static Run run(flames::Body const& body) {
    smoke::Settings quiet;quiet.smokeMode="OFF";
    flames::Domain d;Run out;
    smoke::Source const s[]{{smoke::Kind::BurningActor,{0,70.95,0},{},42,{.3,.95,.3}}};
    uint32_t seen=0;long wide=0;
    for(int i=0;i<4000;++i) {
        d.tick({0,71,4},s,quiet,false,[](debris::Vec){return false;},{},std::span<flames::Body const>(&body,1));
        for(auto const& p:d.particles()) if(p.seed>seen && flames::flame(p.type)) {out.width+=p.width;++wide;}
        if(!d.particles().empty()) for(auto const& p:d.particles()) seen=std::max(seen,p.seed);
        out.peak=std::max(out.peak,double(d.particles().size()));
    }
    for(int k=0;k<4;++k) out.rate[k]=double(d.spawned[k])/4000.;
    out.width/=double(std::max(1l,wide));
    return out;
}
int main() {
    // Ordinary models keep one entry per cube, also with a hat, a fleece or thin parts.
    for(bool hat:{false,true}) {
        auto const cubes=husk::plain(hat);auto const plan=flames::limbs(cubes);
        CHECK(plan.half.size()==cubes.size());
        for(size_t i=0;i<cubes.size();++i) CHECK(plan.limb[i]==int(i) && plan.half[i]==cubes[i].half());
    }
    std::vector<flames::Rest> nested;
    for(int i=0;i<40;++i) nested.push_back(husk::cube(-4+.1*i,0,-4+.1*i,8-.2*i,8,8-.2*i));
    CHECK(flames::limbs(nested).half.size()==40);
    CHECK(flames::limbs({}).half.empty());

    auto const cubes=husk::jointed();
    CHECK(cubes.size()==58);
    CHECK(std::count_if(cubes.begin(),cubes.end(),[](auto const& b){return b.turned;})==35);
    auto visible=husk::jointed(false);
    std::reverse(visible.begin(),visible.end());
    CHECK(visible.size()==57 && flames::limbs(visible).half.size()==6);
    auto const plan=flames::limbs(cubes);
    flames::LimbPlans plans;
    CHECK(plans.lookup(cubes).limb==plan.limb);
    auto variant=cubes;
    for(auto& box:variant) box.turned=true;
    CHECK(plans.lookup(variant).half.size()==variant.size());
    CHECK(plans.lookup(cubes).half==plan.half);
    for(int i=0;i<8;++i) {
        variant[0].hi.x+=.1;
        CHECK(plans.lookup(variant).half==flames::limbs(variant).half);
    }
    CHECK(plans.lookup(cubes).limb==plan.limb);
    CHECK(plan.half.size()==7);                                 // torso, head, hat, two arms, two legs
    CHECK(flames::limbs(husk::jointed(false)).half.size()==6);
    CHECK(std::count(plan.limb.begin(),plan.limb.end(),-1)==46); // 40 slices, 2 elbows, 4 knee pieces
    CHECK(plan.limb[0]==plan.limb[1] && std::abs(plan.half[0]-12)<.01 && std::abs(plan.half[1]-12)<.01);
    for(size_t i=3;i<7;++i) CHECK(std::abs(plan.half[i]-10)<.02);
    auto turned=cubes;for(auto& c:turned) c.turned=true;
    CHECK(flames::limbs(turned).half.size()==58);                // unknown boxes stay separate
    std::vector<flames::Rest> stack(cubes.begin()+2,cubes.begin()+10);
    CHECK(flames::limbs(stack).half.size()==1);
    auto shuffled=cubes;std::reverse(shuffled.begin(),shuffled.end());
    CHECK(flames::limbs(shuffled).half.size()==7);

    for(double scale:{1.,.5}) {
        auto const want=run(husk::body(husk::plain(),true,scale));
        auto const old=run(husk::body(husk::jointed(false),false,scale));
        auto const now=run(husk::body(husk::jointed(false),true,scale));
        std::printf("scale %.1f short+long per tick: plain %.1f, jointed before %.1f, after %.1f; width %.2f %.2f %.2f; peak %.0f %.0f %.0f\n",
            scale,want.rate[0]+want.rate[1],old.rate[0]+old.rate[1],now.rate[0]+now.rate[1],
            want.width,old.width,now.width,want.peak,old.peak,now.peak);
        for(int k=0;k<4;++k) CHECK(std::abs(now.rate[k]-want.rate[k])<1.e-3 && old.rate[k]>5*want.rate[k]);
        CHECK(std::abs(now.width-want.width)<.02*want.width);
    }
    // A layout that does not match its parts falls back to separate cubes.
    auto broken=husk::body(husk::jointed(false),true);broken.limbs.push_back(1);
    CHECK(!broken.grouped() && run(broken).rate[0]>0);
    std::printf("fire limbs: %d failures\n",failures);
    return failures!=0;
}
