// Mappings entered under the Bedrock names of sugar cane, the oak door, the
// oak trapdoor and the older tall plants must reach the block.
#include "BlockEditor.h"
#include <cstdio>

using namespace physics_pro;
namespace db=dynamic_blocks;
static int failures=0;
#define CHECK(x) do {if(!(x)) {++failures;std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)

struct Name {char const* bedrock;db::Type type;int variant;char const* java;};
static Name const names[]{{"minecraft:reeds",db::Type::Vine,-1,"minecraft:sugar_cane"},
    {"minecraft:wooden_door",db::Type::Door,-1,"minecraft:oak_door"},
    {"minecraft:trapdoor",db::Type::Trapdoor,-1,"minecraft:oak_trapdoor"},
    {"minecraft:double_plant",db::Type::Vine,0,"minecraft:sunflower"},{"minecraft:double_plant",db::Type::Vine,1,"minecraft:lilac"},
    {"minecraft:double_plant",db::Type::Vine,2,"minecraft:tall_grass"},{"minecraft:double_plant",db::Type::Vine,3,"minecraft:large_fern"},
    {"minecraft:double_plant",db::Type::Vine,4,"minecraft:rose_bush"},{"minecraft:double_plant",db::Type::Vine,5,"minecraft:peony"}};
static db::Rule const* lookup(db::Catalog const& c,Name const& n,bool prefix=true) {
    return c.findBedrock(std::string_view(n.bedrock).substr(prefix?0:10),n.variant,{false,true,false,0});
}
// The same steps as the menu: new mapping, type, ID, values, apply, save, load.
static db::Draft entered(char const* id,db::Type type) {
    menu::BlockEditor editor;
    editor.open(db::defaults());
    editor.row=db::newRule(type);
    editor.loaded.clear();
    editor.row.id=id;
    editor.row.stiffness=1234;
    editor.row.damping=56;
    editor.row.scale={2,1,.5};
    editor.apply();
    CHECK(editor.dirty && editor.loaded==id);
    auto const files=db::config::toJava(db::config::document(editor.draft),nlohmann::json::object(),nlohmann::json::object());
    return db::config::parse(db::config::fromJava(files.client,files.blocks));
}
int main() {
    db::Catalog stock;
    stock.apply(db::defaults());
    for(auto const& n:names) {
        auto const* before=lookup(stock,n);
        CHECK(before && before->id==n.java);
        db::Catalog custom;
        custom.apply(entered(n.bedrock,n.type));
        for(bool prefix:{true,false}) {
            auto const* rule=lookup(custom,n,prefix);
            CHECK(rule && rule->id==n.bedrock && rule->stiffness==1234 && rule->damping==56 && rule->scale.x==2);
            if(prefix) std::printf("%-24s %2d  stock %-23s custom row %s\n",n.bedrock,n.variant,before?before->id.c_str():"-",
                rule && rule->stiffness==1234?"used":"ignored");
        }
        // Two segments of one plant still link to each other.
        if(n.type==db::Type::Vine) CHECK(custom.canLink(lookup(custom,n)->id,lookup(custom,n)->id));
        // The Java row, and its gravity setting, stay as they were.
        auto const* java=custom.find(n.java);
        CHECK(java && before && java->noGravity==before->noGravity && java->stiffness==before->stiffness);
        // A row of another type cannot take the stock mapping away.
        db::Catalog wrong;
        wrong.apply(entered(n.bedrock,n.type==db::Type::Vine?db::Type::Door:db::Type::Vine));
        CHECK(lookup(wrong,n) && lookup(wrong,n)->id==n.java);
        // Removing the Java row leaves the Bedrock row in charge.
        auto draft=entered(n.bedrock,n.type);
        CHECK(draft.erase(n.java));
        db::Catalog only;
        only.apply(draft);
        CHECK(lookup(only,n) && lookup(only,n)->id==n.bedrock);
        // The master switch still wins, and other packs keep their names.
        draft.global.enabled=false;
        only.apply(draft);
        CHECK(!lookup(only,n));
        CHECK(!custom.findBedrock("other:"+std::string(n.bedrock).substr(10),n.variant));
    }
    // A partner given by its Bedrock name.
    auto draft=db::defaults();
    auto tip=db::newRule(db::Type::Vine);
    tip.id="pack:tip";tip.partner="minecraft:reeds";tip.stiffness=777;
    draft.put(tip);
    db::Catalog linked;
    linked.apply(draft);
    auto const* cane=linked.findBedrock("minecraft:reeds");
    CHECK(cane && cane->stiffness==777 && linked.canLink("pack:tip",cane->id) && linked.canLink(cane->id,"pack:tip"));
    // Every other stock block resolves exactly as its Java name.
    size_t same=0;
    for(auto const& row:db::defaults().rows) {
        auto const* rule=stock.findBedrock(row.id,row.id=="minecraft:seagrass"?0:row.id=="minecraft:tall_seagrass"?1:-1,{true,true,false,0});
        same+=rule && (rule->id==row.id);
    }
    std::printf("%zu of %zu stock mappings found under their own name\n",same,db::defaults().rows.size());
    CHECK(!stock.findBedrock("minecraft:double_plant",-1) && !stock.findBedrock("minecraft:double_plant",6));
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
