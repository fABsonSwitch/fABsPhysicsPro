#pragma once
#include "PhysicsMenuSchema.h"
#include "PerformanceConfig.h"
#include "BlockEditor.h"
#include "ClothEditor.h"
#include "BlockDebrisConfig.h"
#include "MobRules.h"
#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace physics_pro::menu {
namespace fs=std::filesystem;
using Json=nlohmann::json;
using namespace std::string_view_literals;

struct Field {
    bool visible=false;
    double saved=0,value=0;
    bool dirty() const {return visible && saved!=value;}
};

inline void require(bool valid,char const* why) {
    if(!valid) throw std::runtime_error(why);
}

inline bool effectFile(std::string_view file) {
    return file=="smoke.json" || file=="fire.json" || file==performance::fileName;
}
inline size_t menuFileLimit(fs::path const& path) {
    return effectFile(path.filename().string()) ? 262144 : 16*1024*1024;
}

inline std::string contents(fs::path const& path) {
    if(!fs::exists(path) && (path.filename()=="projectiles.json" || path.filename()=="physics_cloth_config.json" || effectFile(path.filename().string()) ||
                             path.filename()==dynamic_blocks::config::nativeFile)) return {};
    require(fs::is_regular_file(path) && !fs::is_symlink(path),"expected a regular file");
    auto length=fs::file_size(path);
    require(length>0 && length<=menuFileLimit(path),"invalid file length");
    std::string bytes(size_t(length),'\0');
    std::ifstream in(path,std::ios::binary);
    require(in.read(bytes.data(),std::streamsize(length)) && in.peek()==EOF,"cannot read file");
    return bytes;
}

inline void validate(std::string_view file,Json const& data) {
    require(data.is_object(),"expected a JSON object");
    if(file==performance::fileName) {
        (void)performance::parse(data);
    } else if(file==dynamic_blocks::config::nativeFile) {
        (void)dynamic_blocks::config::parse(data);
    } else if(file=="block-debris.json") {
        (void)debris::config::parse(data);
    } else if(file=="mob-rules.json") {
        require(data.at("format")=="fABsPhysicsPro/mob-rules-v1" &&
            ragdoll::rules::fromJava(data.at("client"),data.at("mobs"),data.at("animations")).has_value(),
            "invalid mob rules");
        if(data.contains("families")) {
            require(data.at("families").is_object(),"invalid family table");
            for(auto const& [name,value]:data.at("families").items())
                require(ragdoll::rules::validKey(name) && (value=="humanoid" || value=="player" ||
                    value=="quadruped" || value=="creeper" || value=="spider"),"invalid mob family");
        }
    } else if(file=="item-depths.json") {
        auto const& depths=data.at("depths");
        require(data.at("format")=="fABsPhysicsPro/item-depths-v1" && depths.is_object() &&
                !depths.empty() && depths.size()<=65536,"invalid item depths");
        for(auto const& [name,n]:depths.items())
            require(name.size()<=512 && n.is_number() && n>=0 && n<=64,"invalid depth");
    } else if(file=="projectiles.json") {
        for(auto name:{"snowball","egg","enderpearl"})
            require(!data.contains(name) || data.at(name).is_object(),"invalid projectile settings");
    } else if(file!="physics_cloth_config.json" && !effectFile(file)) {
        auto const& version=data.at("version");
        require(version.is_number_integer() && (version==1 || (file=="liquids.json" && version==2)),
                "unknown settings version");
    }
}

inline double fieldValue(Option const& option,Json const& data) {
    Json::json_pointer path(option.path);
    auto const& control=option.control;
    if(option.path=="/mobPhysicsType"sv && (!data.contains(path) || data.at(path)==-1))
        return control.decode(data.value("breakable",false) ? 6 : 0);
    if(!data.contains(path)) {
        auto file=std::string_view(option.file);
        // The client fills missing keys in these files with the same defaults.
        require(file=="ocean-detail.json" || file=="cloth.json" || file=="mobs.json" || file=="projectiles.json" || file=="item-depths.json" || effectFile(file) ||
                file=="physics_cloth_config.json" || file==dynamic_blocks::config::nativeFile || option.path=="/client/soundVolume"sv ||
                (file=="surface.json" && option.path=="/rainSplashesPerTick"sv),
                "missing required field");
        return control.initial;
    }
    auto const& v=data.at(path);
    if(option.path=="/smokeMode"sv) {
        for(size_t i=0;i<std::size(smokeModes);++i)
            if(v==smokeModes[i]) return double(i);
        throw std::invalid_argument("invalid smoke mode");
    }
    if(control.kind==Kind::Toggle) return v.get<bool>() ? 1 : 0;
    require(control.kind==Kind::Slider ? v.is_number() : v.is_number_integer(),"wrong numeric type");
    double n=control.decode(v.get<double>());
    if(effectFile(option.file)) require(control.accepts(n),"invalid effect setting");
    require(std::isfinite(n) && (control.kind!=Kind::Choice || control.accepts(n)),"invalid choice");
    return n;
}

inline void edit(Json& data,Option const& option,double value) {
    auto const& control=option.control;
    require(control.accepts(value),"invalid menu value");
    auto& field=data[Json::json_pointer(option.path)];
    if(option.path=="/smokeMode"sv) field=smokeModes[size_t(value)];
    else if(control.kind==Kind::Toggle) field=value!=0;
    else if(control.kind==Kind::Slider) field=value;
    else field=int64_t(control.encode(value));
}

