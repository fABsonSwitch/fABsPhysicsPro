#undef NDEBUG
#include "DynamicBlockCapture.h"
#include "VegetationMesh.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <random>
using namespace physics_pro;
using namespace physics_pro::dynamic_blocks;

struct Column {
    int id;
    std::optional<uint64_t> pack;
    double distance;
    bool live{};
};
static std::vector<int> choose(std::vector<Column>& all,CaptureLedger const& ledger,uint64_t tick) {
    std::vector<Column*> list;
    for(auto& c:all) list.push_back(&c);
    limitTrials(list,ledger,tick,[](Column const& c){return c.pack;},
                [](Column const& c){return c.live;},[](Column const& c){return c.distance;});
    std::vector<int> ids;
    for(auto const* c:list) ids.push_back(c->id);
    return ids;
}
using Ids=std::vector<int>;

static void names() {
    assert(packBlock("demo:plant"));
    for(auto id:{"minecraft:vine","vine","minecraft:lantern","iron_chain",""}) assert(!packBlock(id));
}
static void attempts() {
    CaptureLedger ledger;
    assert(ledger.ready(7,0) && !ledger.proven(7));
    assert(!ledger.missed(7,100));
    assert(!ledger.ready(7,100+CaptureLedger::firstDelay-1) && ledger.ready(7,100+CaptureLedger::firstDelay));
    // Neighbours that end during the delay are the same attempt.
    assert(!ledger.missed(7,101) && !ledger.missed(7,102) && ledger.ready(7,100+CaptureLedger::firstDelay));
    assert(ledger.ready(8,101));
    uint64_t tick=100+CaptureLedger::firstDelay,previous=CaptureLedger::firstDelay;
    unsigned reports=0;
    for(int i=0;i<80;++i) {
        reports+=ledger.missed(7,tick);
        uint64_t wait=0;
        while(!ledger.ready(7,tick+wait)) ++wait;
        assert(wait>=previous && wait<=CaptureLedger::longestDelay);
        previous=wait;tick+=wait;
    }
    assert(reports==1 && previous==CaptureLedger::longestDelay);
    assert(ledger.waiting()==1 && ledger.supported()==0);
    // A renderer that starts supplying faces is accepted at any later attempt.
    ledger.captured(7);
    assert(ledger.proven(7) && ledger.ready(7,tick) && !ledger.missed(7,tick) && ledger.ready(7,tick));
    assert(ledger.waiting()==0 && ledger.supported()==1);
}
static void trials() {
    CaptureLedger ledger;
    std::vector<Column> all{{1,5,1.},{2,{},9.},{3,5,.5},{4,6,4.},{5,{},2.}};
    assert((choose(all,ledger,0)==Ids{2,3,4,5}));
    // Moving closer to a neighbour must not restart the running trial.
    all[0].live=true;
    assert((choose(all,ledger,0)==Ids{1,2,4,5}));
    all[0].live=false;
    ledger.missed(5,10);
    assert((choose(all,ledger,11)==Ids{2,4,5}));
    assert((choose(all,ledger,10+CaptureLedger::firstDelay)==Ids{2,3,4,5}));
    ledger.captured(5);
    assert((choose(all,ledger,11)==Ids{1,2,3,4,5}));
    // Vanilla lists are never changed.
    std::vector<Column> vanilla{{1,{},3.},{2,{},1.},{3,{},2.}};
    assert((choose(vanilla,ledger,0)==Ids{1,2,3}));
}
static void singleSlot() {
    CaptureLedger ledger;
    auto pick=[&](std::optional<uint64_t> state) {
        return preferBlock(ledger.needsModel(state),.25,1,ledger.needsModel({}),4.,2);
    };
    assert(pick(5)); // a nearby eligible trial gets a chance even in a busy area
    ledger.missed(5,0);
    assert(pick(5)); // cooldown filtering is handled separately by limitTrials
    ledger.captured(5);
    assert(pick(5) && pick({}));
    assert(!preferBlock(false,10.,2,true,.1,1));
    assert(preferBlock(false,.1,2,true,.1,1)); // prefer a proven mesh on a tie
    assert(preferBlock(false,.5,1,false,.5,2)); // deterministic tie
    assert(!preferBlock(true,.5,2,true,.5,1));
}
static void breaks() {
    CaptureLedger ledger;
    assert(ledger.ownsBreak("minecraft:vine",1) && !ledger.ownsBreak("demo:plant",5));
    ledger.missed(5,0);
    assert(!ledger.ownsBreak("demo:plant",5));
    ledger.captured(5);
    assert(ledger.ownsBreak("demo:plant",5) && !ledger.ownsBreak("demo:plant",6));
    ledger.clear();
    assert(!ledger.ownsBreak("demo:plant",5) && ledger.ownsBreak("minecraft:vine",5));
    assert(ledger.ready(5,0) && ledger.waiting()==0);
    std::thread reader([&]{for(int i=0;i<20000;++i) (void)ledger.ownsBreak("demo:plant",uint64_t(i%300));});
    for(uint64_t i=0;i<300;++i) ledger.captured(i);
    reader.join();
    for(uint64_t i=0;i<300;++i) assert(ledger.ownsBreak("demo:plant",i));
}
// The packed path from the field logs: nothing is captured, or one call has
// empty classic channels. Neither may ever allow the terrain to be hidden.
static void hiding() {
    vegetation::Slot silent(5);
    assert(!silent.read() && !silent.permit(silent.read()) && !silent.rejected());
    vegetation::Slot packed(5);
    assert(!packed.observe(5,vegetation::capture({})));
    assert(packed.rejected() && !packed.read() && !packed.permit(packed.read()));
}
static void nearestBudget() {
    struct Site {int key,kind,parts;double distance;bool trial,loaded;};
    auto less=[](Site const& a,Site const& b){
        return preferBlock(a.trial,a.distance,a.key,b.trial,b.distance,b.key);
    };
    std::mt19937 rng(12817);
    unsigned cases=0;
    for(int size:{0,1,19,20,21,50,256,4096,5120})for(size_t limit:{0u,1u,5u,20u,64u,256u}){
        for(int mode=0;mode<6;++mode){
            // Kind zero is a plant column, one a door, two a sign.
            std::vector<Site> sites;
            for(int i=0;i<size;++i){
                int kind=mode==1?0:int(rng()%3);
                bool loaded=mode==0 || (mode!=2 && rng()%4!=0);
                sites.push_back({i,kind,mode==3?64:1+int(rng()%16),double(rng()%57),mode==4,loaded});
            }
            std::shuffle(sites.begin(),sites.end(),rng);
            auto oracle=sites;
            std::sort(oracle.begin(),oracle.end(),less);
            int remaining=512;
            Ids expected;
            for(auto const& site:oracle){
                if(expected.size()==limit)break;
                if(!site.loaded || (!site.kind && site.parts>remaining))continue;
                if(!site.kind)remaining-=site.parts;
                expected.push_back(site.key);
            }
            Ids picked,visited(size,0);
            int used=0;
            auto count=nearestEligible(sites,limit,less,[&](Site const& site){
                assert(++visited[site.key]==1);
                if(!site.loaded)return false;
                if(!site.kind){
                    if(used+site.parts>512)return false;
                    used+=site.parts;
                }
                picked.push_back(site.key);
                return true;
            });
            assert(expected==picked && picked.size()==count && count<=limit);
            ++cases;
        }
    }
    std::vector<int> list;
    for(int i=50;i>0;--i)list.push_back(i);
    Ids picks;
    nearestEligible(list,20,std::less<int>{},[&](int id){
        if(id==1 || id==4 || id==9)return false;
        picks.push_back(id);return true;
    });
    assert(picks.size()==20 && picks.front()==2 && picks.back()==23);
    std::printf("%u nearest-object comparisons passed, including mixed plant and hardware slots\n",cases+1);
}
int main() {
    nearestBudget();
    names();attempts();trials();singleSlot();breaks();hiding();
    std::puts("Pack block capture trials, budget, break ownership and fallback passed");
}
