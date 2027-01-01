#pragma once
#include "Cloth.h"
#include <map>
#include <nlohmann/json.hpp>
#include <string>

namespace physics_pro::cloth::assignments {
using Json=nlohmann::json;
using Names=std::vector<std::string>;
using Slots=std::map<std::string,Names,std::less<>>;
inline bool contains(Names const& names,std::string_view key) {
    return std::find(names.begin(),names.end(),key)!=names.end();
}
inline void include(Names& names,std::string const& key) {
    if(!contains(names,key)) names.push_back(key);
}
// The assignment file keeps its original Java keys. Only translate at the
// boundary where a player part is looked up in the Bedrock skeleton.
inline std::string_view playerPart(std::string_view name) {
    if(name=="leftArm" || name=="leftarm")return "left_arm";
    if(name=="rightArm" || name=="rightarm")return "right_arm";
    if(name=="leftLeg" || name=="leftleg")return "left_leg";
    if(name=="rightLeg" || name=="rightleg")return "right_leg";
    if(name=="leftSleeve" || name=="leftsleeve")return "left_sleeve";
    if(name=="rightSleeve" || name=="rightsleeve")return "right_sleeve";
    if(name=="leftPants" || name=="leftpants" || name=="leftPantsLeg")return "left_pants";
    if(name=="rightPants" || name=="rightpants" || name=="rightPantsLeg")return "right_pants";
    if(name=="helmet")return "hat";
    return name;
}
// Treat split joints as one limb for visibility only, never for pose lookup.
inline std::string_view visibilityPart(std::string_view bone) {
    if(bone=="abdomen")return "body";
    if(bone=="lowerJacket")return "jacket";
    bool const left=bone.starts_with("left");
    if(left || bone.starts_with("right")) {
        auto suffix=bone.substr(left?4:5);
        if(suffix=="Forearm" || suffix=="Elbow")return left?"left_arm":"right_arm";
        if(suffix=="LowerSleeve" || suffix=="ElbowSleeve")return left?"left_sleeve":"right_sleeve";
        if(suffix=="Shin" || suffix=="Knee" || suffix=="KneeFront" || suffix=="Hip")
            return left?"left_leg":"right_leg";
        if(suffix=="LowerPants" || suffix=="KneePants" || suffix=="KneeFrontPants" || suffix=="HipPants")
            return left?"left_pants":"right_pants";
    }
    return playerPart(bone);
}
inline bool includesPart(Names const& names,std::string_view key) {
    return std::any_of(names.begin(),names.end(),[&](auto const& n){return playerPart(n)==playerPart(key);});
}
inline bool text(std::string_view key) {
    return !key.empty() && key.size()<=256 && key.find('\0')==key.npos;
}
inline bool readNames(Json const& values,Names& out) {
    if(!values.is_array() || values.size()>128) return false;
    for(auto const& value:values) {
        auto p=value.get_ptr<std::string const*>();
        if(!p || !text(*p)) return false;
        include(out,*p);
    }
    return true;
}
struct Rules {
    std::string category="Unknown",specialTexture;
    Names parts,breaks,hideParts,ignoreParts,hideArmor;
    bool dynamic=true;
    bool allowed(std::string_view part) const {return parts.empty() || contains(parts,part);}
    bool excludes(Rules const& other) const {
        return contains(breaks,"all") || contains(breaks,other.category);
    }
    bool read(Json const& j) {
        if(!j.is_object()) return false;
        Rules r;
        auto list=[&](char const* key,Names& dest){return !j.contains(key) || readNames(j.at(key),dest);};
        if(!list("parts",r.parts) || !list("breaks",r.breaks) || !list("hideParts",r.hideParts) ||
           !list("ignoreParts",r.ignoreParts) || !list("hideArmor",r.hideArmor)) return false;
        try {
            r.category=j.value("category",r.category);
            r.specialTexture=j.value("specialTexture",r.specialTexture);
            r.dynamic=j.value("dynamic",true);
        } catch(Json::exception const&) {return false;}
        if(!text(r.category) || (!r.specialTexture.empty() && !text(r.specialTexture))) return false;
        *this=std::move(r);
        return true;
    }
};

enum class TextureSource {Own,PlayerSkin,Unsupported};
inline TextureSource textureSource(Rules const& r) {
    if(r.specialTexture.empty()) return TextureSource::Own;
    return r.specialTexture=="minecraft:playerskin" ? TextureSource::PlayerSkin : TextureSource::Unsupported;
}
// Custom PNGs are flipped at Java import. A live player skin keeps the mesh V.
inline double textureV(TextureSource source,double v) {
    return std::clamp(source==TextureSource::PlayerSkin ? v : 1.-v,0.,1.);
}

struct Wearable {
    std::string name;
    Rules rules;
    std::shared_ptr<Pattern const> cloth,player;
    static std::shared_ptr<Pattern const> parsePattern(Json const& obj) {
        auto const& n=obj.at("nodes"); auto const& f=obj.at("faces");auto const& e=obj.at("lines");
        if(!n.is_array() || n.size()>1536 || !f.is_array() || f.size()>1536 || !e.is_array() || e.size()>4096) return {};
        auto index=[&](Json const& v)->uint32_t {
            return v.is_number_integer() && v.get<uint64_t>()<n.size()?v.get<uint32_t>():UINT32_MAX;
        };
        std::vector<Node> nodes;
        std::vector<Line> lines;
        std::vector<Face> faces;
        nodes.reserve(n.size());lines.reserve(e.size());faces.reserve(f.size());
        for(auto const& a:n) {
            if(!a.is_array() || a.size()!=5) return {};
            nodes.push_back({{a.at(0).get<float>(),a.at(1).get<float>(),a.at(2).get<float>()},
                             a.at(3).get<float>(),a.at(4).get<float>()});
        }
        for(auto const& edge:e) {
            if(!edge.is_array() || edge.size()!=2) return {};
            lines.push_back({index(edge.at(0)),index(edge.at(1))});
        }
        for(auto const& poly:f) {
            if(!poly.is_array() || (poly.size()!=3 && poly.size()!=4)) return {};
            Face face;
            face.count=uint8_t(poly.size());
            for(size_t i=0;i<poly.size();++i) {
                auto const& v=poly.at(i);
                if(!v.is_array() || v.size()!=3) return {};
                face.corners[i]={index(v.at(0)),v.at(1).get<float>(),v.at(2).get<float>()};
            }
            faces.push_back(face);
        }
        auto pattern=std::make_shared<Pattern>();
        if(!pattern->define(nodes,faces,lines)) return {};
        return pattern;
    }
    bool read(Json const& j) {
        try {
            if(j.at("format")!="fABsPhysicsPro/cloth-piece-v1") return false;
            Wearable w;
            w.name=j.at("name").get<std::string>();
            if(!text(w.name) || !w.rules.read(j.at("rules"))) return false;
            w.cloth=parsePattern(j.at("cloth"));
            if(!w.cloth) return false;
            if(j.contains("player") && !(w.player=parsePattern(j.at("player")))) return false;
            *this=std::move(w);
            return true;
        } catch(Json::exception const&) {return false;}
    }
};

using Catalog=std::map<std::string,Rules,std::less<>>;
struct Actor {
    std::string uuid,type="minecraft:player",playerName;
    bool local=false;
};
struct Layer {std::string part,name;bool dynamic;};
struct Plan {
    Route cape=Route::Stock;
    std::vector<Layer> layers;
    Names hideParts,hideArmor;
};

class Book {
    std::map<std::string,Slots,std::less<>> entries;
    std::string version;
    Slots const* find(std::string_view key) const {
        auto it=entries.find(key);
        return it==entries.end()?nullptr:&it->second;
    }
public:
    // Whole-map precedence. In particular a local player without an explicit
    // self entry never inherits the generic remote player table.
    Slots const* resolve(Actor const& actor) const {
        if(auto map=find(actor.uuid)) return map;
        if(actor.local) return find("physicsmod:yourself");
        if(actor.type=="minecraft:player" && !actor.playerName.empty())
            if(auto map=find("physicsmod:player:"+actor.playerName)) return map;
        return find(actor.type);
    }
    bool read(Json const& j) {
        if(!j.is_object() || !j.contains("entityCustomizations")) return false;
        auto const& maps=j.at("entityCustomizations");
        if(!maps.is_object() || maps.size()>4096) return false;
        Book next;
        if(j.contains("version")) {
            auto key=j.at("version").get_ptr<std::string const*>();
            if(!key || key->size()>256) return false;
            next.version=*key;
        }
        size_t budget=0;
        for(auto const& [key,parts]:maps.items()) {
            if(!text(key) || !parts.is_object() || parts.size()>128) return false;
            auto& target=next.entries[key];
            for(auto const& [part,names]:parts.items()) {
                if(!text(part) || !readNames(names,target[part])) return false;
                budget+=names.size()+1;
                if(budget>32768) return false;
            }
        }
        *this=std::move(next);
        return true;
    }
    Json json() const {return Json{{"version",version},{"entityCustomizations",entries}};}
    bool add(std::string const& key,std::string const& part,std::string const& name,Catalog const& catalog) {
        auto item=catalog.find(name);
        if(!text(key) || !text(part) || !text(name) || item==catalog.end() || !item->second.allowed(part)) return false;
        auto const* slots=find(key);
        if(!slots && entries.size()>=4096) return false;
        if(slots && !slots->contains(part) && slots->size()>=128) return false;
        auto& names=entries[key][part];
        if(contains(names,name)) return true;
        if(names.size()>=128) return false;
        names.push_back(name);
        return true;
    }
    bool setCategory(std::string const& key,std::string_view category,std::string const& name,
                     Catalog const& catalog,std::string part={}) {
        if(!text(key) || !text(category)) return false;
        auto const* old=find(key);
        if(!old && entries.size()>=4096) return false;
        Slots next=old?*old:Slots{};
        auto added=catalog.find(name);
        if(!name.empty()) {
            if(added==catalog.end() || !text(name) || added->second.category!=category) return false;
            auto const& rule=added->second;
            if(part.empty() && !rule.parts.empty()) part=rule.parts.front();
            if(!text(part) || !rule.allowed(part)) return false;
        }
        for(auto& pair:next) std::erase_if(pair.second,[&](auto const& other){
            auto current=catalog.find(other);
            if(current==catalog.end()) return false;
            auto const& r=current->second;
            return r.category==category || (!name.empty() && (r.excludes(added->second) || added->second.excludes(r)));
        });
        std::erase_if(next,[](auto const& pair){return pair.second.empty();});
        if(!name.empty()) {
            if(next[part].size()>=128 || next.size()>128) return false;
            next[part].push_back(name);
        }
        if(next.empty()) entries.erase(key);
        else entries[key]=std::move(next);
        return true;
    }

