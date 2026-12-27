// Wearable identity, visibility, armor overrides and sidedness. The small
// reference functions restate the v190b order: string UUID, then the local or
// remote player key, then type. They share no selection code with the port.
#include "ClothAssignments.h"
#include "MobDraw.h"
#include <cstdio>
#include <set>
#include <vector>

namespace a=physics_pro::cloth::assignments;
namespace c=physics_pro::cloth;
namespace d=physics_pro::debris;
namespace m=physics_pro::ragdoll::mesh;
using c::Route;
using c::Vec;
using Set=std::set<std::string>;

static int failures=0;
#define CHECK(x) do {if(!(x)) {if(++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
static Set set(a::Names const& names) {return {names.begin(),names.end()};}

struct Piece {char const *name,*part,*category;bool dynamic;Set hideArmor,hideParts;};
static std::vector<Piece> const pieces{
    {"cloak","body","Back",true,{"chest"},{"jacket"}},
    {"wings","body","Elytra",true,{"legs"},{"left_sleeve"}},
    {"hood","head","Head",true,{"head"},{"hat"}},
    {"boots","left_leg","Feet",true,{"feet","legs"},{"left_pants"}},
    {"vest","body","Body",false,{},{"jacket"}},
};
static a::Catalog catalog() {
    a::Catalog out;
    for(auto const& p:pieces)
        CHECK(out[p.name].read({{"category",p.category},{"parts",{p.part}},{"dynamic",p.dynamic},
            {"hideArmor",p.hideArmor},{"hideParts",p.hideParts}}));
    return out;
}

struct Expected {Route cape=Route::Stock;Set layers,hideArmor,hideParts;};
static Expected reference(unsigned outfit,c::Visibility const& v,bool near,Set const& worn) {
    Expected out;
    if(!v.enabled || v.invisible) return out;
    auto category=[&](std::string_view name) {
        for(size_t i=0;i<pieces.size();++i) if((outfit>>i&1) && pieces[i].category==name) return true;
        return false;
    };
    if(v.hasElytra) {
        if(!v.forceArmor && category("Elytra")) out.cape=Route::AssignedElytra;
    } else if(v.showCape) {
        // Any assigned Back piece owns the cape, even one hidden by armor.
        if(category("Back")) out.cape=Route::AssignedBack;
        else if(v.skinCape) out.cape=near?Route::DynamicCape:Route::StaticCape;
    }
    for(size_t i=0;i<pieces.size();++i) if(outfit>>i&1) {
        auto const& p=pieces[i];
        bool touches=false;
        for(auto const& slot:p.hideArmor) if(worn.contains(slot)) {
            touches=true;
            if(!v.forceArmor) out.hideArmor.insert(slot);
        }
        bool const elytra=std::string_view(p.category)=="Elytra";
        // Wings never contribute hidden model parts.
        if(!elytra && ((v.forceArmor && touches) || (std::string_view(p.part)=="body" && v.hasElytra))) continue;
        if(elytra && out.cape!=Route::AssignedElytra) continue;
        out.layers.insert(std::string(p.part)+"/"+p.name+(p.dynamic && near?"/moves":"/rigid"));
        if(!elytra) out.hideParts.insert(p.hideParts.begin(),p.hideParts.end());
    }
    return out;
}
static size_t outfits() {
    auto const rules=catalog();
    static constexpr char const* slots[]{"head","chest","legs","feet"};
    size_t cases=0;
    for(unsigned outfit=0;outfit<32;++outfit) {
        // An uninstalled piece must never claim a category or hide a layer.
        a::Json parts={{"body",{"not-installed"}}};
        for(size_t i=0;i<pieces.size();++i) if(outfit>>i&1) parts[pieces[i].part].push_back(pieces[i].name);
        a::Book book;
        CHECK(book.read({{"entityCustomizations",{{"physicsmod:player:Alex",parts}}}}));
        for(unsigned flags=0;flags<64;++flags) for(unsigned gear=0;gear<16;++gear) for(bool near:{true,false}) {
            c::Visibility view;
            view.enabled=!(flags&1);view.invisible=flags&2;view.showCape=!(flags&4);
            view.skinCape=flags&8;view.hasElytra=flags&16;view.forceArmor=flags&32;
            a::Names worn;
            for(unsigned i=0;i<4;++i) if(gear>>i&1) worn.emplace_back(slots[i]);
            auto const want=reference(outfit,view,near,set(worn));
            auto const got=book.plan({"","minecraft:player","Alex",false},rules,view,{},{0,0,near?48.:49.},worn);
            Set layers;
            for(auto const& l:got.layers) layers.insert(l.part+"/"+l.name+(l.dynamic?"/moves":"/rigid"));
            bool const same=got.cape==want.cape && layers==want.layers && layers.size()==got.layers.size() &&
                set(got.hideArmor)==want.hideArmor && set(got.hideParts)==want.hideParts;
            if(!same && failures<20) std::printf("outfit %u flags %u gear %u near %d\n",outfit,flags,gear,near);
            CHECK(same);
            ++cases;
        }
    }
    return cases;
}