// A write finishes in milliseconds. A folder left by a crash would otherwise
// block every later save. Recover it only when it is old and holds nothing else.
inline constexpr auto abandonedWrite=std::chrono::seconds(60);
inline bool claimFolder(fs::path const& folder) {
    if(fs::create_directory(folder)) return true;
    std::error_code ec;
    if(!fs::is_directory(fs::symlink_status(folder,ec)) || ec) return false;
    auto const touched=fs::last_write_time(folder,ec);
    if(ec || fs::file_time_type::clock::now()-touched<abandonedWrite) return false;
    for(fs::directory_iterator it(folder,ec),end;!ec && it!=end;it.increment(ec))
        if(it->path().filename()!="settings" || !fs::is_regular_file(it->symlink_status(ec))) return false;
    if(ec) return false;
    fs::remove(folder/"settings",ec);
    if(ec || !fs::remove(folder,ec) || ec) return false;
    return fs::create_directory(folder);
}

// Keep the original bytes until commit. A concurrently edited or removed file wins.
inline void replaceFile(fs::path const& path,std::string const& original,std::string const& updated) {
    require(updated.size()<=menuFileLimit(path),"settings exceed size limit");
    auto folder=path;
    folder+=".menu-tmp";
    require(claimFolder(folder),"settings write already in progress");
    auto temp=folder/"settings";
    try {
        std::ofstream out(temp,std::ios::binary);
        out.exceptions(std::ios::failbit|std::ios::badbit);
        out<<updated;
        out.close();
        require(contents(path)==original,"file changed outside the menu");
        fs::rename(temp,path);
    } catch(...) {
        std::error_code ec;
        fs::remove(temp,ec);
        fs::remove(folder,ec);
        throw;
    }
    std::error_code ec;
    fs::remove(folder,ec);
}

inline Json menuDocument(std::string_view file,std::string const& bytes) {
    if(!bytes.empty()) return Json::parse(bytes,nullptr,true,file!=dynamic_blocks::config::nativeFile && !effectFile(file));
    if(file==dynamic_blocks::config::nativeFile)
        return dynamic_blocks::config::document(dynamic_blocks::defaults());
    if(file==performance::fileName) return Json{{"version",1}};
    return Json::object();
}

inline constexpr std::string_view clothFile="physics_cloth_config.json";
struct Store {
    std::optional<cloth::editor::Editor> wardrobe;
    BlockEditor editor;
    fs::path directory;
    std::map<std::string_view,std::string> originals;
    std::array<Field,std::size(options)> fields{};

    void load(std::string_view file,bool importedMobs) {
        auto bytes=contents(directory/file);
        auto data=menuDocument(file,bytes);
        validate(file,data);
        auto pending=fields;
        for(size_t i=0;i<fields.size();++i) {
            auto const& option=options[i];
            if(option.file!=file) continue;
            if(importedMobs && file=="mobs.json" && option.path!="/ragdolls"sv && option.path!="/mobTriangleShader"sv &&
               option.path!="/pvpServerCompatibility"sv)
                continue;
            auto value=fieldValue(option,data);
            // Preserve custom values outside the practical slider range.
            pending[i]={option.control.accepts(value),value,value};
        }
        if(file==dynamic_blocks::config::nativeFile) editor.open(dynamic_blocks::config::parse(data));
        originals.emplace(file,std::move(bytes));
        fields=pending;
    }

    template<class Report>
    void open(fs::path const& dir,Report report) {
        directory=dir;
        fields={};
        originals.clear();
        editor={};
        wardrobe.reset();
        bool const imported=fs::is_regular_file(dir/"mob-rules.json");
        std::map<std::string_view,bool> seen;
        for(auto const& option:options) {
            std::string_view file=option.file;
            if(!seen.emplace(file,true).second) continue;
            try {
                if(file=="projectiles.json") {
                    if(!fs::is_regular_file(dir/"projectiles.bin")) continue;
                } else if(file!=clothFile && file!=dynamic_blocks::config::nativeFile && !effectFile(file) && !fs::exists(dir/file)) continue;
                if(file=="physics_cloth_config.json" && !fs::is_directory(dir/"cloth")) continue;
                load(file,imported);
            } catch(std::exception const& e) {report(file,e.what());}
        }
    }

    void openWardrobe(cloth::assignments::Catalog catalog) {
        if(catalog.empty() || !originals.contains(clothFile)) return;
        cloth::editor::Editor next(std::move(catalog));
        require(next.open(menuDocument(clothFile,originals.at(clothFile))),"invalid wearable assignments");
        wardrobe.emplace(std::move(next));
    }

    template<class Report>
    size_t save(Report report) {
        size_t written=0;
        for(auto& [file,bytes]:originals) {
            try {
                Json data;
                for(size_t i=0;i<fields.size();++i) {
                    if(file!=options[i].file || !fields[i].dirty()) continue;
                    if(data.is_null()) data=menuDocument(file,bytes);
                    edit(data,options[i],fields[i].value);
                }
                if(file==dynamic_blocks::config::nativeFile && editor.dirty) {
                    if(data.is_null()) data=menuDocument(file,bytes);
                    editor.merge(data);
                }
                bool const saveOutfit=file==clothFile && wardrobe && wardrobe->dirty();
                if(saveOutfit) {
                    if(data.is_null()) data=menuDocument(file,bytes);
                    data["entityCustomizations"]=wardrobe->document().at("entityCustomizations");
                }
                if(data.is_null()) continue;
                validate(file,data);
                auto updated=data.dump(4)+"\n";
                replaceFile(directory/file,bytes,updated);
                bytes=std::move(updated);
                if(saveOutfit) wardrobe->saved();
                if(file==dynamic_blocks::config::nativeFile) editor.dirty=false;
                for(size_t i=0;i<fields.size();++i)
                    if(file==options[i].file) fields[i].saved=fields[i].value;
                ++written;
            } catch(std::exception const& e) {report(file,e.what());}
        }
        return written;
    }
};
}