    Plan plan(Actor const& actor,Catalog const& catalog,Visibility visible,Vec camera,Vec position,
              Names const& equipped={}) const {
        Plan out;
        if(!visible.enabled || visible.invisible || !camera.valid() || !position.valid() ||
           !(visible.range>=0. && std::isfinite(visible.range))) return out;
        auto const* slots=resolve(actor);
        Visibility range;
        range.range=visible.range;
        range.skinCape=true;
        bool const withinRange=route(range,camera,position)==Route::DynamicCape;
        std::optional<Layer> wings;
        if(slots) for(auto const& [part,names]:*slots) for(auto const& name:names) {
            auto piece=catalog.find(name);
            if(piece==catalog.end()) continue;
            auto const& r=piece->second;
            bool covered=false;
            for(auto const& slot:r.hideArmor) if(contains(equipped,slot)) {
                if(visible.forceArmor) covered=true;
                else include(out.hideArmor,slot);
            }
            if(r.category=="Back") visible.assignedBack=true;
            if(r.category=="Elytra") {
                visible.assignedElytra=true;
                if(!wings) wings=Layer{"body",name,r.dynamic && withinRange};
                continue;
            }
            if(covered || (part=="body" && visible.hasElytra)) continue;
            for(auto const& hidden:r.hideParts) include(out.hideParts,hidden);
            out.layers.push_back({part,name,r.dynamic && withinRange});
        }
        if(actor.type=="minecraft:player") out.cape=route(visible,camera,position);
        if(wings && out.cape==Route::AssignedElytra) out.layers.insert(out.layers.begin(),*wings);
        return out;
    }
};
} // namespace physics_pro::cloth::assignments
