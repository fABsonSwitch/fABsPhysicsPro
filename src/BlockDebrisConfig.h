#pragma once
#include "BlockDebrisRules.h"
#include "BlockDebrisGrabKey.h"
#include "BreakDefaults.h"
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace physics_pro::debris::config {
using Json=nlohmann::json;
using Path=std::filesystem::path;
inline constexpr char schema[]="fABsPhysicsPro/block-debris-v1";
inline constexpr char nativeName[]="block-debris.json";
inline constexpr char clientName[]="physics_client_config.json";
inline constexpr char blocksName[]="physics_blocks_client_config.json";
inline constexpr char animationsName[]="physics_animations_client_config.json";
inline constexpr char const* keys[]={"blockSettings","blockPhysicsRange","maxPhysicsObjects","playbackSpeed",
    "minecraftBlockBreakParticles","crackPhysicsParticles","serverBlockPhysicsParticles",
    "customizedGravities","customizedBuoyancies"};

inline Json defaults() {
    Json gravity=Json::array(),buoyancy=Json::array();
    for(auto id:{"minecraft:overworld","minecraft:the_nether","minecraft:the_end"}) {
        gravity.insert(gravity.end(),{id,0.,-9.81,0.});
        buoyancy.insert(buoyancy.end(),{id,0.,2.,0.});
    }
    Json primary={{"Physics Type",0},{"Lifetime",compact::lifetime},{"Lifetime Variance",compact::variance},
                  {"Scale",compact::scale},{"Animation",-1}};
    Json client={{"blockSettings",primary},{"blockPhysicsRange",96.},{"maxPhysicsObjects",10000},
        {"playbackSpeed",1.},{"soundVolume",1.},{"minecraftBlockBreakParticles",false},{"crackPhysicsParticles",true},
        {"serverBlockPhysicsParticles",true},{"customizedGravities",gravity},{"customizedBuoyancies",buoyancy}};
    Json animations=Json::array();
    auto add=[&](int id,char const* name,int curve,double speed,int type) {
        animations.push_back({{"identifier",id},{"Name",name},{"Animation Curve",curve},
            {"Despawn Speed",speed},{"Type",type},{"Particle Spawn",Json::array()}});
    };
    add(0,"default",0,.5,0);
    add(1,"vanish",2,.5,1);
    add(2,"bounce",3,.6,0);
    auto row=[&](char const* name,int count,double radius,double gain,char const* sound) {
        Json data={{"Type",name},{"Amount",count},{"Spread Radius",radius},{"Spawn Chance",1.},
                   {"Velocity X",0.},{"Velocity Y",0.},{"Velocity Z",0.},{"Sound Volume",gain}};
        if(sound) data["Sound"]=sound;
        animations.back()["Particle Spawn"].push_back(std::move(data));
    };
    add(3,"explosion",1,.5,2);
    row("minecraft:lava",4,.5,.1,"minecraft:block.lava.extinguish");
    row("minecraft:poof",7,.5,.1,nullptr);
    add(4,"poof",0,0,0);
    row("minecraft:poof",6,.8,.2,"minecraft:entity.fox.sniff");
    add(5,"portal",0,0,0);
    row("minecraft:reverse_portal",16,.8,.1,"minecraft:block.portal.ambient");
    add(6,"splash",0,0,0);
    row("minecraft:splash",16,.7,.1,"minecraft:entity.dolphin.splash");
    return {{"format",schema},{"fragmentDefaults",2},{"aliases",Json::object()},{"client",client},
            {"input",{{"grabKeyCode",0}}},
            {"blocks",{{"customizedBlocks",Json::array()}}},
            {"animations",{{"customizedAnimations",animations}}}};
}

inline void check(bool ok,char const* key) {
    if(!ok) throw std::invalid_argument(std::string("Invalid block debris field ")+key);
}
inline Json read(Path const& path) {
    check(std::filesystem::is_regular_file(path) && std::filesystem::file_size(path)<=16*1024*1024,"file");
    std::ifstream file(path,std::ios::binary);
    if(!file) throw std::runtime_error("Cannot open block debris file");
    auto value=Json::parse(file,[](int depth,Json::parse_event_t,Json&) {
        check(depth<64,"nesting");return true;
    });
    check(value.is_object(),"root");
    return value;
}
inline double number(Json const& value,double low,double high,char const* field) {
    check(value.is_number(),field);
    auto const n=value.get<double>();
    check(n>=low && n<=high,field);
    return n;
}
inline int64_t integer(Json const& value,int64_t low,int64_t high,char const* field) {
    check(value.is_number_integer() && (!value.is_number_unsigned() ||
          value.get<uint64_t>()<=uint64_t(std::numeric_limits<int64_t>::max())),field);
    auto const n=value.get<int64_t>();
    check(n>=low && n<=high,field);
    return n;
}
inline bool validId(std::string const& id) {
    auto colon=id.find(':');
    return id.size()<=512 && colon!=std::string::npos && colon>0 && colon+1<id.size() &&
        id.find(':',colon+1)==std::string::npos && id.substr(0,colon).find('/')==std::string::npos &&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_./:-")==std::string::npos;
}
inline int64_t animationId(Json const& value) {
    return integer(value,std::numeric_limits<int64_t>::min(),std::numeric_limits<int64_t>::max(),"Animation");
}
inline BlockRule parseRule(Json const& object,bool main) {
    check(object.is_object(),"block rule");
    Rule rule;
    rule.mode=Mode(integer(object.at("Physics Type"),0,5,"Physics Type"));
    check(!main || rule.mode!=Mode::MainRule,"recursive main rule");
    rule.lifetime=number(object.at("Lifetime"),0,100,"Lifetime");
    rule.variance=number(object.at("Lifetime Variance"),0,30,"Lifetime Variance");
    rule.scale=number(object.at("Scale"),.05,8,"Scale");
    return {rule,animationId(object.at("Animation"))};
}
inline effects::Row parseSpawn(Json const& row) {
    check(row.is_object(),"Particle Spawn");
    effects::Row result;
    if(row.contains("Type")) {
        auto id=row.at("Type").get<std::string>();
        check(validId(id),"particle Type");
        result.kind=effects::particle(id);
    }
    if(row.contains("Amount")) result.amount=unsigned(integer(row.at("Amount"),0,100,"Amount"));
    auto readValue=[&](char const* key,double initial,double lo,double hi){
        return row.contains(key)?number(row.at(key),lo,hi,key):initial;
    };
    result.spread=readValue("Spread Radius",.2,0,10);
    result.chance=readValue("Spawn Chance",1.,0,1);
    result.velocity={readValue("Velocity X",0,-5,5),readValue("Velocity Y",0,-5,5),readValue("Velocity Z",0,-5,5)};
    result.volume=float(readValue("Sound Volume",.1,0,2));
    if(row.contains("Sound") && !row.at("Sound").is_null()) {
        auto id=row.at("Sound").get<std::string>();
        check(validId(id),"Sound");
        result.event=effects::soundEvent(id);
    }
    return result;
}
inline void dimensions(Settings& settings,Json const& entries,bool gravity) {
    check(entries.is_array() && entries.size()%4==0,"dimension vector array");
    constexpr std::string_view names[]={"minecraft:overworld","minecraft:the_nether","minecraft:the_end"};
    for(size_t i=0;i<entries.size();i+=4) {
        auto id=entries.at(i).get<std::string>();
        check(validId(id),"dimension");
        Vec value;
        for(int d=0;d<3;++d) value[d]=number(entries.at(i+d+1),-1.e6,1.e6,"dimension component");
        for(size_t j=0;j<3;++j) if(id==names[j]) {
            auto& target=settings.dimension[j];
            (gravity?target.gravity:target.buoyancy)=value;
        }
    }
}
inline RuleBook parse(Json const& data) {
    check(data.at("format")==schema,"format");
    auto const& client=data.at("client");
    auto const& blocks=data.at("blocks").at("customizedBlocks");
    auto const& animations=data.at("animations").at("customizedAnimations");
    check(blocks.is_array() && blocks.size()<=65536,"customizedBlocks");
    check(animations.is_array() && animations.size()<=4096,"customizedAnimations");
    RuleBook book;
    if(data.contains("input")) {
        auto const& input=data.at("input");
        check(input.is_object(),"input");
        if(input.contains("grabKeyCode")) {
            book.grabKeyCode=int(integer(input.at("grabKeyCode"),0,254,"input.grabKeyCode"));
            check(grab::validKey(book.grabKeyCode),"input.grabKeyCode");
        }
    }
    auto primary=parseRule(client.at("blockSettings"),true);
    book.settings.main=primary.rule;
    book.mainAnimation=primary.animation;
    book.settings.range=number(client.at("blockPhysicsRange"),0,1.e12,"blockPhysicsRange");
    book.settings.maxObjects=uint32_t(integer(client.at("maxPhysicsObjects"),0,2147483647,"maxPhysicsObjects"));
    book.settings.playback=number(client.at("playbackSpeed"),0,1.e6,"playbackSpeed");
    if(client.contains("soundVolume")) book.soundVolume=float(number(client.at("soundVolume"),0,2,"soundVolume"));
    book.stockParticles=client.at("minecraftBlockBreakParticles").get<bool>();
    book.cracks=client.at("crackPhysicsParticles").get<bool>();
    book.serverParticles=client.at("serverBlockPhysicsParticles").get<bool>();
    dimensions(book.settings,client.at("customizedGravities"),true);
    dimensions(book.settings,client.at("customizedBuoyancies"),false);
    for(auto const& a:animations) {
        auto id=animationId(a.at("identifier"));
        auto curve=Curve(integer(a.at("Animation Curve"),0,5,"Animation Curve"));
        auto speed=float(number(a.at("Despawn Speed"),0,30,"Despawn Speed"));
        auto type=Despawn(integer(a.at("Type"),0,2,"Type"));
        check(a.at("Name").is_string() && a.at("Particle Spawn").is_array(),"animation metadata");
        book.animations[id]={curve,speed,type};
        auto const& spawns=a.at("Particle Spawn");
        check(spawns.size()<=256,"Particle Spawn length");
        book.effects.erase(id);
        if(!spawns.empty()) {
            auto& rows=book.effects[id];
            rows.reserve(spawns.size());
            for(auto const& entry:spawns) rows.push_back(parseSpawn(entry));
        }
    }
    for(auto const& b:blocks) {
        auto id=b.at("identifier").get<std::string>();
        check(validId(id),"identifier");
        book.blocks[id]=parseRule(b,false);
    }
    if(data.contains("aliases")) {
        auto const& aliases=data.at("aliases");
        check(aliases.is_object(),"aliases");
        for(auto const& [key,destination]:aliases.items()) {
            auto id=destination.get<std::string>();
            check(validId(key) && validId(id),"alias");
            book.aliases[key]=id;
        }
    }
    return book;
}
inline bool upgradeUntouched(Json& data) {
    // Only replace a complete factory profile. Even one change, including
    // a key binding, animation or custom block, leaves the profile alone.
    auto factory=defaults();
    factory.erase("fragmentDefaults");
    auto& primary=factory["client"]["blockSettings"];
    primary["Lifetime"]=4.;
    primary["Lifetime Variance"]=3.;
    primary["Scale"]=1.;
    if(data!=factory)return false;
    data=defaults();
    return true;
}
inline RuleBook load(Path const& path) {return parse(read(path));}
inline Json fromJava(Path const& directory) {
    auto source=read(directory/clientName);
    Json client=Json::object();
    for(auto key:keys) client[key]=source.at(key);
    if(source.contains("soundVolume")) client["soundVolume"]=source.at("soundVolume");
    Json value={{"format",schema},{"client",std::move(client)},{"aliases",Json::object()},
                {"input",{{"grabKeyCode",0}}},
                {"blocks",read(directory/blocksName)},{"animations",read(directory/animationsName)}};
    (void)parse(value);
    return value;
}
inline void fresh(Path const& directory) {
    check(!directory.empty() && !std::filesystem::exists(directory) &&
          std::filesystem::create_directories(directory),"destination must be a new directory");
}
inline void save(Path const& path,Json const& value) {
    check(!std::filesystem::exists(path),"existing file");
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out<<value.dump(2)<<'\n';
    out.close();
}
inline RuleBook loadOrCreate(Path const& path) {
    if(!std::filesystem::exists(path)) save(path,defaults());
    return load(path);
}
inline void importJava(Path const& source,Path const& destination) {
    auto data=fromJava(source);
    fresh(destination);
    save(destination/nativeName,data);
}
inline void exportJava(Path const& nativeFile,Path const& original,Path const& destination) {
    auto const data=read(nativeFile);
    (void)parse(data);
    auto client=read(original/clientName);
    for(auto key:keys) client[key]=data.at("client").at(key);
    if(data.at("client").contains("soundVolume")) client["soundVolume"]=data.at("client").at("soundVolume");
    fresh(destination);
    save(destination/clientName,client);
    save(destination/blocksName,data.at("blocks"));
    save(destination/animationsName,data.at("animations"));
}
}
