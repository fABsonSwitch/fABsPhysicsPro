#pragma once
#include "Hanging.h"
#include "Hinges.h"
#include "Plants.h"
#include <map>
#include <string>
#include <stdexcept>

namespace physics_pro::dynamic_blocks {
using Vec=vines::Vec;
enum class Type : uint8_t { Vine,Door,Trapdoor,HangingSign };
struct Range {
    double low,high,step;
    constexpr bool accepts(double x) const {return x>=low && x<=high;}
};
inline constexpr Range hitbox{.1,10,.01},spring{.1,5000,.1},damper{.1,100,.1},
    radius{20,400,1},budget{1,400,1},lifetime{0,100,.1},variance{0,30,.1};
inline constexpr size_t rowLimit=16384;
inline bool validId(std::string_view key) {
    auto const colon=key.find(':');
    if(key.size()>512 || !colon || colon==key.npos || colon+1>=key.size()) return false;
    for(size_t i=0;i<key.size();++i) {
        auto const c=key[i];
        if(i==colon || (c=='/' && i>colon) || (c>='a' && c<='z') || (c>='0' && c<='9') ||
           c=='_' || c=='.' || c=='-') continue;
        return false;
    }
    return true;
}
inline void require(bool ok,std::string_view field) {
    if(!ok) throw std::invalid_argument("Invalid dynamic block field "+std::string(field));
}
struct Rule {
    std::string id;
    Type type=Type::Vine;
    bool linked=true;
    Vec scale{1,1,1};
    double stiffness=45,damping=45;
    // Vine only. An empty partner omits "Can link" on Java export.
    std::string partner;
    bool bottomFixed{},noGravity{},sideConnection{};
    bool collision=true; // Door and trapdoor only
    void validate() const {
        require(validId(id),id);
        require(unsigned(type)<=3,"settingID");
        require(hitbox.accepts(scale.x) && hitbox.accepts(scale.y) && hitbox.accepts(scale.z),"Hitbox scale");
        require(spring.accepts(stiffness),"Stiffness");
        require(damper.accepts(damping),"Damping");
        require(partner.empty() || (type==Type::Vine && validId(partner)),"Can link");
        require(type==Type::Vine || !(bottomFixed || noGravity || sideConnection),"vine-only flags");
        require(collision || type==Type::Door || type==Type::Trapdoor,"Collision");
    }
    hardware::LeafOptions leaf() const {
        validate();
        require(type==Type::Door || type==Type::Trapdoor,"hinge type");
        return {collision,linked,float(stiffness),float(damping),scale};
    }
};
inline Rule newRule(Type type) {
    Rule r;
    r.type=type;
    switch(type) {
    case Type::Vine:r.id="minecraft:vine";break;
    case Type::Door:
    case Type::Trapdoor:
        r.id=type==Type::Door?"minecraft:oak_door":"minecraft:oak_trapdoor";
        r.scale={.85,.85,.85};
        r.stiffness=1580;r.damping=8;
        break;
    case Type::HangingSign:
        r.id="minecraft:oak_hanging_sign";
        r.scale={.9,.9,.9};
        break;
    default:throw std::invalid_argument("Unknown dynamic block type");
    }
    return r;
}

// Separate physical scale from the model. The old solver allows multipliers
// through 8 and physical extents through 64. Factor larger UI multipliers
// into the unscaled input only for the affected axes.
struct VineBinding {
    vines::Rules rules;
    Vec factor{1,1,1};
    explicit VineBinding(Rule const& r) {
        r.validate();
        require(r.type==Type::Vine,"vine type");
        rules={r.linked,r.bottomFixed,r.noGravity,r.sideConnection,r.scale,float(r.stiffness),float(r.damping)};
        for(int i=0;i<3;++i) if(r.scale[i]>8.) {
            rules.hitboxScale[i]=8.;
            factor[i]=r.scale[i]/8.;
        }
    }
    Vec size(Vec raw) const {
        require(raw.valid() && raw.x>=0 && raw.y>=0 && raw.z>=0,"mesh size");
        raw=vines::collisionSize(raw).times(factor);
        require(raw.x<=8 && raw.y<=8 && raw.z<=8,"solver extent");
        return raw;
    }
    template<class Block> Block prepare(Block block) const {
        block.size=size(block.size);
        return block;
    }
    // Use one internal family tag for a verified custom/partner column.
    // Keep the source state, light and material in the caller's model table.
    vines::Block segment(vines::Cell cell,Vec offset,Vec extent,uint32_t model) const {
        return {cell,{},offset,size(extent),model};
    }
};

// HangingSignRagdoll.createHook overrides the top drive regardless of the
// editor values. Child drives and every hitbox read the rule of the column.
inline bool initializeSigns(hardware::Solver& output,Rule const& rule,
                            std::span<hardware::Segment const> bottomToTop) {
    rule.validate();
    if(rule.type!=Type::HangingSign || bottomToTop.empty() || bottomToTop.size()>hardware::Solver::capacity)
        return false;
    hardware::Solver next;
    for(size_t i=bottomToTop.size();i>0;--i) {
        auto const& piece=bottomToTop[i-1];
        if(!piece.valid() || piece.kind!=hardware::Kind::Sign) return false;
        bool const hook=i==bottomToTop.size();
        auto drive=hardware::suspensionDrive(piece,hook);
        Vec parent{},child{0,1.-std::fmod(piece.offset.y,1.),0};
        auto const center=piece.cell.position()+piece.offset;
        if(!hook) {
            auto const& upper=bottomToTop[i];
            if(!hardware::connects(piece,upper)) return false;
            auto const pivot=upper.cell.position()+Vec{piece.offset.x,0,piece.offset.z};
            parent=pivot-(upper.cell.position()+upper.offset);
            child=pivot-center;
            drive.stiffness=float(rule.stiffness);
            drive.damping=float(rule.damping);
        }
        auto extent=piece.size;
        if(!extent.x || !extent.y || !extent.z) extent={1,1,1};
        if(!next.append(center,extent.times(rule.scale),parent,child,drive,true)) return false;
    }
    output=std::move(next);
    return true;
}

struct Draft {
    vines::Settings global;
    std::vector<Rule> rows;
    void resetGlobals() {
        auto const animation=global.animation;
        global={};
        global.animation=animation;
    }
    void put(Rule rule) {
        rule.validate();
        for(auto& row:rows) if(row.id==rule.id) {row=std::move(rule);return;}
        require(rows.size()<rowLimit,"row count");
        rows.push_back(std::move(rule));
    }
    bool erase(std::string_view id) {
        auto const n=rows.size();
        std::erase_if(rows,[&](Rule const& r){return r.id==id;});
        return rows.size()!=n;
    }
    void resetMappings() {
        rows.clear();
        auto add=[&](std::string_view id,vines::Rules v,std::string_view partner={}) {
            Rule row;
            row.id="minecraft:"+std::string(id);
            row.scale=v.hitboxScale;row.stiffness=v.stiffness;row.damping=v.damping;
            row.bottomFixed=v.bottomFixed;row.noGravity=v.noGravity;row.sideConnection=v.sideConnection;
            if(!partner.empty()) row.partner="minecraft:"+std::string(partner);
            put(std::move(row));
        };
        for(std::string_view id:{"vine","weeping_vines","twisting_vines","cave_vines","pale_hanging_moss"}) {
            auto const kind=vines::classify(id).value();
            auto const partner=kind==vines::Kind::Vine || kind==vines::Kind::PaleMoss?"":std::string(id)+"_plant";
            add(id,vines::defaults(kind),partner);
        }
        for(std::string_view id:{"tall_grass","large_fern","sunflower","lilac","rose_bush","peony","sugar_cane",
                                "kelp","tall_seagrass"})
            add(id,plants::defaults(plants::classify(id).value()),id=="kelp"?"kelp_plant":"");
        add("iron_chain",{true,false,false,true,{1.5,1,1.5},60.f,40.f},"lantern");
        for(std::string material:{"oak","dark_oak","spruce","acacia","birch","jungle","warped","crimson","mangrove",
            "cherry","bamboo","pale_oak","iron","copper","exposed_copper","weathered_copper","oxidized_copper",
            "waxed_copper","waxed_exposed_copper","waxed_weathered_copper","waxed_oxidized_copper"}) {
            for(auto type:{Type::Door,Type::Trapdoor,Type::HangingSign}) {
                if(type==Type::HangingSign && !hardware::wood(material)) continue;
                auto r=newRule(type);
                auto const suffix=type==Type::Door?"_door":type==Type::Trapdoor?"_trapdoor":"_hanging_sign";
                r.id="minecraft:"+material+suffix;
                put(std::move(r));
            }
        }
    }
};
inline Draft defaults() {Draft draft;draft.resetMappings();return draft;}

// Build once per Apply. Pointers into the active map remain valid until the
// next successful Apply. Never serialize generated reverse entries.
class Catalog {
    std::map<std::string,Rule,std::less<>> active;
    vines::Settings settings{};
    uint64_t generation{};
    size_t shadowed{};
public:
    void apply(Draft const& draft) {
        auto const& s=draft.global;
        require(radius.accepts(s.range),"vineRange");
        require(budget.accepts(double(s.maxLoadedDynamicBlocks)),"maxLoadedDynamicBlocks");
        require(lifetime.accepts(s.lifetime),"particleLifetimeVines");
        require(variance.accepts(s.variance),"particleLifetimeVarianceVines");
        require(draft.rows.size()<=rowLimit,"row count");
        decltype(active) rebuilt;
        for(auto const& r:draft.rows) {
            r.validate();
            require(rebuilt.emplace(r.id,r).second,"duplicate blockID");
        }
        size_t replaced=0;
        for(auto const& r:draft.rows) if(!r.partner.empty()) {
            auto reverse=r;
            std::swap(reverse.id,reverse.partner);
            if(!rebuilt.insert_or_assign(r.partner,std::move(reverse)).second) ++replaced;
        }
        active.swap(rebuilt);
        settings=s;
        shadowed=replaced;
        ++generation;
    }
    uint64_t revision() const {return generation;}
    size_t size() const {return active.size();}
    size_t shadowedLinks() const {return shadowed;}
    vines::Settings const& global() const {return settings;}
    Rule const* find(std::string_view javaKey) const {
        if(!settings.enabled) return nullptr;
        auto const it=active.find(javaKey);
        return it==active.end()?nullptr:&it->second;
    }
    // For a decoded vanilla state. Custom namespaces are matched literally.
    // The caller must additionally verify the required hinge/sign properties.
    Rule const* findBedrock(std::string_view id,int variant=-1,hardware::State state={}) const {
        if(!settings.enabled) return nullptr;
        auto const base=id.starts_with("minecraft:")?id.substr(10):id;
        if(base.find(':')!=base.npos) return find(id);
        // A mapping saved under the Bedrock ID comes before the Java one. A
        // row of another type cannot drive the block and is passed over.
        auto own=[&](Type type)->Rule const* {
            auto const it=active.find("minecraft:"+std::string(base));
            return it!=active.end() && it->second.type==type?&it->second:nullptr;
        };
        auto either=[&](Type type,std::string_view java) {
            auto const* rule=own(type);
            return rule?rule:find(java);
        };
        if(base=="reeds") return either(Type::Vine,"minecraft:sugar_cane");
        if(base=="wooden_door") return either(Type::Door,"minecraft:oak_door");
        if(base=="trapdoor") return either(Type::Trapdoor,"minecraft:oak_trapdoor");
        if(base=="seagrass") {
            if(variant==0) return find("minecraft:seagrass");
            return variant==1 || variant==2?find("minecraft:tall_seagrass"):nullptr;
        }
        if(base=="double_plant") {
            // One Bedrock row covers all six plants.
            if(auto const* rule=own(Type::Vine)) return rule;
            constexpr std::string_view names[]={"minecraft:sunflower","minecraft:lilac","minecraft:tall_grass",
                "minecraft:large_fern","minecraft:rose_bush","minecraft:peony"};
            return variant>=0 && variant<6?find(names[variant]):nullptr;
        }
        if(base=="cave_vines_head_with_berries") return find("minecraft:cave_vines");
        if(base=="cave_vines_body_with_berries") return find("minecraft:cave_vines_plant");
        if(auto kind=hardware::classify(base,{true,true,false,0})) {
            if(!hardware::classify(base,state)) return nullptr;
            if(*kind==hardware::Kind::Chain) return find("minecraft:iron_chain");
            if(*kind==hardware::Kind::Lantern) return find("minecraft:lantern");
        }
        return id.starts_with("minecraft:")?find(id):find("minecraft:"+std::string(id));
    }
    bool canLink(std::string_view a,std::string_view b) const {
        auto const* r=find(a);
        auto const* other=find(b);
        if(!r || !other || r->type!=other->type) return false;
        if(r->type==Type::HangingSign) return true;
        if(r->type!=Type::Vine) return false;
        return a==b || r->partner==b || ((a=="minecraft:iron_chain" || a=="minecraft:lantern") &&
            (b=="minecraft:iron_chain" || b=="minecraft:lantern"));
    }
};
} // namespace physics_pro::dynamic_blocks
