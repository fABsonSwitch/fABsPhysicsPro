#pragma once
#include "DynamicBlocks.h"
#include "BlockDebrisSprites.h"
#include <mutex>

namespace physics_pro::vegetation {
using vines::Vec;
using vines::Cell;
using vines::Pose;
using debris::draw::UV;
using debris::particles::Sprite;
using Key=std::array<int,3>;
inline Key key(Cell p) {return {p.x,p.y,p.z};}
inline Key section(Cell p) {return {p.x>>4,p.y>>4,p.z>>4};}
inline constexpr size_t maxFaces=24,maxColumn=64,maxParts=512;
// Bedrock extensions share the normal dynamic-object limit. Leave the Java
// import/export format untouched and let explicit mappings win on upgrades.
inline bool canopy(std::string_view id) {
    return id.starts_with("minecraft:") &&
        (id.ends_with("_leaves") || id=="minecraft:leaves" || id=="minecraft:leaves2" ||
         id=="minecraft:azalea_leaves_flowered");
}
inline void includeFoliage(dynamic_blocks::Draft& draft) {
    if(!draft.global.enabled || draft.rows.empty())return;
    auto extend=[&](std::string_view shortName) {
        if(draft.rows.size()>=dynamic_blocks::rowLimit)return;
        dynamic_blocks::Rule r;
        r.id="minecraft:"+std::string(shortName);
        if(std::any_of(draft.rows.begin(),draft.rows.end(),[&](auto const& row){
            return row.id==r.id || row.partner==r.id;
        }))return;
        // Single leaves stay on the tree. Keep ordinary block break effects.
        bool const leaf=canopy(r.id);
        r.bottomFixed=!leaf;r.noGravity=shortName!="seagrass";r.linked=false;
        r.stiffness=leaf?2300.:110.;r.damping=leaf?90.:48.;
        draft.put(std::move(r));
    };
    for(auto id:{"short_grass","tallgrass","fern","bush","firefly_bush","short_dry_grass","tall_dry_grass",
                 "deadbush","dead_bush","seagrass","dandelion","poppy","yellow_flower","red_flower",
                 "blue_orchid","allium","azure_bluet","red_tulip","white_tulip","pink_tulip","orange_tulip",
                 "oxeye_daisy","cornflower","lily_of_the_valley","wither_rose","torchflower","wildflowers",
                 "pink_petals","open_eyeblossom","closed_eyeblossom","azalea","flowering_azalea",
                 "oak_sapling","spruce_sapling","birch_sapling","jungle_sapling","dark_oak_sapling",
                 "acacia_sapling","cherry_sapling","pale_oak_sapling","sapling","mangrove_propagule",
                 "leaves","leaves2","oak_leaves","birch_leaves","spruce_leaves","acacia_leaves",
                 "jungle_leaves","dark_oak_leaves","cherry_leaves","mangrove_leaves","pale_oak_leaves",
                 "azalea_leaves","flowering_azalea_leaves","azalea_leaves_flowered"})extend(id);
}
// Only ask for hardware states on vanilla chain/lantern families. A custom
// namespace keeps its own rule even if its short name is "chain".
inline bool linkedBreak(dynamic_blocks::Rule const* rule) {
    return rule && rule->type==dynamic_blocks::Type::Vine && rule->linked;
}
enum class Fixture : uint8_t { None,Chain,Lantern };
inline Fixture fixture(std::string_view id) {
    if(!id.ends_with("chain") && !id.ends_with("lantern")) return Fixture::None;
    auto const kind=hardware::classify(id,{true,true,false,0});
    if(kind==hardware::Kind::Chain) return Fixture::Chain;
    if(kind==hardware::Kind::Lantern) return Fixture::Lantern;
    return Fixture::None;
}
inline uint8_t blockLight(uint8_t cell,uint8_t emission) {
    return std::min<uint8_t>(15,std::max(cell,emission));
}
// The first (2r+1)^2 samples cover a square of radius r exactly once.
inline std::pair<int,int> offset(unsigned n) {
    if(!n) return {};
    int const r=(int(std::sqrt(double(n)))+1)/2;
    int const i=int(n)-(2*r-1)*(2*r-1);
    int const along=i%(2*r)-r;
    switch(i/(2*r)) {
    case 0:return {along,-r};
    case 1:return {r,along};
    case 2:return {-along,r};
    default:return {-r,-along};
    }
}
// Near discovery stays independent of the configured outer radius. Also
// sweep the adjacent height bands beyond the near square so short kelp and
// hanging vines don't need to cross the eye-height band to be discovered.
struct Discovery {
    unsigned nearby{},lower{},upper{},farther{},outer{},deep{},highUp{};
    static constexpr int half=12,band=half*2+1;
    static constexpr unsigned middle=145,nearArea=17*17;
    Cell next(unsigned n,unsigned width,int eyeY,int low,int high) {
        int dy=0;
        unsigned sample;
        if(n<24) sample=nearby++%nearArea;
        else if(n<28 && eyeY-half>low) {
            dy=-band;
            sample=lower++%nearArea;
        } else if(n>=28 && n<32 && eyeY+half+1<high) {
            dy=band;
            sample=upper++%nearArea;
        } else {
            unsigned const area=width*width;
            if(area<=nearArea) sample=farther++%area;
            else if(n>=32 && n<40 && (n<36 ? eyeY-half>low : eyeY+half+1<high)) {
                dy=n<36 ? -band : band;
                auto& cursor=n<36 ? deep : highUp;
                sample=nearArea+cursor++%(area-nearArea);
            } else if(width<=middle || n<48) {
                sample=nearArea+farther++%(std::min(area,middle*middle)-nearArea);
            } else sample=middle*middle+outer++%(area-middle*middle);
        }
        auto const [x,z]=offset(sample);
        return {x,dy,z};
    }
};

// A terrain request can predate an available section. Coalesce retries by
// section on the same world ticks, at most twice for a newly selected stem.
// After one fast retry a consistently missing model uses the normal cooldown.
struct CaptureRetry {
    bool deferred{};
    // The section worker can finish between the last simulation tick and
    // retirement. Give a complete set of pieces one final binding attempt.
    template<class Bind>
    static bool expired(uint64_t elapsed,Bind&& bind) {
        return elapsed>60 && !bind();
    }
    bool probe(uint64_t age,uint64_t elapsed) const {
        return !deferred && elapsed>=12 && elapsed<52 && age%20==0;
    }
    uint64_t cooldown(bool missing) {
        if(missing && !std::exchange(deferred,true)) return 20;
        return 220;
    }
};
// A render thread can lag the tick thread. Keep a short grace period only
// after this model has completed a successful submission. Fail closed when
// the render pass explicitly rejects a batch or the source ceases to exist.
struct Receipt {
    uint64_t sent{},confirmed{};
    bool ready(uint64_t tick,bool present,uint64_t displayed,int result) {
        if(!present || result<0) {sent=confirmed=0;return false;}
        if(sent && sent==displayed && result>0) confirmed=tick;
        if(tick-confirmed>3) confirmed=0;
        return confirmed!=0;
    }
};
struct Vertex {Vec p;UV uv;uint32_t color=0xffffffffu;};
struct Mesh {
    Vec center{},size{};
    std::vector<Sprite> quads;
};
inline bool same(Mesh const& a,Mesh const& b) {
    if(a.quads.size()!=b.quads.size()) return false;
    for(size_t i=0;i<a.quads.size();++i) {
        auto const& x=a.quads[i];auto const& y=b.quads[i];
        if((x.center-y.center).sq() || (x.right-y.right).sq() || (x.up-y.up).sq() ||
           (x.color-y.color).sq() || x.halfWidth!=y.halfWidth || x.halfHeight!=y.halfHeight ||
           x.lo.u!=y.lo.u || x.lo.v!=y.lo.v || x.hi.u!=y.hi.u || x.hi.v!=y.hi.v) return false;
    }
    return true;
}
// One particle can express an orthogonal rectangle with independent U/V.
// Accept any starting corner, UV flip and winding. Decline the whole block
// if even one quad would require approximating its silhouette or texture.
inline std::optional<Mesh> capture(std::span<Vertex const> vertices) {
    if(vertices.empty() || vertices.size()%4 || vertices.size()>4*maxFaces) return {};
    Mesh mesh;
    mesh.quads.reserve(vertices.size()/4);
    vines::Box box{vertices[0].p,vertices[0].p};
    for(size_t i=0;i<vertices.size();i+=4) {
        UV lo{1,1},hi{};
        Vec rgb{};
        for(auto const& v:vertices.subspan(i,4)) {
            if(!(v.uv.u>=0 && v.uv.u<=1 && v.uv.v>=0 && v.uv.v<=1)) return {};
            for(int k=0;k<3;++k) if(!(v.p[k]>=-1 && v.p[k]<=2)) return {};
            mesh.center=mesh.center+v.p;
            box.include(v.p);
            lo.u=std::min(lo.u,v.uv.u);lo.v=std::min(lo.v,v.uv.v);
            hi.u=std::max(hi.u,v.uv.u);hi.v=std::max(hi.v,v.uv.v);
            rgb=rgb+Vec{double(v.color&255),double((v.color>>8)&255),double((v.color>>16)&255)};
        }
        if(!(hi.u>lo.u && hi.v>lo.v)) return {};
        Vec corner[4]{};
        unsigned mask=0;
        for(auto const& v:vertices.subspan(i,4)) {
            if((v.uv.u!=lo.u && v.uv.u!=hi.u) || (v.uv.v!=lo.v && v.uv.v!=hi.v)) return {};
            unsigned const index=unsigned(v.uv.u==hi.u)+2*unsigned(v.uv.v==hi.v);
            corner[index]=v.p;
            mask|=1u<<index;
        }
        if(mask!=15 || (corner[0]+corner[3]-corner[1]-corner[2]).sq()>1.e-9) return {};
        auto const right=corner[1]-corner[0],up=corner[0]-corner[2];
        if(right.sq()<1.e-8 || up.sq()<1.e-8 || std::abs(right.unit().dot(up.unit()))>1.e-4) return {};
        Sprite sprite{(corner[0]+corner[3])*.5,right.unit(),up.unit(),right.cross(up).unit(),
                      rgb*(1./1020.),std::sqrt(right.sq())*.5,std::sqrt(up.sq())*.5,1.,lo,hi};
        if(!debris::particles::valid(sprite)) return {};
        mesh.quads.push_back(sprite);
    }
    mesh.center=mesh.center*(1./double(vertices.size()));
    mesh.size=box.size();
    return mesh;
}
using Model=std::shared_ptr<Mesh const>;
// The worker owns the tessellator. The tick owns permission to hide an
// unchanged range, based on a completed render of this exact model.
class Slot {
    mutable std::mutex guard;
    Model captured;
    bool allowed{},retired{},failed{};
public:
    uint64_t const state;
    std::optional<uint64_t> const alternate;
    Fixture const kind;
    uint8_t const emission;
    explicit Slot(uint64_t identity,Fixture type=Fixture::None,uint8_t light=0,
                  std::optional<uint64_t> toggle={})
        :state(identity),alternate(toggle),kind(type),emission(light) {}
    bool accepts(uint64_t id) const {return state==id || alternate==id;}
    bool covers(uint64_t id) const {
        if(!alternate || !accepts(id)) return false;
        std::lock_guard lock(guard);
        return allowed && !failed && !retired && captured;
    }
    // For a builder that can leave the block out before making its faces.
    bool conceals(uint64_t id) const {
        std::lock_guard lock(guard);
        return id==state && allowed && !failed && !retired && captured;
    }
    Model read() const {
        std::lock_guard lock(guard);
        return retired || failed?nullptr:captured;
    }
    // A neighbouring plant of the same permutation and segment type can
    // supply its immutable local mesh while this section is still pending.
    // This never grants permission to hide the original terrain.
    bool seed(uint64_t identity,Model const& model) {
        std::lock_guard lock(guard);
        if(!model || state!=identity || alternate || kind!=Fixture::None ||
           captured || retired || failed) return false;
        captured=model;
        return true;
    }
    bool observe(uint64_t identity,std::optional<Mesh> next) {
        std::lock_guard lock(guard);
        if(retired) return false;
        if(state!=identity || !next) {
            failed=true;
            allowed=false;
            return false;
        }
        if(failed) return false;
        if(!captured || !same(*captured,*next)) {
            captured=std::make_shared<Mesh const>(std::move(*next));
            allowed=false;
        }
        return allowed;
    }
    bool rejected() const {std::lock_guard lock(guard);return failed;}
    bool permit(Model const& shown) {
        std::lock_guard lock(guard);
        bool const enable=!retired && !failed && shown && shown==captured;
        bool const changed=allowed!=enable;
        allowed=enable;
        return changed;
    }
    bool retire() {
        std::lock_guard lock(guard);
        retired=true;
        return std::exchange(allowed,false);
    }
};
struct Sample {
    Model mesh;
    Pose before,after;
    double scale=1.,alpha=1.;
    uint8_t sky=15,light=0;
    bool twoSided{};
};
inline bool append(debris::particles::Build& output,Sample const& part,double t) {
    if(!part.mesh || part.mesh->quads.size()*(part.twoSided?2:1)+output.faces.size()>debris::particles::faceCap ||
       !(t>=0 && t<=1 && part.scale>0 && part.scale<=1 && part.alpha>0 && part.alpha<=1)) return false;
    auto const q=ragdoll::dynamics::blend(part.before.rotation,part.after.rotation,t);
    Vec const p=part.before.position*(1.-t)+part.after.position*t;
    auto const start=output.faces.size();
    for(auto face:part.mesh->quads) {
        face.center=p+q.apply((face.center-part.mesh->center)*part.scale);
        face.right=q.apply(face.right);
        face.up=q.apply(face.up);
        face.normal=q.apply(face.normal);
        face.halfWidth*=part.scale;
        face.halfHeight*=part.scale;
        face.sky=part.sky;face.blockLight=part.light;face.alpha=part.alpha;
        if(!debris::particles::valid(face)) {output.faces.resize(start);return false;}
        output.faces.push_back(face);
        if(part.twoSided) {
            // Terrain UV handedness and particle back-face culling are independent.
            face.right=face.right*(-1.);
            face.normal=face.normal*(-1.);
            std::swap(face.lo.u,face.hi.u);
            output.faces.push_back(face);
        }
    }
    return output.faces.size()>start;
}
} // namespace physics_pro::vegetation
