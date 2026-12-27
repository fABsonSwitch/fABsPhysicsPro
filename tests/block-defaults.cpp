// Menu use must not change block gravity or opt a world into collapse.
// Every option is previewed, dropped and saved on its own against a synthetic
// config folder that holds distinctive gravity values and a collapse file.
#include "PhysicsMenuStore.h"
#include "QuickSetup.h"
#include "CollapseScope.h"
#include <chrono>
#include <cstdio>
#include <set>

using namespace physics_pro::menu;
namespace db=physics_pro::dynamic_blocks;
namespace debris=physics_pro::debris;
namespace quick=physics_pro::menu::quick;
using Bytes=std::map<std::string,std::string>;

static int failures=0;
#define CHECK(x) do {if(!(x)) {if(++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)

static constexpr char const* dynamicFile=db::config::nativeFile;
static constexpr char const* debrisFile="block-debris.json";
static constexpr char const* collapseFile="collapse.json";

struct Folder {
    fs::path path;
    Folder() {
        path=fs::temp_directory_path()/("block-defaults-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        if(!fs::create_directory(path)) throw std::runtime_error("temporary folder exists");
    }
    ~Folder() {std::error_code ec;fs::remove_all(path,ec);}
    void write(std::string const& name,std::string const& text) const {
        std::ofstream out(path/name,std::ios::binary);
        out<<text;
    }
    Bytes files() const {
        Bytes out;
        for(auto const& item:fs::directory_iterator(path)) {
            std::ifstream in(item.path(),std::ios::binary);
            out[item.path().filename().string()]={std::istreambuf_iterator<char>(in),{}};
        }
        return out;
    }
    void restore(Bytes const& wanted) const {
        for(auto const& [name,text]:files()) if(!wanted.contains(name)) fs::remove(path/name);
        for(auto const& [name,text]:wanted) write(name,text);
    }
};

// Each mapped ID with its gravity flag. A missing file means the preset.
static std::map<std::string,bool> plantGravity(Folder const& dir) {
    std::map<std::string,bool> out;
    for(auto const& row:db::config::profile(dir.path/dynamicFile).rows) out[row.id]=row.noGravity;
    return out;
}
static Json debrisGravity(Bytes const& files) {
    auto const client=Json::parse(files.at(debrisFile)).at("client");
    return {client.at("customizedGravities"),client.at("customizedBuoyancies")};
}
static double other(Control const& c,double value) {
    if(value!=c.high) return c.high;
    return c.low;
}
static bool optsIn(std::string const& text) {
    auto const data=Json::parse(text,nullptr,false);
    return !data.is_discarded() && debris::collapse::Scope::read(data).has_value();
}

static Bytes fixture(bool withMappings,std::string const& collapse) {
    std::map<std::string,Json> docs;
    for(auto const& option:options) {
        std::string const file=option.file;
        // These need their own formats or folders and hold no block settings.
        if(file=="mob-rules.json" || file=="item-depths.json" || file=="projectiles.json" ||
           file==clothFile || file==debrisFile || file==dynamicFile || effectFile(file)) continue;
        auto& data=docs[file];
        data["version"]=1;
        edit(data,option,option.control.initial);
    }
    auto blocks=debris::config::defaults();
    blocks["client"]["customizedGravities"][2]=-3.5;
    blocks["client"]["customizedBuoyancies"][2]=.75;
    docs[debrisFile]=blocks;
    if(withMappings) {
        auto draft=db::defaults();
        // Opposite of the preset, so a silent reset is visible.
        for(auto& row:draft.rows) if(row.type==db::Type::Vine) row.noGravity=!row.noGravity;
        db::Rule custom;
        custom.id="example:reed";
        custom.noGravity=true;
        draft.put(custom);
        docs[dynamicFile]=db::config::document(draft);
        // An older row without the flag must keep its implied value.
        for(auto& row:docs[dynamicFile][db::config::rowsKey])
            if(row["blockID"]=="minecraft:sugar_cane") row.erase("No gravity");
    }
    Bytes out;
    for(auto const& [name,data]:docs) out[name]=data.dump(2);
    if(!collapse.empty()) out[collapseFile]=collapse;
    return out;
}

struct Totals {size_t options=0,presets=0,rows=0;};
static void sweep(Folder const& dir,Bytes const& start,Totals& totals) {
    dir.restore(start);
    auto const mapped=plantGravity(dir);
    // Literal expectations, independent of the loader under test. The fixture
    // inverts the preset, and its sugar cane row has no flag at all.
    bool const custom=start.contains(dynamicFile);
    CHECK(mapped.size()==(custom?70u:69u));
    CHECK(mapped.at("minecraft:sugar_cane")==!custom && mapped.at("minecraft:twisting_vines")==!custom);
    CHECK(mapped.at("minecraft:vine")==custom && mapped.at("minecraft:kelp")==custom);
    CHECK(!mapped.at("minecraft:oak_door") && mapped.contains("example:reed")==custom);
    auto const falling=debrisGravity(start);
    auto report=[](std::string_view file,char const* why) {
        ++failures;
        std::printf("FAILED %.*s: %s\n",int(file.size()),file.data(),why);
    };
    // Allow only the named files to differ, then compare the meaning.
    auto kept=[&](std::set<std::string> const& allowed) {
        auto const now=dir.files();
        for(auto const& [name,text]:now) {
            auto const old=start.find(name);
            CHECK(allowed.contains(name) || (old!=start.end() && old->second==text));
            CHECK(name==collapseFile || !optsIn(text));
        }
        for(auto const& [name,text]:start) CHECK(now.contains(name));
        CHECK(now.contains(collapseFile)==start.contains(collapseFile));
        CHECK(plantGravity(dir)==mapped && debrisGravity(now)==falling);
    };

    // Open, look at every mapping, change fields without Apply, then close.
    Store store;
    store.open(dir.path,report);
    auto const n=store.editor.draft.rows.size();
    for(size_t i=0;i<n;++i) {
        store.editor.advance(i%2!=0);
        store.editor.row.noGravity=!store.editor.row.noGravity;
        store.editor.choose(db::Type::Door);
        if(i%3==0) store.editor.discard();
        ++totals.rows;
    }
    store.editor.row.id="example:absent";
    store.editor.load();
    store.editor.remove();
    CHECK(!store.editor.dirty && store.save(report)==0);
    kept({});

    for(size_t i=0;i<std::size(options);++i) {
        store.open(dir.path,report);
        auto& field=store.fields[i];
        if(!field.visible) continue;
        double const value=other(options[i].control,field.value);
        // Changed and set back before closing writes nothing.
        field.value=value;
        field.value=field.saved;
        CHECK(store.save(report)==0);
        field.value=value;
        CHECK(store.save(report)==1);
        kept({options[i].file});
        dir.restore(start);
        ++totals.options;
    }

    for(size_t card=0;card<quick::cards.size();++card) for(int64_t pick=1;pick<=quick::cards[card].last;++pick) {
        store.open(dir.path,report);
        quick::Draft draft;
        quick::Preview shown;
        CHECK(draft.choose(quick::Topic(card),pick));
        // A preset can be unavailable for this folder. It must still be inert.
        bool const available=draft.preview(store.fields,shown);
        draft.reset();
        CHECK(store.save(report)==0);
        kept({});
        if(!available) continue;
        CHECK(draft.choose(quick::Topic(card),pick) && draft.confirm(store.fields,[](size_t,double){}));
        store.save(report);
        std::set<std::string> touched;
        for(size_t i=0;i<shown.size();++i) if(shown[i]) touched.insert(options[i].file);
        kept(touched);
        dir.restore(start);
        ++totals.presets;
    }
}

// An applied mapping changes its own row only, never debris or collapse.
static void applied(Folder const& dir,Bytes const& start) {
    dir.restore(start);
    auto want=plantGravity(dir);
    auto report=[](std::string_view,char const* why) {++failures;std::printf("FAILED save: %s\n",why);};
    Store store;
    store.open(dir.path,report);
    store.editor.row.id="minecraft:kelp";
    store.editor.load();
    auto& row=store.editor.row;
    row.noGravity=!row.noGravity;
    want["minecraft:kelp"]=row.noGravity;
    store.editor.apply();
    CHECK(store.save(report)==1 && plantGravity(dir)==want);
    auto now=dir.files();
    now.erase(dynamicFile);
    auto before=start;
    before.erase(dynamicFile);
    CHECK(now==before);
}

// Typing the ID of another mapping must not replace it with the fields on
// screen. Adding, updating, converting and discarding all stay possible.
static Json rowOf(Folder const& dir,std::string const& id) {
    auto const files=dir.files();
    auto const data=Json::parse(files.at(dynamicFile));
    for(auto const& row:data.at(db::config::rowsKey)) if(row.at("blockID")==id) return row;
    return nullptr;
}
static void overwrite(Folder const& dir) {
    auto start=fixture(false,"");
    auto doc=db::config::document(db::defaults());
    doc["keep"]="file";
    doc["client"]["keep"]="client";
    for(auto& row:doc[db::config::rowsKey]) row["keep"]=row["blockID"];
    start[dynamicFile]=doc.dump(2);
    dir.restore(start);
    auto report=[](std::string_view,char const* why) {++failures;std::printf("FAILED save: %s\n",why);};
    Store store;
    store.open(dir.path,report);
    auto& e=store.editor;
    auto load=[&](char const* id) {e.row.id=id;e.load();CHECK(e.row.id==id && e.loaded==id);};
    auto refused=[&] {
        auto const rows=db::config::document(e.draft);
        auto const shown=db::config::encode(e.row);
        bool const dirty=e.dirty;
        e.apply();
        CHECK(e.status.starts_with("Not applied") && e.status.size()<96 && e.dirty==dirty);
        // The fields stay on screen, so the ID can still be corrected.
        CHECK(db::config::document(e.draft)==rows && db::config::encode(e.row)==shown);
    };

    // The reported case, for every other mapping of the preset.
    size_t blocked=0;
    for(auto const& target:db::defaults().rows) {
        if(target.id=="minecraft:vine") continue;
        load("minecraft:vine");
        e.row.id=target.id;
        refused();
        ++blocked;
    }
    CHECK(blocked==68 && !e.dirty && store.save(report)==0 && dir.files()==start);
    // Load accepts the typed ID and shows its own values.
    load("minecraft:sugar_cane");
    CHECK(e.row.noGravity && e.row.stiffness==2300);

    // Discard returns to the loaded mapping whatever was changed.
    load("minecraft:sugar_cane");
    auto const cane=db::config::encode(e.row);
    e.row.noGravity=false;
    e.discard();
    CHECK(db::config::encode(e.row)==cane && e.status=="Unapplied changes discarded");
    e.row.id="example:typo";
    e.discard();
    CHECK(db::config::encode(e.row)==cane);
    e.choose(db::Type::HangingSign);
    e.row.id="minecraft:vine";
    e.discard();
    CHECK(db::config::encode(e.row)==cane && !e.dirty && store.save(report)==0 && dir.files()==start);

    // A type starts at its default block, which is itself already mapped.
    e.choose(db::Type::Door);
    CHECK(e.row.id=="minecraft:oak_door" && e.row.damping==8 && !e.row.noGravity);
    refused();
    // Through another type and back is not a change.
    e.choose(db::Type::Trapdoor);
    e.choose(db::Type::Vine);
    CHECK(db::config::encode(e.row)==cane);
    load("minecraft:vine");
    e.choose(db::Type::Door);
    e.choose(db::Type::Vine);
    CHECK(e.row.id=="minecraft:vine" && e.row.sideConnection);

    // New ID, updated again without a Load, then converted on purpose.
    e.row.id="example:reed";
    e.row.noGravity=true;
    e.apply();
    CHECK(e.dirty && e.loaded=="example:reed" && e.draft.rows.size()==70);
    e.row.stiffness=12;
    e.apply();
    CHECK(e.draft.rows.size()==70 && e.draft.rows.back().stiffness==12);
    CHECK(store.save(report)==1 && !e.dirty && rowOf(dir,"example:reed").at("No gravity")==true);
    e.choose(db::Type::Door);
    e.row.id="example:reed";
    e.apply();
    CHECK(store.save(report)==1 && rowOf(dir,"example:reed").at("settingID")==unsigned(db::Type::Door));
    // Discard after Apply keeps what was applied.
    e.row.damping=99;
    e.discard();
    CHECK(e.row.type==db::Type::Door && e.row.damping==8);

    // An ordinary edit keeps settings the editor does not know.
    load("minecraft:kelp");
    e.row.damping=61;
    e.apply();
    CHECK(store.save(report)==1);
    auto const saved=Json::parse(dir.files().at(dynamicFile));
    CHECK(saved.at("keep")=="file" && saved.at("client")==doc.at("client"));
    size_t same=0;
    for(auto want:doc.at(db::config::rowsKey)) {
        if(want["blockID"]=="minecraft:kelp") want["Damping"]=61.;
        if(rowOf(dir,want["blockID"])==want) ++same;
    }
    CHECK(same==69);

    // Remove only acts on the loaded mapping, for every other mapped ID.
    auto kept=[&](char const* why) {
        auto const rows=db::config::document(e.draft);
        auto const shown=db::config::encode(e.row);
        e.remove();
        CHECK(e.status==why && !e.dirty);
        CHECK(db::config::document(e.draft)==rows && db::config::encode(e.row)==shown);
    };
    constexpr char const* loadFirst="Not removed. Use Load by ID first.";
    size_t spared=0;
    for(auto const& target:db::defaults().rows) {
        if(target.id=="minecraft:vine") continue;
        load("minecraft:vine");
        e.row.id=target.id;
        kept(loadFirst);
        ++spared;
    }
    CHECK(spared==68);
    load("minecraft:vine");
    e.choose(db::Type::Door);
    CHECK(e.row.id=="minecraft:oak_door");
    kept(loadFirst);
    e.row.id="example:absent";
    kept("Not removed. No mapping for this block.");
    CHECK(store.save(report)==0);
    // Its own ID still counts as loaded after unapplied changes.
    load("minecraft:peony");
    e.row.damping=1;
    e.remove();
    CHECK(e.dirty && e.status.starts_with("Mapping removed") && e.draft.rows.size()==69);
    CHECK(store.save(report)==1 && rowOf(dir,"minecraft:peony").is_null());
    e.row.id="minecraft:peony";
    e.apply();
    CHECK(e.draft.rows.size()==70);

    // Removing the loaded mapping frees its ID. Other IDs stay guarded.
    load("example:reed");
    e.remove();
    CHECK(e.loaded==e.row.id && e.draft.rows.size()==69);
    e.row.id="example:reed";
    e.apply();
    CHECK(e.draft.rows.size()==70);
    e.row.id="minecraft:kelp";
    refused();
    e.reset();
    CHECK(e.loaded==e.row.id && e.draft.rows.size()==69);
    e.row.id="minecraft:kelp";
    refused();

    // An empty list still accepts a first mapping and a harmless discard.
    BlockEditor none;
    none.open({});
    none.discard();
    none.remove();
    CHECK(none.loaded.empty() && none.status=="No mapping for this block" && !none.dirty);
    none.row.id="example:first";
    none.apply();
    CHECK(none.dirty && none.draft.rows.size()==1 && none.loaded=="example:first");
    std::printf("Apply and Remove guards passed for %zu and %zu mapped IDs\n",blocked,spared);
}

int main() {
    try {
        for(auto const& option:options) {
            std::string path=std::string(option.file)+option.path;
            for(auto& c:path) if(c>='A' && c<='Z') c+=32;
            CHECK(path.find("collapse")==path.npos && path.find("customizedgravit")==path.npos && path.find("customizeddynamic")==path.npos);
        }
        Folder dir;
        Totals totals;
        Json region={{"enabled",false},{"levelId","qa"},{"min",{0,0,0}},{"max",{4,4,4}},{"note","keep"}};
        auto const off=region.dump();
        region["enabled"]=true;
        auto const on=region.dump();
        CHECK(!optsIn(off) && optsIn(on));
        for(bool mappings:{false,true}) for(auto const& collapse:{std::string{},off,on})
            sweep(dir,fixture(mappings,collapse),totals);
        applied(dir,fixture(true,off));
        applied(dir,fixture(false,""));
        overwrite(dir);
        CHECK(totals.options>=6*50 && totals.presets>=6*4 && totals.rows>=6*69);
        if(!failures) std::printf("Block defaults passed: %zu single option saves, %zu presets, %zu mappings browsed\n",
                                  totals.options,totals.presets,totals.rows);
    } catch(std::exception const& e) {std::printf("FAILED %s\n",e.what());return 1;}
    if(failures) std::printf("%d block default checks failed\n",failures);
    return failures!=0;
}
