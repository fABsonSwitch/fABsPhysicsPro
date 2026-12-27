#pragma once
#include "Hardware.h"

namespace physics_pro::hardware {
enum class Leaf : uint8_t { Door,Trapdoor };
enum class Facing : uint8_t { North,South,West,East };
inline std::optional<Leaf> leafKind(std::string_view id) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(id=="wooden_door") return Leaf::Door;
    if(id=="trapdoor") return Leaf::Trapdoor;
    for(auto kind:{Leaf::Door,Leaf::Trapdoor}) {
        std::string_view const suffix=kind==Leaf::Door?"_door":"_trapdoor";
        if(!id.ends_with(suffix)) continue;
        auto const material=id.substr(0,id.size()-suffix.size());
        if(wood(material) || copper(material) || material=="iron") return kind;
    }
    return {};
}
struct LeafState {
    Leaf kind{};
    Facing facing{};
    bool open{},right{},top{}; // top means TOP trapdoor or UPPER door
};
struct Hinge {
    Vec pivot;
    Axis axis;
    double opening; // radians closed -> open
};
inline Hinge hinge(LeafState state) {
    constexpr double lo=.09375,hi=.90625,quarter=std::numbers::pi/2.;
    if(state.kind==Leaf::Door) {
        // DoorSetting resolves the initial mesh orientation then mirrors the
        // pivot if initially open. Both paths reduce to the same hinge line.
        Vec at;
        switch(state.facing) {
        case Facing::North: at={state.right?hi:lo,.5,hi};break;
        case Facing::South: at={state.right?lo:hi,.5,lo};break;
        case Facing::West: at={hi,.5,state.right?lo:hi};break;
        case Facing::East: at={lo,.5,state.right?hi:lo};break;
        }
        return {at,Axis::Y,state.right?-quarter:quarter};
    }
    // The coordinate along a hinge line is arbitrary. Centering it keeps
    // lever arms short and leaves the orbit unchanged.
    double const y=state.top?hi:lo;
    double const turn=state.top?-quarter:quarter;
    switch(state.facing) {
    case Facing::South:return {{.5,y,lo},Axis::X,-turn};
    case Facing::West:return {{hi,y,.5},Axis::Z,-turn};
    case Facing::East:return {{lo,y,.5},Axis::Z,turn};
    default:return {{.5,y,hi},Axis::X,turn};
    }
}
struct LeafOptions {
    bool collision=true,linked=true;
    float stiffness=1580.f,damping=8.f;
    Vec scale{.85,.85,.85};
};
class HingedLeaf {
    Solver solver;
    LeafState bind{};
    LeafOptions options{};
    Vec origin{};
    Cell base{};
public:
    // Provide one captured local box. Both door halves share the lower
    // block's coordinate system and a single rigid transform.
    bool initialize(Cell lower,LeafState initial,Box geometry,LeafOptions config={}) {
        if(!lower.valid() || unsigned(initial.kind)>1 || unsigned(initial.facing)>3 ||
           (initial.kind==Leaf::Door && initial.top) || !geometry.valid() ||
           !(geometry.min.sq()<64. && geometry.max.sq()<64.)) return false;
        auto const h=hinge(initial);
        Solver fresh;
        auto const center=geometry.center();
        if(!fresh.append(lower.position()+center,geometry.size().times(config.scale),{},h.pivot-center,
                         {config.stiffness,config.damping,h.axis},config.collision)) return false;
        solver=std::move(fresh);
        bind=initial;
        base=lower;
        origin=center;
        options=config;
        return true;
    }
    Solver const& motion() const {return solver;}
    void setFrozen(bool freeze) {solver.setFrozen(freeze);}
    bool setOpen(Cell changed,bool open) {
        if(changed!=base) return false;
        return solver.target(hinge(bind).opening*(int(open)-int(bind.open)));
    }
    std::optional<Vec> worldPoint(Vec local,double partial=1.) const {
        auto const p=solver.pose(0,partial);
        if(!p || !local.valid()) return {};
        return p->position+p->rotation.apply((local-origin)*solver.appearance().scale);
    }
    bool detach(Cell changed,HingedLeaf& fallen,Cut sample,Settings const& config={}) {
        if(changed!=base || !solver.detach(0,fallen.solver,sample,options.linked,config)) return false;
        fallen.bind=bind;
        fallen.options=options;
        fallen.origin=origin;
        fallen.base=base;
        return true;
    }
    template<class Scene>
    auto advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        return solver.advance(seconds,scene,dim);
    }
};
} // namespace physics_pro::hardware
