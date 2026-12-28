#include "client/ClientPhysics.h"
#include "client/SmokeClient.h"
#include "client/FireClient.h"
#include "SmokeSeek.h"
#include "client/PlaybackClient.h"
#include "BurningDebris.h"
#include "client/PhysicsBurnClient.h"
#include "client/BlockDebrisAudio.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "client/VolumetricSmokeRender.h"
#include "client/BlockDebrisClient.h"
#include "client/BlockDebrisWindClient.h"
#include "client/WeatherParticles.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/comprehensive/ParticleType.h"
#include "mc/world/actor/ActorType.h"
#include "mc/world/level/block/VanillaStates.h"
#include "mc/world/level/block/states/BlockStateVariant.h"
#include <atomic>
#include <fstream>
#include <nlohmann/json.hpp>

namespace physics_pro::smoke {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Settings,smokeMode,smokeInNether,smokeParticleLimit,
    smokeDensity,smokePhysicsRange,smokeFire,smokeCampfire,smokeBlaze,smokeOther,particleLifetimeSmoke,
    particleLifetimeVarianceSmoke,pixelSmokeDespawnTime,pixelSmokeDespawnTimeVariance,
    particleLifetimeSmokeVolumetric,particleLifetimeVarianceSmokeVolumetric,particleDespawnTimeSmokeVolumetric,
    particleDespawnTimeVarianceSmokeVolumetric,smokeVolumeFire,smokeVolumeBaseScale,smokeVolumeShadowStrength,
    smokeVolumeColorRed,smokeVolumeColorGreen,smokeVolumeColorBlue,smokeVolumeShadow,smokeVolumeQuality2,
    smokeColorRed,smokeColorGreen,smokeColorBlue,smokeDenseColorRed,smokeDenseColorGreen,smokeDenseColorBlue)

