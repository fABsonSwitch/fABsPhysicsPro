#include "client/FireClient.h"
#include "client/RagdollCapture.h"
#include "Fire.h"
#include "client/BlockDebrisClient.h"
#include "client/WeatherParticles.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/client/renderer/block/BlockTessellator.h"
#include "mc/client/renderer/chunks/RenderChunkCoordinator.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/game_refs/StackRefResult.h"
#include <atomic>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>

namespace physics_pro::flames {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Settings,fireVfx,mobFireVfx,fireSmokeParticles,firePhysicsRigidBodiesV2,
    fireParticleLimit,fireParticleAmount,mobFireParticleAmount,fireParticleScale,fireOpacityPower,
    fireEmissionPower,smokeEmberParticlesAmount)

namespace {
namespace native=debris::native;
namespace particles=debris::particles;
struct Frame {
    uintptr_t level{};
    unsigned client{};
    Settings settings;
    std::vector<Particle> rows;
    std::weak_ptr<ActorResourceDefinition> model;
    mce::TexturePtr texture;
    uint64_t sequence{};
    explicit Frame(mce::TexturePtr const& t):texture(t) {}
};
struct World {
    Domain domain;
    native::Terrain terrain;
    uint64_t peak{},missing{},actorTicks{},bodyTicks{},fireTicks{};
    StockGate stock;
    std::set<Cell> sections;
    uintptr_t dimension{};
    std::vector<Cell> covered;
    std::vector<Source> emitters;
    std::vector<Body> models;
    std::vector<ragdoll::native::FireBox> boxes;
    std::weak_ptr<::ActorResourceDefinition> model;
    uint64_t mapped{},cubeTicks{},limbTicks{};
    uint64_t wallFaces{},ceilingFaces{};
};
std::unique_ptr<World> world;
std::atomic<std::shared_ptr<Frame const>> latest{};
std::atomic_uint64_t draws{},quads{},failures{};
std::atomic_uint64_t clock{},shown{},skippedMeshes{},rebuilds{};
// Suppress only the vanilla flame pass for actors with a recent submitted
// replacement. Keep player overlays, damage and the burning flag untouched.
struct DrawnMobs {
    uintptr_t level{};
    uint64_t sequence{};
    std::vector<uint64_t> ids;
};
std::atomic<std::shared_ptr<DrawnMobs const>> drawnMobs{};
std::atomic_uint64_t skippedActorFlames{};

struct Hidden {
    uintptr_t dimension{};
    std::vector<Cell> cells;
};
std::atomic<std::shared_ptr<Hidden const>> hidden{};
std::atomic_uint meshing{};
std::atomic_bool anyHidden{};
bool hooked{};
// Terrain workers only read an immutable snapshot. Anything unlisted, and
// everything when no snapshot exists, keeps the stock model.
LL_TYPE_INSTANCE_HOOK(StockFire,ll::memory::HookPriority::Normal,BlockTessellator,
    &BlockTessellator::tessellateInWorld,bool,Tessellator& tess,Block const& block,BlockPos const& pos,bool cached) {
    struct Scope {Scope(){++meshing;} ~Scope(){--meshing;}} guard;
    if(!anyHidden.load(std::memory_order_acquire)) return origin(tess,block,pos,cached);
    auto const view=hidden.load();
    if(!view || !mRegion || view->dimension!=reinterpret_cast<uintptr_t>(&mRegion->getDimension()) ||
       !std::binary_search(view->cells.begin(),view->cells.end(),Cell{pos.x,pos.y,pos.z}) ||
       !smoke::fire(smoke::identify(block.getTypeName()))) return origin(tess,block,pos,cached);
    ++skippedMeshes;
    return true;
}
void rebuild(World& w,Dimension& dim,size_t limit) {
    if(w.sections.empty()) return;
    auto client=ll::service::getClientInstance();
    auto* renderer=client?client->getLevelRenderer():nullptr;
    if(!renderer) return;
    auto coordinator=renderer->getRenderChunkCoordinator(dim.getDimensionId());
    if(!coordinator) return;
    while(limit-- && !w.sections.empty()) {
        auto const s=*w.sections.begin();
        BlockPos const lo{s.x*16,s.y*16,s.z*16};
        coordinator->_setDirty(lo,{lo.x+15,lo.y+15,lo.z+15},false,false,false);
        w.sections.erase(w.sections.begin());
        ++rebuilds;
    }
}
// Publish before requesting meshes, so a rebuild always sees the new set.
void updateStock(World& w,Dimension& dim,std::span<Source const> sources,uint64_t tick) {
    if(!hooked) return;
    auto const here=reinterpret_cast<uintptr_t>(&dim);
    if(w.dimension && w.dimension!=here) {
        w.stock.release([](Cell){});
        w.sections.clear();
        anyHidden.store(false,std::memory_order_release);
        hidden.store({});
        shown=0;
    }
    w.dimension=here;
    w.covered.clear();
    for(auto const& s:sources) if(w.domain.covers(s))
        w.covered.push_back({int(std::floor(s.p.x)),int(std::floor(s.p.y)),int(std::floor(s.p.z))});
    auto const last=shown.load();
    bool const changed=w.stock.update(w.covered,last && tick-last<=4,[&](Cell c){w.sections.insert({c.x>>4,c.y>>4,c.z>>4});});
    if(changed) {
        auto next=std::make_shared<Hidden>();
        next->dimension=w.dimension;
        next->cells=w.stock.hidden();
        bool const populated=!next->cells.empty();
        hidden.store(populated?std::move(next):nullptr);
        anyHidden.store(populated,std::memory_order_release);
    }
    rebuild(w,dim,4);
}
void restoreStock(World& w) {
    anyHidden.store(false,std::memory_order_release);
    hidden.store({});
    w.stock.release([&](Cell c){w.sections.insert({c.x>>4,c.y>>4,c.z>>4});});
    // Another dimension or level has already dropped these meshes.
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    if(player && !w.sections.empty() && reinterpret_cast<uintptr_t>(&player->getDimension())==w.dimension)
        rebuild(w,player->getDimension(),w.sections.size());
    w.sections.clear();
    w.dimension=0;
    shown=0;
}

bool ready(mce::TexturePtr const& t) {
    auto const& data=t.mClientTexture.get();
    return data && t.mResourceLocationPtr && data->mIsMissingTexture==IsMissingTexture::No &&
           (unsigned(data->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit));
}
}
bool active() {return bool(world);}
bool replacesActor(Actor& actor) {
    auto const drawn=drawnMobs.load();
    if(!drawn || clock.load()-drawn->sequence>2 || !actor.hasRuntimeID() || actor.isPlayer() ||
       drawn->level!=reinterpret_cast<uintptr_t>(&actor.getLevel())) return false;
    auto const id=uint64_t(actor.getRuntimeID().rawID);
    if(!std::binary_search(drawn->ids.begin(),drawn->ids.end(),id)) return false;
    ++skippedActorFlames;
    return true;
}
bool burnsBodies() {return world && world->domain.settings.burnsBodies();}
uintptr_t levelKey() {
    auto frame=latest.load();
    return frame?frame->level:0;
}
void reset() {
    drawnMobs.store({});
    if(auto const count=skippedActorFlames.exchange(0))
        ll::mod::NativeMod::current()->getLogger().info("Stock actor flames replaced {}",count);
    latest.store({});
    if(!world) return;
    auto& w=*world;
    w.model.reset();
    restoreStock(w);
    if(auto const count=skippedMeshes.exchange(0)) ll::mod::NativeMod::current()->getLogger().info(
        "Stock fire meshes skipped {} sections rebuilt {}",count,rebuilds.load());
    rebuilds=0;
    auto const& n=w.domain.spawned;
    if(w.fireTicks || w.actorTicks || w.bodyTicks || failures) {
        ll::mod::NativeMod::current()->getLogger().info(
            "Fire blockTicks {} actorTicks {} bodyTicks {} flame {} long {} spark {} slow {} ember {} puff {} peak {} draws {} quads {} missing {} errors {}",
            w.fireTicks,w.actorTicks,w.bodyTicks,n[0],n[1],n[2],n[3],n[4],n[5],w.peak,draws.load(),quads.load(),w.missing,failures.load());
    }
    draws=0;quads=0;failures=0;
    if(w.mapped) ll::mod::NativeMod::current()->getLogger().info(
        "Living fire mapped {} actor ticks, {} cube ticks, {} limb ticks",w.mapped,w.cubeTicks,w.limbTicks);
    w.mapped=w.cubeTicks=w.limbTicks=0;
    if(w.wallFaces || w.ceilingFaces)
        ll::mod::NativeMod::current()->getLogger().info("Attached fire face ticks wall {} ceiling {}",w.wallFaces,w.ceilingFaces);
    w.emitters.clear();
    w.wallFaces=w.ceilingFaces=0;
    w.peak=w.missing=w.actorTicks=w.bodyTicks=w.fireTicks=0;
    w.domain.clear();
}
bool start(std::filesystem::path const& path) {
    if(world) return false;
    try {
        Settings config;
        if(std::filesystem::exists(path)) {
            if(std::filesystem::file_size(path)>262144) return false;
            std::ifstream stream(path);
            auto data=nlohmann::json::parse(stream);
            if(!data.is_object()) return false;
            if(data.contains("fireParticleLimit")) {
                auto const& n=data.at("fireParticleLimit");
                if(!n.is_number_integer() || n<1 || n>250000) return false;
            }
            config=data.get<Settings>();
        }
        if(!config.valid()) return false;
        if(config.enabled()) {
            world=std::make_unique<World>();
            world->domain.settings=config;
            if(config.fireVfx && !hooked) {
                hooked=StockFire::hook()>=0;
                if(!hooked) ll::mod::NativeMod::current()->getLogger().warn("Stock fire stays visible under block flames");
            }
        }
        return true;
    } catch(std::exception const&) {return false;}
}
bool stop() {
    reset();
    if(hooked && !StockFire::unhook()) return false;
    hooked=false;
    if(meshing.load()) return false;
    world.reset();
    return true;
}

