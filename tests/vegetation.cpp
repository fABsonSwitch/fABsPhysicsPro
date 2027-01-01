#include "VegetationMesh.h"
#include <cassert>
#include <cstdio>
#include <set>
using namespace physics_pro::vegetation;
namespace pp=physics_pro;
using Quad=std::array<Vertex,4>;

static Quad crossed() {
    return {{{{0,1,0},{.2,.3},0xff332211u},{{1,1,1},{.4,.3},0xff332211u},
             {{1,0,1},{.4,.45},0xff332211u},{{0,0,0},{.2,.45},0xff332211u}}};
}
static bool close(Vec a,Vec b) {return (a-b).sq()<1.e-12;}
static void geometry() {
    auto q=crossed();
    auto a=capture(q);
    assert(a && a->quads.size()==1 && close(a->center,{.5,.5,.5}));
    auto const& s=a->quads[0];
    assert(close(s.right,Vec{1,0,1}.unit()) && close(s.up,{0,1,0}));
    assert(close(s.color,{17./255.,34./255.,51./255.}) && s.lo.u==.2 && s.hi.v==.45);
    for(int r=0;r<4;++r) {
        std::rotate(q.begin(),q.begin()+1,q.end());
        auto rotated=capture(q);
        assert(rotated && same(*rotated,*a));
    }
    std::reverse(q.begin(),q.end());
    assert(same(*capture(q),*a));
    std::swap(q[0].uv,q[1].uv);std::swap(q[2].uv,q[3].uv);
    auto flipped=capture(q);
    assert(flipped && !same(*flipped,*a) && close(flipped->quads[0].right,s.right*(-1.)));
    auto invalid=q;
    invalid[0].uv.u=NAN;
    assert(!capture(invalid));
    invalid=q;invalid[2].uv=invalid[0].uv;
    assert(!capture(invalid));
    invalid=q;invalid[1].p.x+=.04;
    assert(!capture(invalid));
    invalid=q;invalid[3].p.y=-26;
    assert(!capture(invalid));
    std::vector<Vertex> mixed(q.begin(),q.end());
    mixed.insert(mixed.end(),invalid.begin(),invalid.end());
    assert(!capture(mixed) && !capture(std::span{q}.first(3)) && !capture({}));
    mixed.assign((maxFaces+1)*4,q[0]);
    assert(!capture(mixed));
}
static void permissions() {
    std::set<std::pair<int,int>> seen;
    for(unsigned i=0;i<145*145;++i) {
        auto o=offset(i);
        assert(std::abs(o.first)<=72 && std::abs(o.second)<=72 && seen.insert(o).second);
    }
    assert(seen.size()==145*145);
    Receipt receipt;
    assert(!receipt.ready(1,true,0,1));
    receipt.sent=1;
    assert(!receipt.ready(2,true,0,1) && receipt.ready(2,true,1,1));
    assert(receipt.ready(5,true,0,0) && !receipt.ready(6,true,0,0));
    receipt.sent=6;
    assert(receipt.ready(7,true,6,1) && !receipt.ready(8,true,6,-1));
    assert(!receipt.ready(9,true,6,1));
    receipt.sent=9;
    assert(!receipt.ready(10,false,9,1));
    Slot slot(456);
    assert(!slot.read() && !slot.permit({}));
    assert(!slot.observe(456,capture(crossed())));
    auto first=slot.read();
    assert(first && !slot.observe(456,capture(crossed())));
    assert(slot.permit(first) && !slot.permit(first));
    assert(slot.observe(456,capture(crossed())));
    auto changed=crossed();
    changed[1].color=0xffffffffu;
    assert(!slot.observe(456,capture(changed)));
    assert(!slot.permit(first) && !slot.observe(456,capture(changed)));
    auto current=slot.read();
    assert(current && current!=first && slot.permit(current));
    assert(slot.permit({}) && !slot.observe(456,capture(changed)));
    assert(slot.permit(current) && slot.retire());
    assert(!slot.permit(current) && !slot.read() && !slot.observe(456,capture(changed)));
    Slot replaced(456);
    assert(!replaced.observe(456,capture(changed)) && replaced.permit(replaced.read()));
    assert(!replaced.observe(23,capture(changed)) && replaced.rejected() && !replaced.read());
    Slot bad(1);
    assert(!bad.observe(1,{}) && bad.rejected() && !bad.observe(1,capture(changed)));
}
static void discovery() {
    Discovery scan;
    std::set<Key> nearCells,lower,upper;
    for(unsigned tick=0;tick<73;++tick) {
        unsigned probes=0;
        for(unsigned n=0;n<64;++n) {
            auto p=scan.next(n,81,64,-64,320);
            probes+=Discovery::band;
            if(n<24) {
                assert(p.y==0);
                if(tick<13) nearCells.insert(key(p));
            } else if(n<32) {
                assert(std::abs(p.x)<=8 && std::abs(p.z)<=8);
                assert(p.y==(n<28?-25:25));
                (p.y<0?lower:upper).insert(key(p));
            } else if(n<40) {
                assert(std::max(std::abs(p.x),std::abs(p.z))>8);
                assert(p.y==(n<36?-25:25));
            } else assert(p.y==0);
        }
        assert(probes==1600 && probes<=1800);
    }
    assert(nearCells.size()==289 && lower.size()==289 && upper.size()==289);
    assert(lower.contains({-8,-25,8}) && upper.contains({8,25,-8}));
    // Within the default range, include a kelp bed below the player and
    // short vines over a ravine even when neither reaches eye height.
    Discovery wide;
    std::set<Key> covered;
    for(unsigned tick=0;tick<(81*81-17*17)/4;++tick) {
        for(unsigned n=32;n<40;++n) {
            auto p=wide.next(n,81,64,-64,320);
            assert(covered.insert(key(p)).second);
        }
    }
    assert(covered.size()==2*(81*81-17*17));
    assert(covered.contains({12,-25,-10}) && covered.contains({-14,25,11}));
    assert(scan.next(24,81,-62,-64,320).y==0 && scan.next(28,81,319,-64,320).y==0);
    for(unsigned i=48;i<64;++i) {
        auto p=scan.next(i,817,64,-64,320);
        assert(std::max(std::abs(p.x),std::abs(p.z))>72);
    }
    // A worker can publish a row after the last normal simulation pass.
    Slot delayed(456);
    unsigned attempts=0;
    auto bind=[&]{++attempts;return bool(delayed.read());};
    assert(!CaptureRetry::expired(60,bind) && attempts==0);
    assert(CaptureRetry::expired(61,bind) && attempts==1);
    delayed.observe(456,capture(crossed()));
    assert(!CaptureRetry::expired(61,bind) && attempts==2);
    assert(!delayed.conceals(456)); // still requires a confirmed draw
    // Staggered plants in one section share the same two retry windows.
    for(uint64_t first=0;first<20;++first) {
        CaptureRetry retry;
        unsigned requests=0;
        for(uint64_t i=0;i<=60;++i) if(retry.probe(first+i,i)) {
            assert((first+i)%20==0 && i>=12 && i<52);
            ++requests;
        }
        assert(requests==2 && retry.cooldown(true)==20);
        assert(!retry.probe(100,20) && retry.cooldown(true)==220);
        retry={};
        assert(retry.cooldown(false)==220);
    }
}
static void draw() {
    auto mesh=std::make_shared<Mesh const>(*capture(crossed()));
    Sample sample{mesh,{{3,4,5},{}},{{4,5,6},pp::hardware::rotation(pp::hardware::Axis::Y,std::numbers::pi/2.)},
                  .5,.8,13,5};
    pp::debris::particles::Build target;
    assert(append(target,sample,.5) && target.faces.size()==1);
    auto const& face=target.faces.front();
    assert(close(face.center,{3.5,4.5,5.5}) && close(face.right,{1,0,0}));
    assert(face.halfHeight==.25 && face.alpha==.8 && face.sky==13 && face.blockLight==5);
    assert(!append(target,sample,NAN) && target.faces.size()==1);
    sample.before.position.x=NAN;
    assert(!append(target,sample,0.) && target.faces.size()==1);
    sample.before.position={};
    target.faces.resize(pp::debris::particles::faceCap);
    assert(!append(target,sample,1.));
}
struct Scene {
    pp::vines::Wind wind(Vec) const {return {{1,0,0},.12f};}
    template<class Emit> bool visit(pp::vines::Box,Emit) const {return true;}
};
static void custom() {
    auto edited=pp::dynamic_blocks::defaults();
    auto custom=pp::dynamic_blocks::newRule(pp::dynamic_blocks::Type::Vine);
    custom.id="my_pack:stalk";
    custom.partner="my_pack:tip";
    custom.bottomFixed=true;custom.noGravity=true;
    edited.put(custom);
    pp::dynamic_blocks::Catalog config;
    config.apply(edited);
    auto const* rule=config.findBedrock("my_pack:stalk");
    assert(rule && config.canLink(rule->id,"my_pack:tip") && !config.findBedrock("other:tip"));
    pp::dynamic_blocks::VineBinding binding(*rule);
    auto mesh=std::make_shared<Mesh const>(*capture(crossed()));
    auto base=binding.segment({-4,64,-7},mesh->center,mesh->size,0);
    auto top=binding.segment({-4,65,-7},mesh->center,mesh->size,1);
    pp::vines::Chain chain;
    assert(chain.initialize(std::array{base,top},binding.rules));
    Scene scene;
    assert(chain.advance(.05,scene).steps==2);
    assert(chain.pose(1)->position.x>-3.5 && chain.block(0)->model==0);
    pp::debris::particles::Build draw;
    for(size_t i=0;i<2;++i) assert(append(draw,{mesh,*chain.pose(i,0.),*chain.pose(i)},1.));
    assert(draw.faces.size()==2 && close(draw.faces.back().center,chain.pose(1)->position));
    assert((section(base.cell)==Key{-1,4,-1}));
    edited.global.enabled=false;
    config.apply(edited);
    assert(!config.findBedrock(custom.id));
}
struct Swing {
    int visits{};
    template<class Emit> bool visit(pp::vines::Box,Emit emit) {
        ++visits;
        emit(pp::vines::MovingBox{{{-.5,.25,0},{.24,.75,1}},{2,0,0}});
        return true;
    }
};
static void suspended() {
    auto draft=pp::dynamic_blocks::defaults();
    pp::dynamic_blocks::Catalog config;
    config.apply(draft);
    pp::hardware::State vertical{true},hanging{false,true};
    for(auto id:{"minecraft:chain","iron_chain","minecraft:waxed_exposed_copper_chain","weathered_copper_chain"}) {
        assert(fixture(id)==Fixture::Chain);
        assert(!config.findBedrock(id,-1,hanging));
        auto const* found=config.findBedrock(id,-1,vertical);
        assert(found && found->id=="minecraft:iron_chain" && found->partner=="minecraft:lantern");
    }
    for(auto id:{"minecraft:lantern","soul_lantern","minecraft:oxidized_copper_lantern","waxed_copper_lantern"}) {
        assert(fixture(id)==Fixture::Lantern);
        assert(!config.findBedrock(id,-1,vertical));
        auto const* found=config.findBedrock(id,-1,hanging);
        assert(found && found->id=="minecraft:lantern" && found->partner=="minecraft:iron_chain");
    }
    for(auto id:{"pack:chain","sea_lantern","custom:lantern","jack_o_lantern","oak_hanging_sign"})
        assert(fixture(id)==Fixture::None);
    assert(blockLight(2,10)==10 && blockLight(14,10)==14 && blockLight(14,255)==15);
    auto const* lamp=config.findBedrock("soul_lantern",-1,hanging);
    auto const* top=config.findBedrock("chain",-1,vertical);
    assert(config.canLink(lamp->id,top->id) && config.canLink(top->id,lamp->id));
    pp::dynamic_blocks::VineBinding binding(*lamp);
    assert(binding.rules.stiffness==60 && binding.rules.damping==40 && binding.rules.sideConnection);
    assert(close(binding.rules.hitboxScale,{1.5,1,1.5}) && !binding.rules.bottomFixed && !binding.rules.noGravity);
    pp::vines::Chain live,fallen;
    auto lantern=binding.segment({0,0,0},{.5,.5,.5},{.375,.625,.375},0);
    auto middle=binding.segment({0,1,0},{.5,.5,.5},{.2,1,.2},1);
    auto hook=binding.segment({0,2,0},{.5,.5,.5},{.2,1,.2},2);
    assert(live.initialize(std::array{lantern,middle,hook},binding.rules));
    assert(live.block(0)->model==2 && live.block(2)->model==0);
    Swing swing;
    assert(live.advance(.025,swing).contacts>0 && swing.visits==2);
    assert(live.pose(2)->position.x>.5 && (*live.worldPoint(0,{.5,1,.5})-Vec{.5,3,.5}).sq()<.0004);
    Slot lampSlot(25,Fixture::Lantern,10);
    assert(!lampSlot.observe(25,capture(crossed())));
    auto mesh=lampSlot.read();
    pp::debris::particles::Build batch;
    Sample sample{mesh,*live.pose(2,0),*live.pose(2),1,1,0,blockLight(0,lampSlot.emission)};
    assert(append(batch,sample,1) && batch.faces[0].blockLight==10);
    assert(lampSlot.permit(mesh) && lampSlot.observe(25,capture(crossed())));
    assert(!lampSlot.observe(26,capture(crossed())) && lampSlot.rejected());
    assert(live.detach(middle.cell,fallen,{.5f}));
    assert(live.size()==1 && fallen.size()==2 && fallen.recheck(1) && fallen.block(1)->model==0);
    assert(draft.erase("minecraft:iron_chain"));
    config.apply(draft);
    assert(!config.findBedrock("lantern",-1,hanging) && !config.findBedrock("chain",-1,vertical));
}
int main() {
    auto draft=pp::dynamic_blocks::defaults();
    includeFoliage(draft);
    auto const n=draft.rows.size();
    includeFoliage(draft);
    assert(draft.rows.size()==n && draft.global.maxLoadedDynamicBlocks==20);
    pp::dynamic_blocks::Catalog table;
    table.apply(draft);
    for(auto id:{"short_grass","poppy","fern","reeds","rose_bush","kelp"})
        assert(table.findBedrock(id) && table.findBedrock(id)->bottomFixed);
    assert(table.findBedrock("seagrass",0) && table.findBedrock("seagrass",2)->linked);
    assert(!table.findBedrock("grass_block") && !table.findBedrock("demo:oak_leaves"));
    auto leaf=table.findBedrock("oak_leaves");
    assert(leaf && canopy(leaf->id) && !leaf->bottomFixed && !linkedBreak(leaf));
    assert(!canopy("demo:oak_leaves") && !canopy("minecraft:leaf_litter"));
    draft.rows.clear();
    includeFoliage(draft);
    assert(draft.rows.empty());
    pp::dynamic_blocks::Rule setting;
    assert(!linkedBreak(nullptr) && linkedBreak(&setting));
    setting.linked=false;
    assert(!linkedBreak(&setting));
    setting.linked=true;
    setting.type=pp::dynamic_blocks::Type::Door;
    assert(!linkedBreak(&setting));
    Slot door(4,Fixture::None,0,5);
    Slot plant(4);
    auto shared=std::make_shared<Mesh const>(*capture(crossed()));
    assert(!door.seed(4,shared) && !plant.seed(3,shared));
    assert(plant.seed(4,shared) && plant.read()==shared && !plant.conceals(4));
    assert(plant.permit(shared) && plant.conceals(4));
    assert(!plant.seed(4,shared) && plant.retire() && !plant.seed(4,shared));
    assert(!door.covers(5) && door.accepts(5) && !door.accepts(6));
    assert(!door.observe(4,capture(crossed())));
    assert(door.permit(door.read()) && door.covers(5) && door.covers(4) && !door.covers(6));
    assert(door.retire() && !door.covers(4) && !door.covers(5));
    geometry();permissions();discovery();draw();custom();suspended();
    std::puts("Vegetation capture, fallback, custom columns, chains and hanging lanterns passed");
}