static size_t identities() {
    static std::vector<std::string> const keys{"id-1","physicsmod:yourself","physicsmod:player:Alex","minecraft:player","minecraft:sheep"};
    struct Case {a::Actor actor;std::vector<int> order;};
    std::vector<Case> const people{
        {{"","minecraft:player","Alex",true},{1}},
        {{"id-1","minecraft:player","Alex",true},{0,1}},
        {{"","minecraft:player","Alex",false},{2,3}},
        {{"id-1","minecraft:player","Alex",false},{0,2,3}},
        {{"id-2","minecraft:player","Alex",false},{2,3}},
        {{"","minecraft:player","alex",false},{3}},
        {{"","minecraft:player","Alex ",false},{3}},
        {{"","minecraft:player","",false},{3}},
        {{"id-1","minecraft:player","Sam",false},{0,3}},
        {{"","minecraft:sheep","Alex",false},{4}},
        {{"id-1","minecraft:sheep","Alex",false},{0,4}},
        {{"","minecraft:cow","Alex",false},{}},
    };
    size_t cases=0;
    // Each key is absent, an explicit empty outfit, or has its own hood.
    for(unsigned state=0;state<243;++state) {
        int mode[5];
        a::Json entries=a::Json::object();
        for(unsigned i=0,n=state;i<5;++i,n/=3) {
            mode[i]=int(n%3);
            if(mode[i]) entries[keys[i]]=mode[i]==1?a::Json::object():a::Json{{"head",{keys[i]}}};
        }
        a::Book book;
        CHECK(book.read({{"entityCustomizations",entries}}));
        for(auto const& person:people) {
            int want=-1;
            for(int k:person.order) if(mode[k]) {want=k;break;}
            auto const* got=book.resolve(person.actor);
            if(want<0) CHECK(!got);
            else if(mode[want]==1) CHECK(got && got->empty());
            else CHECK(got && got->size()==1 && got->at("head")==a::Names{keys[want]});
            ++cases;
        }
    }
    // A mob may wear a piece, but never owns a cape or wings.
    auto const rules=catalog();
    a::Book mob;
    CHECK(mob.read({{"entityCustomizations",{{"minecraft:sheep",{{"body",{"cloak","wings"}}}}}}}));
    c::Visibility view;
    view.skinCape=true;
    auto plan=mob.plan({"","minecraft:sheep","",false},rules,view,{},{});
    CHECK(plan.cape==Route::Stock && plan.layers.size()==1 && plan.layers[0].name=="cloak");
    view.hasElytra=true;
    plan=mob.plan({"","minecraft:sheep","",false},rules,view,{},{});
    CHECK(plan.cape==Route::Stock && plan.layers.empty());
    return cases;
}

