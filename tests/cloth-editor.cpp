#undef NDEBUG
#include "ClothEditor.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
namespace e=physics_pro::cloth::editor;
namespace a=physics_pro::cloth::assignments;
using e::Json;
using e::Status;

static a::Catalog wardrobe() {
    a::Catalog out;
    auto add=[&](char const* name,char const* rules){assert(out[name].read(Json::parse(rules)));};
    add("hood",R"({"category":"Head","parts":["head"]})");
    add("crown",R"({"category":"Head","parts":["head","hat"]})");
    add("robe",R"({"category":"Body","parts":["body"],"breaks":["Back"]})");
    add("suit",R"({"category":"Body","parts":["body"],"breaks":["all"]})");
    add("cloak",R"({"category":"Back","parts":["body"]})");
    add("wings",R"({"category":"Elytra","parts":["body"]})");
    add("ribbon",R"({"category":"Ribbon"})");
    return out;
}
static char const* const file=R"({
 "version":"x","smooth":true,"range":48.5,"custom":{"keep":[1,null,"z"]},
 "entityCustomizations":{
  "minecraft:player":{"head":["hood","hood"],"empty":[]},
  "minecraft:sheep":{"head":["hood"]},
  "physicsmod:player:Alex":{},
  "physicsmod:yourself":{"head":["hood","missing"],"tail":["gone"]}
 }})";
static Json entry(e::Editor const& editor,char const* key) {
    auto const& maps=editor.document().at("entityCustomizations");
    return maps.contains(key)?maps.at(key):Json{};
}
static void consistent(e::Editor const& editor) {
    // The saved text reads back into the same book and the same editor.
    auto const again=Json::parse(editor.document().dump());
    assert(again==editor.document());
    a::Book book;
    assert(book.read(again) && book.json()==editor.book().json());
    e::Editor reopened;
    assert(reopened.open(again) && reopened.document()==again && !reopened.dirty());
}

// ConfigCloth.setCategory over plain sets, written from the Java order of
// operations: drop the category, add, drop both directions of conflict, tidy.
using Parts=std::map<std::string,std::set<std::string>>;
static void reference(std::map<std::string,Parts>& all,a::Catalog const& catalog,
                      std::string const& key,std::string const& category,std::string const& name) {
    if(all.contains(key)) for(auto& [part,names]:all[key]) std::erase_if(names,[&](auto const& n){
        auto it=catalog.find(n);
        return it!=catalog.end() && it->second.category==category;
    });
    if(!name.empty()) {
        auto const& added=catalog.at(name);
        all[key][added.parts.front()].insert(name);
        for(auto& [part,names]:all[key]) std::erase_if(names,[&](auto const& n){
            auto it=catalog.find(n);
            if(it==catalog.end() || n==name) return false;
            auto hits=[](a::Rules const& x,a::Rules const& y){return a::contains(x.breaks,y.category) || a::contains(x.breaks,"all");};
            return hits(added,it->second) || hits(it->second,added);
        });
    }
    for(auto& pair:all) std::erase_if(pair.second,[](auto const& p){return p.second.empty();});
    std::erase_if(all,[](auto const& p){return p.second.empty();});
}