float emberAmount() {return world?world->domain.settings.smokeEmberParticlesAmount:0.f;}
void tick(LocalPlayer& player,Dimension* dim,WeatherConfig const&,WindDomain&,
          std::span<Source const> sources,smoke::Domain const& smokeDomain,std::span<Actor* const> actors) {
    if(!world) return;
    try {
        auto client=ll::service::getClientInstance();
        if(!client || client->getLocalPlayer()!=&player || !dim || dim!=&player.getDimension() ||
           !player.getLevel().isClientSide()) {reset();return;}
        auto& w=*world;
        auto const sequence=++clock;
        // Runs first, on the state last drawn, so later failures still time out.
        updateStock(w,*dim,sources,sequence);
        if(sources.empty() && w.domain.particles().empty()) {latest.store({});return;}
        auto const& pos=player.getEyePos();
        auto const& view=client->getCamera().mPosition.get();
        Vec eye{pos.x,pos.y,pos.z},camera{view.x,view.y,view.z};
        if(native::position(camera) && (camera-eye).sq()<=64.) eye=camera;
        auto terrain=w.terrain.begin(dim->getBlockSourceFromMainChunkSource());
        auto solid=[&](Vec p,bool fuelProbe=false){
            if(!native::position(p)) return true;
            auto& cell=terrain.get(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
            if(!cell.available) return true;
            // Fuel checks the whole neighbour. Particle motion still tests the exact point.
            if(fuelProbe) return !cell.boxes.empty();
            if(cell.fluid.height>0) return true;
            for(auto const& box:cell.boxes) {
                auto const b=native::bounds(box);
                if(p.x>=b.min.x && p.x<b.max.x && p.y>=b.min.y && p.y<b.max.y && p.z>=b.min.z && p.z<b.max.z)
                    return true;
            }
            return false;
        };
        for(auto const& s:sources) {
            if(smoke::fire(s.kind)) ++w.fireTicks;
            else if(s.kind==Kind::BurningActor) ++w.actorTicks;
            else if(s.kind==Kind::BurningBody) ++w.bodyTicks;
        }
        // Bedrock exposes fire age but no Java directional properties.
        // Recreate placement from live neighbours, without changing terrain.
        w.emitters.clear();
        auto burnable=[&](Vec p) {
            if(!native::position(p) || p.y<terrain.low || p.y>=terrain.high)return false;
            BlockPos pos{int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};
            if(!terrain.source.hasChunksAt(pos,0,false))return false;
            auto const& block=terrain.source.getBlock(pos);
            return block.mDirectData->mFlameOdds!=FlameOdds::Never &&
                   !terrain.source.getLiquidBlock(pos).getMaterial().mLiquid;
        };
        size_t models=0;
        for(auto const& s:sources) {
            if(s.kind==Kind::BurningActor && w.domain.settings.mobFireVfx &&
               ragdoll::native::fireBoxes(s.emitterId,w.boxes)) {
                if(models==w.models.size()) w.models.emplace_back();
                auto& model=w.models[models++];
                model.emitter=s.emitterId;
                model.parts.clear();
                model.limbs.clear();
                unsigned last=~0u;
                auto const feet=s.p-Vec{0,s.halfExtents.y,0};
                for(auto const& box:w.boxes) {
                    Part part{feet+box.center,box.x,box.y,box.z,box.half};
                    if(!part.valid()) continue;
                    model.parts.push_back(part);
                    if(box.limb!=last) {model.limbs.push_back(0);last=box.limb;}
                    ++model.limbs.back();
                }
                if(!model.parts.empty()) {++w.mapped;w.cubeTicks+=model.parts.size();w.limbTicks+=model.limbs.size();}
            }
            if(s.kind!=Kind::Fire || !native::position(s.p)) {w.emitters.push_back(s);continue;}
            Vec const floor=s.p-Vec{0,1,0};
            bool supported=burnable(floor);
            if(!supported) {
                auto& below=terrain.get(int(std::floor(floor.x)),int(std::floor(floor.y)),int(std::floor(floor.z)));
                for(auto const& shape:below.boxes) {
                    auto const box=native::bounds(shape);
                    if(box.max.y>=s.p.y-.001 && box.min.x<=s.p.x+.001 && box.max.x>=s.p.x+.999 &&
                       box.min.z<=s.p.z+.001 && box.max.z>=s.p.z+.999) {supported=true;break;}
                }
            }
            faces(s,supported,burnable,[&](Source const& face){
                if(!face.fireNormal)++w.ceilingFaces;
                if(face.fireNormal>=2)++w.wallFaces;
                w.emitters.push_back(face);
            });
        }
        w.domain.tick(eye,w.emitters,smokeDomain.settings,int(player.getDimensionId())==1,solid,smokeDomain.embers(),
                      std::span<Body const>(w.models).first(models));
        auto rows=w.domain.particles();
        w.peak=std::max<uint64_t>(w.peak,rows.size());
        if(rows.empty()) {latest.store({});return;}
        auto group=client->getTextureGroup();
        auto model=particles::definition(player,actors,w.model);
        w.model=model;
        if(!group || !model) {latest.store({});++w.missing;return;}
        ResourceLocation const path{Core::PathView("textures/fpp/fire")};
        auto texture=group->getTexture(path,false,std::nullopt,cg::TextureSetLayerType::Color);
        if(!ready(texture)) {latest.store({});++w.missing;return;}
        auto frame=std::make_shared<Frame>(texture);
        frame->level=reinterpret_cast<uintptr_t>(&player.getLevel());
        frame->client=unsigned(client->getClientSubId());
        frame->settings=w.domain.settings;frame->model=model;frame->sequence=sequence;
        frame->rows.reserve(rows.size());
        for(auto const& row:rows) if(!row.occluded) frame->rows.push_back(row);
        std::sort(frame->rows.begin(),frame->rows.end(),[&](Particle const& a,Particle const& b){
            return (a.p-eye).sq()>(b.p-eye).sq();
        });
        latest.store(std::move(frame));
    } catch(std::exception const&) {latest.store({});++failures;}
}

void render(uintptr_t level,BaseActorRenderContext& ctx) {
    auto frame=latest.load();
    if(!frame || frame->level!=level || !ctx.mImpl || particles::drawing || !ready(frame->texture) ||
       unsigned(ctx.mScreenContext.subClientId)!=frame->client || !(ctx.mFrameAlpha>=0 && ctx.mFrameAlpha<=1)) return;
    auto model=frame->model.lock();
    if(!model) return;
    auto const& camera=ctx.mImpl->mCameraPosition.get();
    Vec eye{camera.x,camera.y,camera.z};
    if(!native::position(eye)) return;
    static thread_local particles::Build batch;
    batch.faces.clear();
    auto const prior=drawnMobs.load();
    bool const collect=!prior || prior->sequence!=frame->sequence;
    static thread_local std::vector<uint64_t> owners;
    owners.clear();
    batch.faces.reserve(frame->rows.size());
    for(auto const& p:frame->rows) {
        auto const image=appearance(p,frame->settings,ctx.mFrameAlpha);
        if(image.alpha<.003 || (eye-image.center).sq()<.04) continue;
        Vec const normal=(eye-image.center).unit();
        // Follow the local updraft rather than aligning all masks with
        // the crossed planes used by the static block.
        Vec const axis=(flame(p.type) || p.type==Type::Spark || p.type==Type::Slow)?p.v.unit():Vec{0,1,0};
        auto right=axis.cross(normal);
        if(right.sq()<1.e-6) right=(std::abs(normal.y)>.999?Vec{0,0,1}:Vec{0,1,0}).cross(normal);
        right=right.unit();
        auto up=normal.cross(right);
        double const x=32.*(image.tile%8),y=32.*(image.tile/8);
        double const insetX=image.insetX(),insetY=image.insetY();
        particles::Sprite sprite{image.center,right,up,normal,image.color,image.drawnWidth()*.5,image.drawnHeight()*.5,image.alpha,
            {(x+insetX)/256.,(y+insetY)/288.},{(x+32.-insetX)/256.,(y+32.-insetY)/288.},{},15,15};
        if(!particles::valid(sprite)) continue;
        batch.faces.push_back(sprite);
        if(collect && p.owner.kind==Kind::BurningActor && p.owner.id && flame(p.type))
            owners.push_back(p.owner.id);
    }
    if(batch.faces.empty()) return;
    auto status=particles::submit(ctx.mScreenContext,ctx.mImpl->mCameraTargetPosition.get(),camera,frame->texture,model,batch);
    if(status.result==particles::Result::Submitted) {
        shown=frame->sequence;++draws;quads+=status.count;
        if(collect && !owners.empty() && status.count==batch.faces.size()) {
            std::sort(owners.begin(),owners.end());
            owners.erase(std::unique(owners.begin(),owners.end()),owners.end());
            drawnMobs.store(std::make_shared<DrawnMobs>(frame->level,frame->sequence,owners));
        } else if(collect && prior) drawnMobs.store({});
    } else {drawnMobs.store({});++failures;}
}
}