namespace {
namespace native=debris::native;
namespace particles=debris::particles;
constexpr char asset[]="textures/fpp/smoke";
struct Row {Particle p;uint8_t sky,block;float light;};
struct Frame {
    uintptr_t level{};
    unsigned client{};
    mce::TexturePtr texture;
    std::weak_ptr<ActorResourceDefinition> model;
    std::vector<Row> rows;
    std::vector<Source> managed;
    Vec eye{};
    bool nether{},linear{};
    uint64_t sequence{};
    std::vector<volume::Sample> samples;
    Settings settings;
    explicit Frame(mce::TexturePtr const& t):texture(t) {}
};
std::atomic<std::shared_ptr<Frame const>> latest{};
std::atomic_uint64_t draws{},submits{},errors{},notices{},suppressed{};
std::atomic_uintptr_t accepting{},currentDim{};
std::atomic_uint64_t lastReady{},campHandled{},lastShown{},nextFrame{},eligible{},matched{},retained{};
bool enabled{},hooked{},linearBlend{};
ll::event::ListenerPtr edits;
struct Hint {Vec p;bool other;};
std::mutex pendingLock;
std::vector<Hint> pending;
std::vector<Vec> mutedFireBlocks;
SeekClaim claim;
bool replaysCampfires{};
std::atomic_uint64_t seekHeld{},seekSkipped{},campPassed{};
bool heldBySeek(uintptr_t key,Vec point,bool client) {
    if(!replaysCampfires || !key || !client || !valid(point)) return false;
    auto const flags=replay::current().flags;
    if(!(flags&PLAYBACK_STATE_REPLAY_ACTIVE)) return false;
    std::lock_guard lock(pendingLock);
    if(flags&PLAYBACK_STATE_CATCHING_UP) {claim.skip(key,point);++seekSkipped;return true;}
    // Between the initial seek and first live tick Bedrock still emits
    // particles. Remember their cells without accumulating a paused plume.
    if(!accepting && replay::editorPaused(flags)) {
        claim.skip(key,point);
        ++seekHeld;
        return true;
    }
    if(!claim.owns(key,point)) return false;
    ++seekHeld;
    return true;
}
bool remember(uintptr_t key,Vec pos,bool other,bool localLargeSmoke=false) {
    if(!key || accepting.load()!=key || !valid(pos)) return false;
    std::lock_guard lock(pendingLock);
    if(accepting.load()!=key) return false;
    if(pending.size()<256) pending.push_back({pos,other});
    return localLargeSmoke && std::any_of(mutedFireBlocks.begin(),mutedFireBlocks.end(),
        [&](Vec origin){return insideSmokeSource(pos,origin);});
}
// Unscoped normal Smoke is deliberately ignored. Level callbacks also help
// discover remote fires. Outside intentionally muted Nether fires, keep
// stock effects until a replacement has drawn.
LL_TYPE_INSTANCE_HOOK(SmokeNotice,ll::memory::HookPriority::Low,Level,&Level::$addParticle,::Particle*,
    ParticleType id,Vec3 const& pos,Vec3 const& dir,int data,CompoundTag const* tag,bool global) {
    bool const isCamp=id==ParticleType::CampfireSmoke || id==ParticleType::CampfireSmokeTall;
    if(controls::paused()) return origin(id,pos,dir,data,tag,global);
    if(isCamp || id==ParticleType::LargeSmoke) {
        auto const key=reinterpret_cast<uintptr_t>(this);
        Vec const point{pos.x,pos.y,pos.z};
        if(remember(key,point,true,!isCamp && !global && !tag)) {
            ++suppressed;
            return nullptr;
        }
        auto const frame=latest.load();
        if(frame && key==frame->level && !global && !tag) {
            ++notices;
            // Stock particle events can arrive after publication but before
            // the first draw of this tick. Accept a successful prior tick.
            auto const shown=lastShown.load();
            bool const visible=shown && shown<=frame->sequence && frame->sequence-shown<=2;
            if(visible) ++eligible;
            for(auto const& src:frame->managed) {
                if(isCamp!=camp(src.kind)) continue;
                if(insideSmokeSource(point,src.p)) {
                    ++matched;
                    if(isCamp) {
                        auto const readyAt=lastReady.load();
                        if(readyAt && readyAt<=frame->sequence && frame->sequence-readyAt<=2 &&
                           ownsCampfire(src.kind,point,frame->eye,frame->settings,frame->nether)) {
                            ++campHandled;
                            ++suppressed;
                            return nullptr;
                        }
                        break;
                    }
                    if(!visible) break;
                    // Evaluate at the stock event, not for every source every tick.
                    // Both samples need to be from this plume's footprint.
                    bool const covered=frame->settings.volumetric() ?
                        std::any_of(frame->samples.begin(),frame->samples.end(),[&](auto const& cell){
                            return coversSource(src.p,cell.point,cell.alpha,cell.halfWidth);
                        }) :
                        std::any_of(frame->rows.begin(),frame->rows.end(),[&](auto const& row){
                            auto const sprite=appearance(row.p,frame->settings,.5);
                            return coversSource(src.p,sprite.center,sprite.alpha,sprite.width*.5);
                        });
                    if(covered) {++suppressed;return nullptr;}
                    ++retained;
                    break;
                }
            }
        }
        if(isCamp && !global && !tag) {
            if(heldBySeek(key,point,isClientSide())) return nullptr;
            ++campPassed;
        }
    }
    return origin(id,pos,dir,data,tag,global);
}
struct Scene {
    native::Terrain::View terrain;
    debris::wind::Reader windReader;
    WindShelter<256> shelter;
    unsigned reads{};
    bool valid(Vec p,double r) {
        if(!native::position(p)) return false;
        auto& cell=terrain.get(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
        if(!cell.available || cell.fluid.height>0) return false;
        Vec half{r,r,r};
        Bounds b{p-half,p+half};
        bool hit=false;
        return visit(b,[&](Bounds box){
            if(b.max.x>box.min.x && b.min.x<box.max.x && b.max.y>box.min.y &&
               b.min.y<box.max.y && b.max.z>box.min.z && b.min.z<box.max.z) hit=true;
        }) && !hit;
    }
    template<class Fn> bool visit(Bounds b,Fn visitBox) {return terrain.visit(b,visitBox);}
    bool open(Vec p) {
        return std::floor(p.y)>=terrain.source.getAboveTopSolidBlock(int(std::floor(p.x)),int(std::floor(p.z)),true,true);
    }
    Vec wind(Vec p) {
        auto const state=windReader.state();
        if(!state || state->physicalStrength<=.001f) return {};
        int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
        auto const h=shelter.height(x,z,[&](int i,int k){return windReader.column(i,k);},
            [&](int i,int j,int k)->std::optional<WindBlock>{if(++reads>4096)return {};return windReader.cell(i,j,k);});
        if(!h || y<*h) return {};
        auto d=windReader.direction(x,y,z);
        return Vec{d.x,d.y,d.z}*state->physicalStrength;
    }
};
struct World {
    Domain domain;
    volume::Field field;
    uint64_t volumeTicks{},volumeRetries{},volumeCompacts{},peakCells{};
    double maxCellSize{};
    native::Terrain terrain;
    BurningDebris burns;
    combustion::Session fireSession;
    std::vector<BlockPos> known;
    std::vector<Hint> hints;
    std::vector<Source> sources;
    unsigned cursor{},sequence{};
    std::weak_ptr<::ActorResourceDefinition> model;
    uint64_t fires{},camps{},blazes{},other{},burning{},maxLive{},missing{},noGroup{},noModel{};
    Kind inspect(BlockSource& region,BlockPos const& pos) const {
        if(pos.y<region.getMinHeight() || pos.y>=region.getMaxHeight() || !region.hasChunksAt(pos,0,false))
            return Kind::None;
        auto const& block=region.getBlock(pos);
        if(block.isAir()) return Kind::None;
        auto const kind=identify(block.getTypeName());
        if(camp(kind) && block.getState<bool>(VanillaStates::Extinguished()).value_or(true)) return Kind::None;
        return kind;
    }
    void discover(BlockSource& region,Vec eye,std::span<Actor* const> actors,Dimension* dim,Actor const* hidden) {
        sources.clear();
        hints.clear();
        {std::lock_guard lock(pendingLock);pending.swap(hints);}
        auto note=[&](BlockPos const& pos) {
            if(inspect(region,pos)==Kind::None) return;
            if(known.size()<512 && std::find(known.begin(),known.end(),pos)==known.end()) known.push_back(pos);
        };
        for(auto h:hints) {
            BlockPos pos{int(std::floor(h.p.x)),int(std::floor(h.p.y)),int(std::floor(h.p.z))};
            note(pos);
            if(h.other) {--pos.y;note(pos);}
        }
        // Bounded recovery for existing fires on join. No chunk requests.
        for(int n=0;n<256;++n) {
            unsigned const slot=cursor++%(17*17*9);
            note({int(std::floor(eye.x))+int(slot%17)-8,int(std::floor(eye.y))+int(slot/289)-5,
                  int(std::floor(eye.z))+int((slot/17)%17)-8});
        }
        double const r=domain.settings.smokePhysicsRange;
        std::erase_if(known,[&](BlockPos const& pos){
            Vec p{double(pos.x),double(pos.y),double(pos.z)};
            if((p-eye).sq()>r*r+256.) return true;
            auto kind=inspect(region,pos);
            if(kind==Kind::None) return true;
            sources.push_back({kind,p});
            if(fire(kind)) ++fires;else ++camps;
            return false;
        });
        auto random=[&]{return hash(++sequence);};
        for(auto* actor:actors) {
            if(!actor || actor==hidden || sources.size()>=1024 || &actor->getDimension()!=dim || !actor->isAlive()) continue;
            bool const blaze=actor->getEntityTypeId()==ActorType::Blaze;
            if(!blaze && !actor->isOnFire()) continue;
            auto const box=native::bounds(actor->getAABB());
            if(!box.valid() || (box.center()-eye).sq()>=r*r) continue;
            if(blaze) {
                ++blazes;
                for(int i=0;i<2;++i) sources.push_back({Kind::Blaze,box.min+box.size().times({random(),random(),random()})});
            } else {
                ++burning;
                auto v=actor->getPosDelta();
                sources.push_back({Kind::BurningActor,box.center(),{v.x,v.y,v.z},actor->hasRuntimeID()?uint64_t(actor->getRuntimeID().rawID):0,box.size()*.5});
            }
        }
        auto const managed=sources.size();
        for(auto h:hints) if(h.other) {
            bool nearby=false;
            for(size_t i=0;i<managed;++i) {
                auto const& s=sources[i];
                Vec center=s.p;
                if(fire(s.kind) || camp(s.kind)) center=center+Vec{.5,.75,.5};
                if((center-h.p).sq()<=2.25) {nearby=true;break;}
            }
            if(!nearby) {sources.push_back({Kind::Other,h.p});++other;}
        }
    }
};
std::unique_ptr<World> world;
// Arke reads its selection at launch. Never change its files. Without a
// readable, enabled selection the stock display-space blend is assumed.
bool shaderPack(std::filesystem::path const& mods) {
    try {
        std::ifstream file(mods/"arke"/"config.json");
        if(!file) return false;
        auto const config=nlohmann::json::parse(file,nullptr,false);
        return config.is_object() && config.value("enabled",false) &&
               config.value("shaderpack",std::string{}).ends_with(".zip");
    } catch(std::exception const&) {return false;}
}
bool ready(mce::TexturePtr const& t) {
    auto const& data=t.mClientTexture.get();
    return data && t.mResourceLocationPtr && data->mIsMissingTexture==IsMissingTexture::No &&
           (unsigned(data->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit));
}
}
bool active() {return enabled;}
uintptr_t levelKey() {auto f=latest.load();return f?f->level:0;}
void reset(bool seek) {
    flames::reset();
    {
        // Take only campfires the last frame owned, inside the smoke range.
        std::vector<Source> owned;
        if(auto const frame=latest.load();seek && frame) for(auto const& src:frame->managed)
            if(ownsCampfire(src.kind,src.p,frame->eye,frame->settings,frame->nether)) owned.push_back(src);
        std::lock_guard lock(pendingLock);
        if(!seek || !world) claim.clear();
        else claim.hold(accepting,currentDim,owned,lastReady!=0);
    }
    accepting=0;currentDim=0;latest.store({});lastReady=0;lastShown=0;
    {std::lock_guard lock(pendingLock);pending.clear();mutedFireBlocks.clear();}
    if(!world) return;
    auto& w=*world;
    if(w.fires || w.camps || w.blazes || w.other || w.burning || w.missing || errors)
        ll::mod::NativeMod::current()->getLogger().info(
            "Smoke fireTicks {} campTicks {} blazeTicks {} other {} burningTicks {} peak {} draws {} quads {} missing {} errors {}",
            w.fires,w.camps,w.blazes,w.other,w.burning,w.maxLive,draws.load(),submits.load(),w.missing,errors.load());
    if(w.missing) ll::mod::NativeMod::current()->getLogger().info(
        "Smoke unavailable group {} definition {} texture {}",w.noGroup,w.noModel,w.missing-w.noGroup-w.noModel);
    if(auto count=campHandled.exchange(0)) ll::mod::NativeMod::current()->getLogger().info(
        "Campfire replacements {}",count);
    if(auto count=notices.exchange(0)) ll::mod::NativeMod::current()->getLogger().info(
        "Stock smoke candidates {} ready {} matched {} replaced {} sparse {}",count,eligible.exchange(0),matched.exchange(0),suppressed.exchange(0),retained.exchange(0));
    auto const held=seekHeld.exchange(0),skipped=seekSkipped.exchange(0),passed=campPassed.exchange(0);
    if(held || skipped || passed) ll::mod::NativeMod::current()->getLogger().info(
        "Campfire puffs held after seek {} skipped in catch-up {} left to stock {}",held,skipped,passed);
    if(w.volumeTicks) ll::mod::NativeMod::current()->getLogger().info(
        "Volumetric smoke ticks {} peak cells {} peak spacing {} retries {} compact ticks {}",
        w.volumeTicks,w.peakCells,w.maxCellSize,w.volumeRetries,w.volumeCompacts);
    w.volumeTicks=w.volumeRetries=w.volumeCompacts=w.peakCells=0;w.maxCellSize=0;
    draws=0;submits=0;errors=0;
    if(w.burns.samples) ll::mod::NativeMod::current()->getLogger().info(
        "Burning debris ignited {} extinguished {} soulTicks {} probes {} limited {}",
        w.burns.ignited,w.burns.extinguished,w.burns.soulTicks,w.burns.samples,w.burns.limited);
    auto const& fire=w.fireSession.stats;
    if(fire.samples) ll::mod::NativeMod::current()->getLogger().info(
        "Rig fire ignited {} extinguished {} soulTicks {} probes {} limited {} totalSmoke {} soundRequests {} started {}",
        fire.ignited-w.burns.ignited,fire.extinguished-w.burns.extinguished,fire.soulTicks-w.burns.soulTicks,
        fire.samples-w.burns.samples,fire.limited-w.burns.limited,fire.smoke,fire.sounds,fire.played);
    w.fireSession={};
    w.burns={};
    w.model.reset();
    w.domain.clear();w.known.clear();w.hints.clear();w.sources.clear();
    w.fires=w.camps=w.blazes=w.other=w.burning=w.maxLive=w.missing=w.noGroup=w.noModel=0;
}
bool start(std::filesystem::path const& path) {
    if(world || hooked || edits) return false;
    Settings settings;
    try {
        if(std::filesystem::exists(path)) {
            if(std::filesystem::file_size(path)>262144) return false;
            std::ifstream file(path);
            settings=nlohmann::json::parse(file).get<Settings>();
        }
        if(!settings.valid()) return false;
        if(!settings.runs(false) && !flames::active()) return true;
        world=std::make_unique<World>();
        world->domain.settings=settings;
        replaysCampfires=settings.smokeCampfire>0 && settings.runs(false);
        linearBlend=shaderPack(ll::mod::NativeMod::current()->getModDir().parent_path());
        pending.reserve(256);world->hints.reserve(256);
        edits=ll::event::EventBus::getInstance().emplaceListener<ll::event::BlockChangedEvent>(
            [](ll::event::BlockChangedEvent const& e){
                if(e.layer()!=0 || !accepting || identify(e.newBlock().getTypeName())==Kind::None) return;
                auto& source=e.blockSource();
                if(currentDim!=reinterpret_cast<uintptr_t>(&source.getDimension())) return;
                auto const& p=e.pos();
                remember(reinterpret_cast<uintptr_t>(&source.getLevel()),{double(p.x),double(p.y),double(p.z)},false);
            });
        hooked=SmokeNotice::hook()>=0;
        enabled=true;
        return true;
    } catch(std::exception const&) {stop();return false;}
}
bool stop() {
    enabled=false;
    reset();
    if(hooked && !SmokeNotice::unhook()) return false;
    hooked=false;
    if(edits && !ll::event::EventBus::getInstance().removeListener(edits)) return false;
    edits.reset();world.reset();
    return true;
}
void tick(LocalPlayer& local,Dimension* dim,WeatherConfig const& weather,WindDomain& wind,
          std::span<Actor* const> actors,std::span<debris::Body> bodies,std::optional<debris::Vec> replayEye) {
    if(!enabled || !world) return;
    try {
        auto const level=reinterpret_cast<uintptr_t>(&local.getLevel());
        auto const dimension=reinterpret_cast<uintptr_t>(dim);
        if(currentDim!=dimension || accepting!=level) {
            bool keep;
            {std::lock_guard lock(pendingLock);keep=!accepting && claim.matches(level,dimension);}
            reset(keep);
        }
        if(!dim || dim!=&local.getDimension() || !local.getLevel().isClientSide() ||
           (!flames::active() && world->domain.settings.smokeMode=="OFF")) return;
        auto client=ll::service::getClientInstance();
        if(!client || client->getLocalPlayer()!=&local) {reset();return;}
        auto const& camera=client->getCamera().mPosition.get();
        auto const eye=local.getEyePos();
        Vec from{eye.x,eye.y,eye.z},view{camera.x,camera.y,camera.z};
        if(replayEye) from=*replayEye;
        else if(valid(view) && (view-from).sq()<=64.) from=view;
        if(!valid(from)) {reset();return;}
        currentDim=dimension;accepting=level;
        auto& w=*world;
        {
            std::lock_guard lock(pendingLock);
            if(!w.domain.settings.runs(int(local.getDimensionId())==1)) claim.clear();
            if(claim.tick(lastReady!=0)) {
                // Rebuild known campfires now instead of waiting for a scan
                // or for another stock puff. Removed ones fail inspection.
                for(auto p:claim.sources()) if(pending.size()<256) pending.push_back({p,false});
                for(auto p:claim.origins()) if(pending.size()<256) pending.push_back({p,true});
            }
        }
        auto& blocks=dim->getBlockSourceFromMainChunkSource();
        w.discover(blocks,from,actors,dim,(from-Vec{eye.x,eye.y,eye.z}).sq()>4.?nullptr:&local);
        bool const nether=int(local.getDimensionId())==1;
        if(w.domain.settings.mutesNetherFire(nether)) {
            std::lock_guard lock(pendingLock);
            mutedFireBlocks.clear();
            for(auto const& src:w.sources) if(fire(src.kind)) mutedFireBlocks.push_back(src.p);
        }
        if(flames::burnsBodies()) {
            combustion::HeatProbe probe{blocks};
            auto& session=w.fireSession;
            session.begin(w.domain.settings.runs(nether));
            w.burns.collect(bodies,w.sources,probe,&session);
            ragdoll::native::collectRigFire(level,dimension,session,w.sources,probe);
            for(unsigned i=0;i<session.count;++i) {
                auto const& cue=session.sounds[i];
                if(debris::sound::NativeHits{}.play("fire.fire",{cue.point,0,cue.gain,cue.pitch})) ++session.stats.played;
            }
        }
        auto const simulate=w.domain.settings.runs(nether) && (!w.sources.empty() || !w.domain.particles().empty());
        unsigned count=0;
        if(simulate) {
            Scene scene{w.terrain.begin(blocks),debris::wind::Reader(local,dim,weather,wind),{}};
            count=w.domain.tick(.05,from,nether,w.sources,scene,flames::emberAmount());
        } else w.domain.clear();
        if(flames::active()) flames::tick(local,dim,weather,wind,w.sources,w.domain,actors);
        if(!simulate) {latest.store({});return;}
        w.maxLive=std::max<uint64_t>(w.maxLive,count);
        if(!count && (w.domain.settings.smokeCampfire<=0 ||
            std::none_of(w.sources.begin(),w.sources.end(),[](auto const& s){return camp(s.kind);}))) {
            latest.store({});return;
        }
        auto group=client->getTextureGroup();
        auto resource=particles::definition(local,actors,w.model);
        w.model=resource;
        if(!group || !resource) {
            latest.store({});++w.missing;
            if(!group) ++w.noGroup;else ++w.noModel;
            return;
        }
        ResourceLocation const path{Core::PathView(w.domain.settings.volumetric()?"textures/fpp/volumetric":asset)};
        auto tex=group->getTexture(path,false,std::nullopt,cg::TextureSetLayerType::Color);
        if(!ready(tex)) {latest.store({});++w.missing;return;}
        auto f=std::make_shared<Frame>(tex);
        f->sequence=++nextFrame;
        f->eye=from;
        f->nether=int(local.getDimensionId())==1;
        f->linear=linearBlend;
        f->level=level;f->client=unsigned(client->getClientSubId());f->model=resource;
        f->settings=w.domain.settings;
        auto const range=f->settings.smokePhysicsRange;
        for(auto const& src:w.sources) {
            if(!camp(src.kind) && (src.p-from).sq()>=range*range) continue;
            if((camp(src.kind) && f->settings.smokeCampfire>0) ||
               (fire(src.kind) && (f->settings.volumetric()?f->settings.smokeVolumeFire:f->settings.smokeFire)>0))
                f->managed.push_back(src);
        }
        weather_particles::detail::Lighting light(blocks);
        f->rows.reserve(count);
        for(auto const& p:w.domain.particles()) if(auto l=light({p.p.x,p.p.y,p.p.z}))
            f->rows.push_back({w.domain.forRender(p),l->sky,l->block,l->daylight});
        if(f->settings.volumetric()) {
            auto const stats=w.field.prepare(f->samples,f->rows,f->settings,f->settings.smokeDensity);
            if(f->linear)for(auto& cell:f->samples)cell.alpha=volume::blendAlpha(cell.alpha,true);
            ++w.volumeTicks;w.volumeRetries+=stats.retries;w.volumeCompacts+=stats.compact>0;
            w.peakCells=std::max<uint64_t>(w.peakCells,f->samples.size());
            w.maxCellSize=std::max(w.maxCellSize,stats.spacing);
            std::sort(f->samples.begin(),f->samples.end(),[&](auto const& a,auto const& b){
                return (a.point-from).sq()>(b.point-from).sq();
            });
            f->rows.clear();
        } else std::sort(f->rows.begin(),f->rows.end(),[&](Row const& a,Row const& b){
            return (a.p.p-from).sq()>(b.p.p-from).sq();
        });
        latest.store(std::move(f));
    } catch(std::exception const&) {
        latest.store({});++errors;
        std::lock_guard lock(pendingLock);
        mutedFireBlocks.clear();
    }
}
void render(uintptr_t level,BaseActorRenderContext& ctx) {
    auto const f=latest.load();
    if(!f || f->level!=level || !ctx.mImpl || particles::drawing || !ready(f->texture) ||
        unsigned(ctx.mScreenContext.subClientId)!=f->client || !(ctx.mFrameAlpha>=0 && ctx.mFrameAlpha<=1)) return;
    auto model=f->model.lock();
    if(!model) return;
    auto const& camera=ctx.mImpl->mCameraPosition.get();
    Vec eye{camera.x,camera.y,camera.z};
    if(!valid(eye)) return;
    lastReady=f->sequence;
    if(f->samples.empty() && f->rows.empty()) return;
    static thread_local particles::Build batch;
    batch.faces.clear();
    batch.faces.reserve(f->rows.size());
    double const partial=ctx.mFrameAlpha;
    if(f->settings.volumetric()) volume::append(f->samples,batch,eye,partial);
    else for(auto const& row:f->rows) {
        auto const sprite=appearance(row.p,f->settings,partial);
        if(sprite.alpha<.005f) continue;
        auto n=(eye-sprite.center).unit();
        auto right=(std::abs(n.y)>.999?Vec{0,0,1}:Vec{0,1,0}).cross(n).unit();
        auto up=n.cross(right);
        double const x=(sprite.tile%4u)*32.,y=(sprite.tile/4u)*32.;
        particles::Sprite s{sprite.center,right,up,n,sprite.color,
            sprite.width*.5,sprite.width*.5,std::min(.999f,f->linear?linearOpacity(sprite.alpha,sprite.tile):sprite.alpha),
            {(x+.5)/128.,(y+.5)/128.},{(x+31.5)/128.,(y+31.5)/128.},{},row.sky,row.block};
        if(particles::valid(s)) batch.faces.push_back(s);
    }
    if(batch.faces.empty()) return;
    auto result=particles::submit(ctx.mScreenContext,ctx.mImpl->mCameraTargetPosition.get(),camera,f->texture,model,batch);
    if(result.result==particles::Result::Submitted) {lastShown=f->sequence;++draws;submits+=result.count;}
    else ++errors;
}
}