int main() {
    auto const catalog=wardrobe();
    auto const original=Json::parse(file);
    e::Editor editor(catalog);
    assert(editor.open(original) && editor.document()==original && !editor.dirty());

    // Listing.
    assert((editor.identities()==e::Names{e::yourself,e::allPlayers,"physicsmod:player:Alex","minecraft:sheep"}));
    assert((e::Editor{}.identities()==e::Names{e::yourself,e::allPlayers}));
    assert((editor.categories()==e::Names{"Back","Body","Elytra","Head","Ribbon"}));
    auto heads=editor.list(e::yourself,{"Head",""});
    assert(heads.size()==2 && heads[0].name=="crown" && !heads[0].selected());
    assert(heads[1].name=="hood" && heads[1].assigned==e::Names{"head"});
    auto hats=editor.list(e::yourself,{"","hat"});
    assert(hats.size()==2 && hats[0].name=="crown" && hats[1].name=="ribbon" && hats[1].parts.empty());
    assert(editor.list("physicsmod:player:Nobody").size()==catalog.size());
    // An absent identity never shows the generic player selection.
    for(auto const& item:editor.list("physicsmod:player:Nobody")) assert(!item.selected());
    assert((editor.unknown(e::yourself)==std::vector<e::Assignment>{{"head","missing"},{"tail","gone"}}));

    // Repeating or refusing an edit leaves the document untouched.
    assert(editor.select(e::yourself,"hood").status==Status::Unchanged);
    assert(editor.clear(e::yourself,"Back").status==Status::Unchanged);
    assert(editor.clear("minecraft:pig","Head").status==Status::Unchanged);
    assert(editor.clearPart(e::yourself,"tail").status==Status::Unchanged);
    assert(editor.select("","hood").status==Status::BadIdentity);
    assert(editor.select(e::playerKey(""),"hood").status==Status::BadIdentity);
    assert(editor.select(std::string(257,'a'),"hood").status==Status::BadIdentity);
    assert(editor.select(e::playerKey("\xff"),"hood").status==Status::BadIdentity);
    assert(editor.select(e::yourself,"missing").status==Status::UnknownWearable);
    assert(editor.select(e::yourself,"").status==Status::UnknownWearable);
    assert(editor.select(e::yourself,"hood","body").status==Status::BadPart);
    assert(editor.select(e::yourself,"ribbon").status==Status::PartRequired);
    assert(editor.select(e::yourself,"ribbon","\xff").status==Status::BadPart);
    assert(editor.clear(e::yourself,"").status==Status::BadCategory);
    assert(editor.clearPart(e::yourself,"").status==Status::BadPart);
    assert(editor.clearPart(e::yourself,"head","missing").status==Status::UnknownWearable);
    assert(editor.document()==original && !editor.dirty());

    // Same category replaces across parts. Unknown names stay.
    auto result=editor.select(e::yourself,"crown","hat");
    assert(result.status==Status::Changed && (result.replaced==std::vector<e::Assignment>{{"head","hood"}}));
    assert(entry(editor,e::yourself)==Json::parse(R"({"hat":["crown"],"head":["missing"],"tail":["gone"]})"));
    result=editor.select(e::yourself,"crown"); // default part, a move is no replacement
    assert(result.status==Status::Changed && result.replaced.empty());
    assert(entry(editor,e::yourself)==Json::parse(R"({"head":["missing","crown"],"tail":["gone"]})"));
    // Conflicts apply in both directions, and only to this identity.
    assert(editor.select(e::yourself,"cloak").ok());
    result=editor.select(e::yourself,"robe");
    assert((result.replaced==std::vector<e::Assignment>{{"body","cloak"}}));
    result=editor.select(e::yourself,"cloak");
    assert((result.replaced==std::vector<e::Assignment>{{"body","robe"}}));
    assert(editor.select(e::yourself,"ribbon","left_arm").ok());
    result=editor.select(e::yourself,"suit");
    assert(result.replaced.size()==3);
    assert(entry(editor,e::yourself)==Json::parse(R"({"body":["suit"],"head":["missing"],"tail":["gone"]})"));
    result=editor.select(e::yourself,"wings");
    assert((result.replaced==std::vector<e::Assignment>{{"body","suit"}}));
    assert(editor.dirty());
    consistent(editor);

    // Every other part of the file is byte for byte the same data.
    auto rest=editor.document(),before=original;
    rest["entityCustomizations"].erase(e::yourself);
    before["entityCustomizations"].erase(e::yourself);
    assert(rest==before && rest.dump()==before.dump());

    // Clearing by part keeps other parts, other names and unknown models.
    assert(editor.select(e::yourself,"cloak").ok() && editor.select(e::yourself,"hood").ok());
    assert(editor.clearPart(e::yourself,"body","wings").ok());
    assert(entry(editor,e::yourself).at("body")==Json{"cloak"});
    assert(editor.clearPart(e::yourself,"body").ok() && editor.clearPart(e::yourself,"head").ok());
    assert(entry(editor,e::yourself)==Json::parse(R"({"head":["missing"],"tail":["gone"]})"));
    // Clearing the last wearable removes the identity, so it inherits again.
    assert(editor.clear("minecraft:sheep","Head").status==Status::Changed);
    assert(entry(editor,"minecraft:sheep").is_null());
    assert(editor.clear("physicsmod:player:Alex","Head").status==Status::Changed);
    assert(entry(editor,"physicsmod:player:Alex").is_null());
    consistent(editor);
    editor.saved();
    assert(!editor.dirty());

    // Own UUID handling when the menu closes.
    std::string const id="01234567-89ab-cdef-0123-456789abcdef";
    auto own=Json::parse(R"({"entityCustomizations":{"physicsmod:yourself":{"head":["hood"]}}})");
    own["entityCustomizations"][id]=Json::parse(R"({"body":["cloak","missing"]})");
    e::Editor self(catalog);
    assert(self.open(own));
    assert(self.select(e::allPlayers,"robe").ok());
    assert(self.finish(id).status==Status::Unchanged && entry(self,id.c_str())==own["entityCustomizations"][id]);
    a::Actor me{id,"minecraft:player","",true};
    assert(self.select(e::yourself,"suit").ok());
    assert(self.book().resolve(me)->at("body")[0]=="cloak"); // still the old UUID entry
    assert(self.finish("").status==Status::BadIdentity);
    assert(self.finish(id).status==Status::Changed);
    assert(entry(self,id.c_str())==entry(self,e::yourself) && self.book().resolve(me)->at("body")[0]=="suit");
    assert(self.finish(id).status==Status::Unchanged);
    assert(self.clear(e::yourself,"Body").ok() && self.finish(id).status==Status::Changed);
    assert(entry(self,id.c_str()).is_null() && !self.book().resolve(me));
    consistent(self);

    // New and settings-only files gain only what the edit needs.
    e::Editor fresh(catalog);
    assert(fresh.select(e::yourself,"hood").status==Status::Changed);
    assert(fresh.document()==Json::parse(R"({"version":"","entityCustomizations":{"physicsmod:yourself":{"head":["hood"]}}})"));
    auto const settings=Json::parse(R"({"smooth":true,"forceArmor":false})");
    assert(fresh.open(settings) && fresh.clear(e::yourself,"Head").status==Status::Unchanged && fresh.document()==settings);
    assert(fresh.select(e::yourself,"hood").ok() && fresh.document().at("smooth")==true && fresh.document().size()==3);
    // Unreadable data is refused, keeping the previous document.
    auto const held=fresh.document();
    for(auto const* bad:{"[]","null",R"({"entityCustomizations":[]})",R"({"entityCustomizations":null})",
                         R"({"entityCustomizations":{"a":{"head":[1]}}})",R"({"version":3})"})
        assert(!fresh.open(Json::parse(bad)));
    assert(fresh.document()==held && fresh.dirty());

    // Limits are refused whole. A full table still accepts edits in place.
    auto full=Json::parse(R"({"entityCustomizations":{}})");
    for(int i=0;i<4096;++i) full["entityCustomizations"]["mod:"+std::to_string(i)]["head"]={"hood"};
    e::Editor crowded(catalog);
    assert(crowded.open(full) && crowded.select("mod:new","hood").status==Status::LimitReached);
    assert(crowded.document()==full && !crowded.dirty());
    assert(crowded.clear("mod:new","Head").status==Status::Unchanged);
    assert(crowded.select("mod:7","crown").status==Status::Changed);
    auto packed=Json::parse(R"({"entityCustomizations":{"mod:a":{}}})");
    for(int i=0;i<128;++i) packed["entityCustomizations"]["mod:a"]["body"].push_back("missing"+std::to_string(i));
    assert(crowded.open(packed) && crowded.select("mod:a","cloak").status==Status::LimitReached);
    assert(crowded.document()==packed && crowded.select("mod:a","hood").status==Status::Changed);

    // A long fixed sequence agrees with the Java order of operations.
    e::Editor walk(catalog);
    std::map<std::string,Parts> expected;
    auto seed=Json::parse(R"({"entityCustomizations":{"physicsmod:yourself":{"head":["missing"]}}})");
    assert(walk.open(seed));
    expected[e::yourself]["head"]={"missing"};
    std::string const keys[]{e::yourself,e::allPlayers,"physicsmod:player:Alex"};
    std::string const names[]{"hood","crown","robe","suit","cloak","wings"};
    uint32_t state=1;
    auto next=[&](uint32_t n){state=state*1664525u+1013904223u;return (state>>16)%n;};
    for(int i=0;i<4000;++i) {
        auto const& key=keys[next(3)];
        auto const& name=names[next(6)];
        auto const& category=catalog.at(name).category;
        bool const take=next(4)!=0;
        assert((take?walk.select(key,name):walk.clear(key,category)).ok());
        reference(expected,catalog,key,category,take?name:"");
        std::map<std::string,Parts> actual;
        for(auto const& [k,parts]:walk.document().at("entityCustomizations").items())
            for(auto const& [part,list]:parts.items()) for(auto const& n:list) actual[k][part].insert(n.get<std::string>());
        assert(actual==expected);
    }
    consistent(walk);
    std::puts("Cloth editor passed");
}
