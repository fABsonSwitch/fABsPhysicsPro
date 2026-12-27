#pragma once
#include "Vines.h"

namespace physics_pro::plants {
using vines::Cell;
using vines::Box;
using vines::Vec;
using vines::Pose;
using vines::Wind;
using vines::MovingBox;
using vines::Cut;
using vines::Settings;
using vines::Candidate;
using vines::inRange;
using vines::select;

enum class Kind : uint8_t { TallGrass, LargeFern, Sunflower, Lilac, RoseBush, Peony, SugarCane, Kelp, TallSeagrass };

// variant is needed only for Bedrock seagrass and legacy double_plant.
// Use enum values from the state, never the packed block data word.
inline std::optional<Kind> classify(std::string_view id,int variant=-1) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(id=="tall_grass") return Kind::TallGrass;
    if(id=="large_fern") return Kind::LargeFern;
    if(id=="sunflower") return Kind::Sunflower;
    if(id=="lilac") return Kind::Lilac;
    if(id=="rose_bush") return Kind::RoseBush;
    if(id=="peony") return Kind::Peony;
    if(id=="sugar_cane" || id=="reeds") return Kind::SugarCane;
    if(id=="kelp" || id=="kelp_plant") return Kind::Kelp;
    if(id=="tall_seagrass" || (id=="seagrass" && (variant==1 || variant==2))) return Kind::TallSeagrass;
    if(id=="double_plant" && variant>=0 && variant<6) {
        constexpr Kind types[]={Kind::Sunflower,Kind::Lilac,Kind::TallGrass,Kind::LargeFern,Kind::RoseBush,Kind::Peony};
        return types[variant];
    }
    return {};
}
inline constexpr bool aquatic(Kind kind) {return kind==Kind::Kelp || kind==Kind::TallSeagrass;}
inline constexpr vines::Rules defaults(Kind kind) {
    vines::Rules rule;
    rule.bottomFixed=true;
    rule.noGravity=!aquatic(kind);
    if(kind==Kind::SugarCane) {
        rule.stiffness=2300.f;
        rule.damping=90.f;
    } else if(kind!=Kind::Kelp) {
        rule.stiffness=110.f;
        rule.damping=48.f;
    }
    return rule;
}

enum class Bubble : uint8_t { None, DragDown, Lift };
struct FluidCell {
    double ownHeight=-1.; // negative means empty
    bool sameFluidAbove=false;
    Vec flow{};
    Bubble bubble{};
    std::optional<Vec> wave{}; // signed displacement relative to the body center
};
// BasicRigidBody.updatePhysics. Supply the cell containing the live body
// center, including a waterlogged block's secondary fluid layer if present.
inline debris::Fluid fluid(Vec position,FluidCell const& cell) {
    debris::Fluid result;
    if(!position.valid()) return result;
    if(cell.wave && cell.wave->valid()) result.wave=cell.wave;
    if(cell.ownHeight>=0. && cell.ownHeight<=1.) {
        double const h=cell.sameFluidAbove?1.:cell.ownHeight;
        result.wet=position.y-std::floor(position.y)<h;
        if(cell.flow.valid()) result.flow=cell.flow;
        if(cell.bubble==Bubble::DragDown) result.flow.y=-2.;
        else if(cell.bubble==Bubble::Lift) result.flow.y=8.;
        else result.flow.y=std::max(0.,result.flow.y);
    }
    if(result.wave) result.wet=result.wave->y>=0.;
    return result;
}

struct Block {
    Cell cell;
    Kind kind{};
    Vec offset{.5,.5,.5};
    Vec size{1,1,1};
    uint32_t model{};
};
inline bool follows(Block const& low,Block const& high) {
    return low.kind==high.kind && low.cell.x==high.cell.x && low.cell.z==high.cell.z &&
           int64_t(high.cell.y)-low.cell.y==1;
}

// The portable D6 engine has a homogeneous internal type tag. Check species
// before conversion and preserve the actual plant type for all public reads.
class Chain {
    vines::Chain body;
    Kind species{};
    static vines::Block geometry(Block const& b) {
        return {b.cell,{},b.offset,b.size,b.model};
    }
public:
    static constexpr size_t capacity=vines::Chain::capacity;
    bool initialize(std::span<Block const> bottomToTop,std::optional<vines::Rules> custom={}) {
        if(bottomToTop.empty() || bottomToTop.size()>capacity) return false;
        auto const kind=bottomToTop.front().kind;
        if(unsigned(kind)>unsigned(Kind::TallSeagrass)) return false;
        std::vector<vines::Block> pieces;
        pieces.reserve(bottomToTop.size());
        for(auto const& piece:bottomToTop) {
            if(piece.kind!=kind) return false;
            pieces.push_back(geometry(piece));
        }
        if(!body.initialize(pieces,custom.value_or(defaults(kind)))) return false;
        species=kind;
        return true;
    }
    size_t size() const {return body.size();}
    bool detached() const {return body.detached();}
    bool frozen() const {return body.frozen();}
    void setFrozen(bool freeze) {body.setFrozen(freeze);}
    bool expired() const {return body.expired();}
    float remaining() const {return body.remaining();}
    auto appearance() const {return body.appearance();}
    auto hookPosition() const {return body.hookPosition();}
    Box bounds() const {return body.bounds();}
    std::optional<Block> block(size_t i) const {
        auto const* b=body.block(i);
        if(!b) return {};
        return Block{b->cell,species,b->offset,b->size,b->model};
    }
    std::optional<Pose> pose(size_t i,double partial=1.) const {return body.pose(i,partial);}
    std::optional<Vec> worldPoint(size_t i,Vec local,double partial=1.) const {
        return body.worldPoint(i,local,partial);
    }
    bool extend(Block const& b) {return b.kind==species && body.extend(geometry(b));}
    bool refresh(Block const& b) {return b.kind==species && body.refresh(geometry(b));}
    bool detach(Cell changed,Chain& fallen,Cut random,Settings const& config={}) {
        if(!body.detach(changed,fallen.body,random,config)) return false;
        fallen.species=species;
        return true;
    }
    template<class Scene>
    ragdoll::StepStats advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        return body.advance(seconds,scene,dim);
    }
};
} // namespace physics_pro::plants
