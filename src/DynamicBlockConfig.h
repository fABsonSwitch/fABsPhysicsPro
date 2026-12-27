#pragma once
#include "DynamicBlocks.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace physics_pro::dynamic_blocks::config {
using Json=nlohmann::json;
using Path=std::filesystem::path;
inline constexpr char format[]="fABsPhysicsPro/dynamic-blocks-v1";
inline constexpr char nativeFile[]="dynamic-blocks.json";
inline constexpr char javaClient[]="physics_client_config.json";
inline constexpr char javaBlocks[]="physics_vines_client_config.json";
inline constexpr char rowsKey[]="customizedDynamicBlocks";
inline constexpr char const* globals[]={"vinePhysics","vineRange","maxLoadedDynamicBlocks",
                                       "particleLifetimeVines","particleLifetimeVarianceVines"};

inline Json encode(Rule const& r) {
    r.validate();
    Json row={{"blockID",r.id},{"settingID",unsigned(r.type)},{"Linked Physics",r.linked},
              {"Hitbox scale x",r.scale.x},{"Hitbox scale y",r.scale.y},{"Hitbox scale z",r.scale.z},
              {"Stiffness",r.stiffness},{"Damping",r.damping}};
    if(r.type==Type::Vine) {
        if(!r.partner.empty()) row["Can link"]=r.partner;
        row["Fixed on bottom"]=r.bottomFixed;
        row["No gravity"]=r.noGravity;
        row["Side connection"]=r.sideConnection;
    } else if(r.type!=Type::HangingSign) row["Collision"]=r.collision;
    return row;
}
inline double number(Json const& item,char const* name,double fallback) {
    if(!item.contains(name)) return fallback;
    require(item.at(name).is_number(),name);
    return item.at(name).get<double>();
}
inline bool flag(Json const& item,char const* name,bool fallback) {
    if(!item.contains(name)) return fallback;
    require(item.at(name).is_boolean(),name);
    return item.at(name).get<bool>();
}
inline int integer(Json const& item,char const* name,int low,int high) {
    require(item.at(name).is_number_integer(),name);
    double const n=item.at(name).get<double>();
    require(n>=low && n<=high,name);
    return int(n);
}
inline Rule decode(Json const& row) {
    require(row.is_object(),"row");
    auto r=newRule(Type(integer(row,"settingID",0,3)));
    r.id=row.at("blockID").get<std::string>();
    r.linked=flag(row,"Linked Physics",r.linked);
    r.scale={number(row,"Hitbox scale x",r.scale.x),number(row,"Hitbox scale y",r.scale.y),
             number(row,"Hitbox scale z",r.scale.z)};
    r.stiffness=number(row,"Stiffness",r.stiffness);
    r.damping=number(row,"Damping",r.damping);
    if(r.type==Type::Vine) {
        if(row.contains("Can link") && !row.at("Can link").is_null()) {
            r.partner=row.at("Can link").get<std::string>();
            require(!r.partner.empty(),"Can link");
        }
        r.bottomFixed=flag(row,"Fixed on bottom",false);
        r.noGravity=flag(row,"No gravity",false);
        r.sideConnection=flag(row,"Side connection",false);
    } else if(r.type!=Type::HangingSign) r.collision=flag(row,"Collision",true);
    r.validate();
    return r;
}
inline Draft parse(Json const& doc) {
    require(doc.is_object() && doc.at("format")==format,"format");
    auto const& client=doc.at("client");
    require(client.is_object(),"client");
    Draft draft;
    auto& g=draft.global;
    g.enabled=flag(client,"vinePhysics",true);
    g.range=number(client,"vineRange",g.range);
    g.lifetime=number(client,"particleLifetimeVines",g.lifetime);
    g.variance=number(client,"particleLifetimeVarianceVines",g.variance);
    if(client.contains("maxLoadedDynamicBlocks"))
        g.maxLoadedDynamicBlocks=size_t(integer(client,"maxLoadedDynamicBlocks",1,400));
    auto const& rows=doc.at(rowsKey);
    require(rows.is_array() && rows.size()<=rowLimit,rowsKey);
    draft.rows.reserve(rows.size());
    for(auto const& row:rows) draft.rows.push_back(decode(row));
    Catalog check;
    check.apply(draft);
    return draft;
}
inline Json document(Draft const& draft) {
    Catalog check;
    check.apply(draft);
    auto const& g=draft.global;
    Json client={{"vinePhysics",g.enabled},{"vineRange",g.range},{"maxLoadedDynamicBlocks",g.maxLoadedDynamicBlocks},
                 {"particleLifetimeVines",g.lifetime},{"particleLifetimeVarianceVines",g.variance}};
    Json rows=Json::array();
    for(auto const& rule:draft.rows) rows.push_back(encode(rule));
    return {{"format",format},{"client",std::move(client)},{rowsKey,std::move(rows)}};
}
inline Json fromJava(Json const& client,Json const& blocks) {
    require(client.is_object() && blocks.is_object(),"Java files");
    Json subset=Json::object();
    for(auto const* name:globals) if(client.contains(name)) subset[name]=client.at(name);
    Json native={{"format",format},{"client",std::move(subset)},{rowsKey,blocks.at(rowsKey)}};
    (void)parse(native);
    return native;
}
struct Java {Json client,blocks;};
inline Java toJava(Json const& native,Json originalClient,Json originalBlocks) {
    auto const validated=document(parse(native));
    require(originalClient.is_object() && originalBlocks.is_object(),"Java files");
    for(auto const* name:globals) originalClient[name]=validated.at("client").at(name);
    // The incoming list replaces the old list even when empty. Keep unrelated
    // per-row fields for unchanged block/type pairs when editing a typed draft.
    std::map<std::string,Json const*,std::less<>> originals;
    if(originalBlocks.contains(rowsKey)) {
        auto const& prior=originalBlocks.at(rowsKey);
        require(prior.is_array() && prior.size()<=rowLimit,rowsKey);
        for(auto const& row:prior) if(row.is_object() && row.contains("blockID") && row.at("blockID").is_string())
            originals[row.at("blockID").get<std::string>()]=&row;
    }
    Json rows=Json::array();
    for(auto const& row:native.at(rowsKey)) {
        auto const it=originals.find(row.at("blockID").get<std::string>());
        Json merged=Json::object();
        if(it!=originals.end() && it->second->contains("settingID") &&
           it->second->at("settingID")==row.at("settingID")) {
            merged=*it->second;
            for(auto name:{"Linked Physics","Hitbox scale x","Hitbox scale y","Hitbox scale z","Stiffness","Damping",
                           "Can link","Fixed on bottom","No gravity","Side connection","Collision"}) merged.erase(name);
        }
        merged.update(row);
        rows.push_back(std::move(merged));
    }
    originalBlocks[rowsKey]=std::move(rows);
    return {std::move(originalClient),std::move(originalBlocks)};
}
inline Json read(Path const& path) {
    require(std::filesystem::is_regular_file(path) && std::filesystem::file_size(path)<=16*1024*1024,"file size");
    std::ifstream file(path,std::ios::binary);
    require(bool(file),"file open");
    auto contents=Json::parse(file,[](int depth,Json::parse_event_t,Json&){
        require(depth<64,"nesting");
        return true;
    });
    require(contents.is_object(),"object");
    return contents;
}
inline Draft load(Path const& path) {return parse(read(path));}
// A missing file uses the Java preset. Existing empty lists and disabled
// profiles are explicit user choices and must survive restarts.
inline Draft profile(Path const& path) {
    return std::filesystem::exists(path)?load(path):defaults();
}
inline void fresh(Path const& output) {
    require(!output.empty() && std::filesystem::create_directories(output),"new output directory required");
}
// Only used for new files inside a newly created local conversion directory.
inline void writeNew(Path const& path,Json const& json) {
    require(!std::filesystem::exists(path),"file already exists");
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out<<json.dump(2)<<'\n';
    out.close();
}
inline void saveNew(Draft const& draft,Path const& output) {
    auto doc=document(draft);
    fresh(output);
    writeNew(output/nativeFile,doc);
}
inline void importJava(Path const& input,Path const& output) {
    auto data=fromJava(read(input/javaClient),read(input/javaBlocks));
    fresh(output);
    writeNew(output/nativeFile,data);
}
inline void exportJava(Path const& input,Path const& original,Path const& output) {
    auto files=toJava(read(input),read(original/javaClient),read(original/javaBlocks));
    fresh(output);
    writeNew(output/javaClient,files.client);
    writeNew(output/javaBlocks,files.blocks);
}
} // namespace physics_pro::dynamic_blocks::config