static Vec winding(m::Triangle const& t) {
    return (t.vertices[1].position-t.vertices[0].position).cross(t.vertices[2].position-t.vertices[0].position).unit();
}
static void append(std::vector<d::draw::Vertex>& out,m::Triangle const& t,bool lining) {
    for(int j:{0,lining?2:1,lining?1:2}) {
        auto const& v=t.vertices[j];
        out.push_back({v.position,v.normal*(lining?-1.:1.),{1,1,1},{v.u,v.v}});
    }
}
static void sides() {
    // One quad and one triangle face +Z. The rigid overlay is a lone triangle.
    auto const data=a::Json::parse(R"({"format":"fABsPhysicsPro/cloth-piece-v1","name":"panel",
        "rules":{"category":"Body","parts":["body"]},
        "cloth":{"nodes":[[0,0,0,0,0],[1,0,0,0,0],[1,1,0,1,1],[0,1,0,1,1],[2,0,0,0,0]],
            "faces":[[[0,0,0],[1,0.5,0],[2,0.5,1],[3,0,1]],[[1,0.5,0],[4,1,0],[2,0.5,1]]],"lines":[]},
        "player":{"nodes":[[0,0,0.5,1,1],[1,0,0.5,1,1],[0,1,0.5,1,1]],
            "faces":[[[0,0,0],[1,1,0],[2,0,1]]],"lines":[]}})");
    a::Wearable piece;
    CHECK(piece.read(data) && piece.cloth && piece.player);
    if(!piece.cloth || !piece.player) return;
    c::Simulation sim;
    CHECK(sim.initialize(piece.cloth,{}));
    std::vector<m::Triangle> moving,rigid,overlay;
    auto into=[](auto& out){return [&out](m::Triangle const& t,Vec,float){out.push_back(t);};};
    CHECK(sim.draw(1.,into(moving)) && c::drawStatic(*piece.cloth,{},into(rigid)) && c::drawStatic(*piece.player,{},into(overlay)));
    CHECK(moving.size()==3 && rigid.size()==3 && overlay.size()==1);
    // v190b draws all three without culling. These helpers supply one side,
    // so a culling renderer has to add the reversed copy itself.
    std::vector<d::draw::Vertex> front,back;
    for(auto const* mesh:std::initializer_list<std::vector<m::Triangle> const*>{&moving,&rigid,&overlay})
        for(auto const& t:*mesh) {
            CHECK((winding(t)-Vec{0,0,1}).sq()<1.e-12);
            append(front,t,false);
            append(back,t,true);
        }
    for(bool lining:{false,true}) {
        std::vector<d::particles::Build> chunks;
        CHECK(d::particles::mob::batches(chunks,lining?back:front,true) && chunks.size()==1);
        for(auto const& chunk:chunks) for(auto const& sprite:chunk.faces)
            CHECK((sprite.normal-Vec{0,0,lining?-1.:1.}).sq()<1.e-12);
    }
}

static void capacity() {
    // The importer allows 1,536 quads. A piece above 1,024 does not fit in one
    // submission with its lining, while each side fits on its own.
    for(int rows:{32,33,48}) {
        std::vector<c::Node> nodes;
        std::vector<c::Face> faces;
        for(int y=0;y<=rows;++y) for(int x=0;x<=32;++x) nodes.push_back({{x/32.,y/32.,0}});
        for(int y=0;y<rows;++y) for(int x=0;x<32;++x) {
            auto at=[&](int i,int j){return c::Corner{uint32_t(j*33+i),float(i)/32.f,float(j)/float(rows)};};
            faces.push_back({{at(x,y),at(x+1,y),at(x+1,y+1),at(x,y+1)},4});
        }
        c::Pattern grid;
        // Nodes, not faces, bound the largest regular grid.
        if(!grid.define(nodes,faces)) {CHECK(nodes.size()>1536);continue;}
        std::vector<d::draw::Vertex> front,back;
        CHECK(c::drawStatic(grid,{},[&](m::Triangle const& t,Vec,float){append(front,t,false);append(back,t,true);}));
        auto both=front;
        both.insert(both.end(),back.begin(),back.end());
        for(bool tagged:{true,false}) {
            std::vector<d::particles::Build> chunks;
            CHECK(d::particles::mob::batches(chunks,both,tagged)==(rows==32));
            CHECK(d::particles::mob::batches(chunks,front,tagged));
            CHECK(d::particles::mob::batches(chunks,back,tagged));
        }
    }
}

int main() {
    auto const plans=outfits(),people=identities();
    sides();
    capacity();
    if(failures) {std::printf("%d cloth visibility checks failed\n",failures);return 1;}
    std::printf("Cloth visibility passed: %zu outfit plans, %zu identity lookups, winding and lining capacity\n",plans,people);
}
