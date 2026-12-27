#pragma once
#include "Hardware.h"

namespace physics_pro::hardware {
enum class Kind : uint8_t { Chain,Lantern,Sign };
struct State {
    bool vertical=false; // decoded PillarAxis::Y
    bool hanging=false;  // lantern hanging, or ceiling rather than wall sign
    bool attached=false;
    int rotation=-1;     // Java ceiling sign rotation 0..15
};
inline std::optional<Kind> classify(std::string_view id,State state) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(state.vertical && (id=="chain" || id=="iron_chain" ||
       (id.ends_with("_chain") && copper(id.substr(0,id.size()-6))))) return Kind::Chain;
    if(!state.hanging) return {};
    if(id=="lantern" || id=="soul_lantern" ||
       (id.ends_with("_lantern") && copper(id.substr(0,id.size()-8)))) return Kind::Lantern;
    constexpr std::string_view suffix="_hanging_sign";
    if(id.ends_with(suffix) && wood(id.substr(0,id.size()-suffix.size())) &&
       state.rotation>=0 && state.rotation<=15) return Kind::Sign;
    return {};
}
struct Segment {
    Cell cell;
    Kind kind{};
    Vec offset{.5,.5,.5},size{1,1,1};
    uint32_t model{};
    bool attached=false;
    int rotation{};
    bool valid() const {
        return unsigned(kind)<=unsigned(Kind::Sign) && (kind!=Kind::Sign || (rotation>=0 && rotation<16)) &&
               vines::Block{cell,{},offset,size,model}.valid();
    }
};
inline bool connects(Segment const& low,Segment const& high) {
    return (low.kind==Kind::Sign)==(high.kind==Kind::Sign) && low.cell.x==high.cell.x &&
           low.cell.z==high.cell.z && int64_t(high.cell.y)-low.cell.y==1;
}
inline Drive suspensionDrive(Segment const& block,bool hook) {
    if(block.kind!=Kind::Sign) return {};
    Axis const axis=block.attached?Axis::Any:(block.rotation==0 || block.rotation==8?Axis::X:Axis::Z);
    return {hook?10.f:45.f,hook?5.f:45.f,axis};
}

class Suspension {
    struct Part {Segment block;Vec origin;};
    std::vector<Part> parts;
    Solver solver;
    bool append(Segment const& piece,bool growth) {
        if(!piece.valid() || (!parts.empty() && !connects(piece,parts.back().block))) return false;
        Vec s=piece.size;
        if(!s.x || !s.y || !s.z) s={1,1,1};
        s=s.times(piece.kind==Kind::Sign?Vec{.9,.9,.9}:Vec{1.5,1,1.5});
        auto const center=piece.cell.position()+piece.offset;
        bool const hook=parts.empty();
        Vec parent{},child{0,1.-std::fmod(piece.offset.y,1.),0};
        if(!hook) {
            auto const& tip=parts.back();
            Vec const offset=growth?tip.origin:piece.offset;
            auto const pivot=tip.block.cell.position()+Vec{offset.x,0,offset.z};
            parent=pivot-(tip.block.cell.position()+tip.origin);
            child=pivot-center;
        }
        if(!solver.append(center,s,parent,child,suspensionDrive(piece,hook),!hook || piece.kind==Kind::Sign)) return false;
        parts.push_back({piece,piece.offset});
        return true;
    }
public:
    bool initialize(std::span<Segment const> bottomToTop) {
        if(bottomToTop.empty() || bottomToTop.size()>Solver::capacity) return false;
        Suspension result;
        result.parts.reserve(bottomToTop.size());
        for(size_t i=bottomToTop.size();i>0;--i) if(!result.append(bottomToTop[i-1],false)) return false;
        *this=std::move(result);
        return true;
    }
    Solver const& motion() const {return solver;}
    size_t size() const {return parts.size();}
    Segment const* block(size_t i) const {return i<size()?&parts[i].block:nullptr;}
    std::optional<Vec> worldPoint(size_t i,Vec local,double partial=1.) const {
        auto const pose=solver.pose(i,partial);
        if(!pose || !local.valid()) return {};
        return pose->position+pose->rotation.apply((local-parts[i].origin)*solver.appearance().scale);
    }
    Box bounds() const {
        if(!size()) return {{},{}};
        return {parts.back().block.cell.position(),parts.front().block.cell.position()+Vec{1,1,1}};
    }
    bool moveAnchor(Vec destination) {return solver.moveAnchor(destination);}
    void setFrozen(bool freeze) {solver.setFrozen(freeze);}
    bool extend(Segment const& piece) {return size() && append(piece,true);}
    bool refresh(Segment const& replacement) {
        if(!replacement.valid() || solver.detached()) return false;
        for(auto& p:parts) if(p.block.cell==replacement.cell && p.block.kind==replacement.kind) {
            if(p.block.kind==Kind::Sign && (p.block.attached!=replacement.attached ||
               p.block.rotation!=replacement.rotation)) return false;
            p.block=replacement;
            return true;
        }
        return false;
    }
    bool recheck(size_t i) const {
        return solver.detached() && i>0 && i<size() && parts[i].block.kind!=Kind::Sign;
    }
    bool detach(Cell changed,Suspension& fallen,Cut sample,Settings const& config={},bool linked=true) {
        size_t i=0;
        while(i<size() && parts[i].block.cell!=changed) ++i;
        if(!solver.detach(i,fallen.solver,sample,linked,config)) return false;
        fallen.parts.assign(parts.begin()+i,parts.end());
        parts.resize(i);
        return true;
    }
    template<class Scene>
    auto advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        return solver.advance(seconds,scene,dim);
    }
};
} // namespace physics_pro::hardware
