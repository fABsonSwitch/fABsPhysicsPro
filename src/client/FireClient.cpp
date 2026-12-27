#include "client/FireClient.h"
#include "Fire.h"
#include "client/BlockDebrisClient.h"
#include "client/WeatherParticles.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include <atomic>
#include <fstream>
#include <nlohmann/json.hpp>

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
    explicit Frame(mce::TexturePtr const& t):texture(t) {}
};
struct World {
    Domain domain;
    native::Terrain terrain;
    uint64_t peak{},missing{},actorTicks{},bodyTicks{},fireTicks{};
};
std::unique_ptr<World> world;
std::atomic<std::shared_ptr<Frame const>> latest{};
std::atomic_uint64_t draws{},quads{},failures{};

bool ready(mce::TexturePtr const& t) {
    auto const& data=t.mClientTexture.get();
    return data && t.mResourceLocationPtr && data->mIsMissingTexture==IsMissingTexture::No &&
           (unsigned(data->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit));
}
}
bool active() {return bool(world);}
bool burnsBodies() {return world && world->domain.settings.burnsBodies();}
uintptr_t levelKey() {
    auto frame=latest.load();
    return frame?frame->level:0;
}
void reset() {
    latest.store({});
    if(!world) return;
    auto& w=*world;
    auto const& n=w.domain.spawned;
    if(w.fireTicks || w.actorTicks || w.bodyTicks || failures) {
        ll::mod::NativeMod::current()->getLogger().info(
            "Fire blockTicks {} actorTicks {} bodyTicks {} flame {} long {} spark {} slow {} ember {} puff {} peak {} draws {} quads {} missing {} errors {}",
            w.fireTicks,w.actorTicks,w.bodyTicks,n[0],n[1],n[2],n[3],n[4],n[5],w.peak,draws.load(),quads.load(),w.missing,failures.load());
    }
    draws=0;quads=0;failures=0;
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
        }
        return true;
    } catch(std::exception const&) {return false;}
}
bool stop() {
    reset();
    world.reset();
    return true;
}

float emberAmount() {return world?world->domain.settings.smokeEmberParticlesAmount:0.f;}
void tick(LocalPlayer& player,Dimension* dim,WeatherConfig const&,WindDomain&,
          std::span<Source const> sources,smoke::Domain const& smokeDomain) {
    if(!world) return;
    try {
        auto client=ll::service::getClientInstance();
        if(!client || client->getLocalPlayer()!=&player || !dim || dim!=&player.getDimension() ||
           !player.getLevel().isClientSide()) {reset();return;}
        auto& w=*world;
        if(sources.empty() && w.domain.particles().empty()) {latest.store({});return;}
        auto const& pos=player.getEyePos();
        auto const& view=client->getCamera().mPosition.get();
        Vec eye{pos.x,pos.y,pos.z},camera{view.x,view.y,view.z};
        if(native::position(camera) && (camera-eye).sq()<=64.) eye=camera;
        auto terrain=w.terrain.begin(dim->getBlockSourceFromMainChunkSource());
        auto solid=[&](Vec p){
            if(!native::position(p)) return true;
            auto& cell=terrain.get(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
            if(!cell.available || cell.fluid.height>0) return true;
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
        w.domain.tick(eye,sources,smokeDomain.settings,int(player.getDimensionId())==1,solid,smokeDomain.embers());
        auto rows=w.domain.particles();
        w.peak=std::max<uint64_t>(w.peak,rows.size());
        if(rows.empty()) {latest.store({});return;}
        auto group=client->getTextureGroup();
        auto model=particles::definition(player);
        if(!group || !model) {latest.store({});++w.missing;return;}
        ResourceLocation const path{Core::PathView("textures/fpp/fire")};
        auto texture=group->getTexture(path,false,std::nullopt,cg::TextureSetLayerType::Color);
        if(!ready(texture)) {latest.store({});++w.missing;return;}
        auto frame=std::make_shared<Frame>(texture);
        frame->level=reinterpret_cast<uintptr_t>(&player.getLevel());
        frame->client=unsigned(client->getClientSubId());
        frame->settings=w.domain.settings;frame->model=model;
        frame->rows.assign(rows.begin(),rows.end());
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
        particles::Sprite sprite{image.center,right,up,normal,image.color,image.width*.5,image.height*.5,image.alpha,
            {(x+.5)/256.,(y+.5)/288.},{(x+31.5)/256.,(y+31.5)/288.},{},15,15};
        if(particles::valid(sprite)) batch.faces.push_back(sprite);
    }
    if(batch.faces.empty()) return;
    auto status=particles::submit(ctx.mScreenContext,ctx.mImpl->mCameraTargetPosition.get(),camera,frame->texture,model,batch);
    if(status.result==particles::Result::Submitted) {++draws;quads+=status.count;}
    else ++failures;
}
}
