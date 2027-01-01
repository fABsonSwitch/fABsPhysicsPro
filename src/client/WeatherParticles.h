#pragma once
#include "WeatherView.h"
#include "PlaybackClient.h"
#include "ReplayWeather.h"
#include "BlockDebrisParticles.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/dimension/Dimension.h"
#include <atomic>
#include <sstream>

namespace physics_pro::weather_particles {
namespace detail {
inline constexpr char asset[]="textures/fpp/precipitation";
struct Frame {
    uintptr_t level{};
    unsigned client{};
    std::weak_ptr<::ActorResourceDefinition> resource;
    mce::TexturePtr texture;
    std::vector<Row> rows;
    std::optional<replay::WeatherSample> sample;
    explicit Frame(mce::TexturePtr const& tex):texture(tex) {}
};
inline std::atomic<std::shared_ptr<Frame const>> latest{};
inline std::atomic_uint64_t published{},calls{},batches{},drawn{},textureMiss{},pending{},noModel{},
                            skipped{},unavailable{},rejected{},reads{},errors{},hidden{},unculled{};
inline std::atomic_size_t peak{};
inline bool textureReady(mce::TexturePtr const& tex) {
    auto const& data=tex.mClientTexture.get();
    if(!data || !tex.mResourceLocationPtr || data->mIsMissingTexture!=IsMissingTexture::No) {
        ++textureMiss;return false;
    }
    if(!(unsigned(data->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit))) {
        ++pending;return false;
    }
    return true;
}

// Cache loaded-column checks and repeated cell reads for this tick only.
struct Lighting {
    struct Chunk {int x{},z{};bool found{},loaded{};};
    struct Cell {int x{},y{},z{};bool found{};Light sample{};};
    BlockSource& source;
    int low,high;
    std::array<Chunk,16> chunks{};
    std::vector<Cell> cells;
    uint64_t samples=0;
    explicit Lighting(BlockSource& blocks)
        :source(blocks),low(blocks.getMinHeight()),high(blocks.getMaxHeight()),cells(4096) {}
    std::optional<Light> operator()(Vector p) {
        int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
        if(y<low || y>=high) return {};
        auto& cell=cells[(unsigned(x)&15u)|((unsigned(y)&15u)<<4)|((unsigned(z)&15u)<<8)];
        if(cell.found && cell.x==x && cell.y==y && cell.z==z) return cell.sample;
        BlockPos const at{x,y,z};
        int const cx=x>>4,cz=z>>4;
        auto& area=chunks[(unsigned(cx)&3u)|((unsigned(cz)&3u)<<2)];
        if(!area.found || area.x!=cx || area.z!=cz)
            area={cx,cz,true,source.hasChunksAt(at,0,false)};
        if(!area.loaded) return {};
        auto const pair=source.getBrightnessPair(at);
        cell={x,y,z,true,{pair.sky->mValue,pair.block->mValue,source.getBrightness(at)}};
        ++samples;
        return cell.sample;
    }
};
}
inline void clear() {detail::latest.store({});}
inline uintptr_t levelKey() {
    auto f=detail::latest.load();
    return f?f->level:0;
}

// Client tick only. A null scene is a resource availability check. The
// published frame does not alias any of the caller's arrays or solver state.
inline bool publish(LocalPlayer& player,WeatherScene const* scene,PlaybackState const& state,bool& needsModel) {
    needsModel=false;
    auto fail=[](){clear();return false;};
    try {
        auto client=ll::service::getClientInstance();
        if(!client || client->getLocalPlayer()!=&player || !player.getLevel().isClientSide()) return fail();
        auto group=client->getTextureGroup();
        if(!group) {++detail::textureMiss;return fail();}
        auto const key=reinterpret_cast<uintptr_t>(&player.getLevel());
        ResourceLocation const path{Core::PathView(detail::asset)};
        auto tex=group->getTexture(path,false,std::nullopt,cg::TextureSetLayerType::Color);
        if(!detail::textureReady(tex)) return fail();
        // First person and replay cameras can lack an avatar. The particle
        // path only needs a live material definition, never the avatar skin.
        auto old=detail::latest.load();
        auto model=debris::particles::definition(player,{},
            old && old->level==key ? old->resource : std::weak_ptr<::ActorResourceDefinition>{});
        if(!model) {needsModel=true;++detail::noModel;return fail();}
        // Never replace the last complete frame with an empty probe while
        // the simulation thread is still building the next batch.
        if(!scene)return true;
        auto f=std::make_shared<detail::Frame>(tex);
        if(state.flags&PLAYBACK_STATE_REPLAY_ACTIVE)
            f->sample=replay::WeatherSample{state.seekGeneration,state.currentTick};
        f->level=key;f->client=unsigned(client->getClientSubId());f->resource=model;
        {
            detail::Lighting light(player.getDimension().getBlockSourceFromMainChunkSource());
            auto const prior=old && old->level==key ? std::span<Row const>{old->rows} : std::span<Row const>{};
            if(!collect(f->rows,*scene,light,prior)) {++detail::rejected;return fail();}
            detail::reads+=light.samples;
            detail::skipped+=size_t(scene->liveCount())-f->rows.size();
            // An empty resource probe is valid. A populated simulation with
            // no drawable rows must not suppress the game's own rain.
            if(f->rows.empty()) return fail();
            detail::peak.store(std::max(detail::peak.load(),f->rows.size()));
        }
        ++detail::published;
        detail::latest.store(std::move(f));
        return true;
    } catch(std::exception const&) {++detail::errors;return fail();}
}

// The existing modern particle callback calls this once, after forwarding
// its own batch. It shares the debris recursion guard and installs no hook.
inline void render(ScreenContext& screen,Vec3 const& target,Vec3 const& cameraPos,
                   float partial,uintptr_t expectedLevel,replay::ReplayDrawClock& clock) {
    auto f=detail::latest.load();
    if(!f || f->rows.empty() || debris::particles::drawing) return;
    ++detail::calls;
    if((expectedLevel && expectedLevel!=f->level) || unsigned(screen.subClientId)!=f->client ||
       screen.isDrawingUI || screen.isCapturingPanorama || screen.isDrawingFirstPersonObjects ||
       screen.tessellator.mTessellating) {++detail::unavailable;return;}
    if(f->sample) {
        auto const fraction=f->sample->fraction(clock.get(),partial);
        if(!fraction){++detail::unavailable;return;}
        partial=*fraction;
    } else if(!(partial>=0 && partial<=1)) {++detail::unavailable;return;}
    try {
        Vector const eye{cameraPos.x,cameraPos.y,cameraPos.z};
        auto resource=f->resource.lock();
        auto& stack=screen.camera.worldMatrixStack.get();
        if(!resource || stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f) ||
           !std::isfinite(eye.x+eye.y+eye.z) || !detail::textureReady(f->texture)) {
            ++detail::unavailable;return;
        }
        ParticleRenderData batch{};
        auto& textures=batch.mTexturesList.get();
        textures.reserve(1);
        textures.emplace_back(debris::particles::EmptyTexture{resource});
        textures.front().mColorTexture.get()=f->texture;
        batch.mTexturesMap->emplace(HashedString(detail::asset),ushort(0));
        auto& materials=batch.mMaterialsList.get();
        auto& mat=materials.emplace_back(mce::RenderMaterialGroup::common(),HashedString("particles_blend"));
        auto const& info=mat.mRenderMaterialInfoPtr;
        if(!info || !info->mPtr || info->mHashedName->getString()!="particles_blend") {
            ++detail::unavailable;return;
        }
        batch.mMaterialsMap->emplace(HashedString("particles_blend"),ushort(0));
        auto& rows=batch.mParticles.get();
        rows.reserve(std::min(batchLimit,f->rows.size()));
        auto const& identity=stack.top();
        auto axis=[](Axis v){return glm::vec4(v.x,v.y,v.z,0.f);};
        struct Guard {
            Guard() {debris::particles::drawing=true;}
            ~Guard() {debris::particles::drawing=false;}
        } guard;
        // The matrices of this very draw. An unusual camera draws every row.
        View view;
        auto& looking=screen.camera.viewMatrixStack.get();
        auto& lens=screen.camera.projectionMatrixStack.get();
        if(!looking.stack->empty() && !lens.stack->empty()) {
            glm::mat4 const v=*looking.top()._m,p=*lens.top()._m;
            view=View(&v[0][0],&p[0][0],eye);
        }
        if(!view) ++detail::unculled;
        size_t submitted=0;
        visit(f->rows,eye,partial,view,[&](Row const& r,Pose const& pose) {
                auto const& basis=pose.basis;
                auto const& center=pose.world;
                ParticleRenderData::ParticleData p{.mCustomOrientation=identity};
                p.mWorldPos.get()=Vec3{float(center.x),float(center.y),float(center.z)};
                p.mParticleDirection.get()=Vec3{basis.normal.x,basis.normal.y,basis.normal.z};
                auto channel=[&](unsigned n){return float((r.argb>>n)&255)/255.f;};
                p.mColor.get()=mce::Color(channel(16),channel(8),channel(0),channel(24));
                float const light=r.light.daylight;
                p.mLightColor.get()=mce::Color(light,light,light,1.f);
                p.mAmbientLighting->sky->mValue=r.light.sky;
                p.mAmbientLighting->block->mValue=r.light.block;
                p.mUV0.get()=Vec2{r.u0,r.v0};
                p.mUV1.get()=Vec2{r.u1,r.v1};
                p.mSize.get()=Vec2{r.size,r.size};
                p.mRandomNumbers.get()={0.f,0.f,0.f,0.f};
                p.mRotation=0;p.mTextureIdx=0;p.mMaterialIdx=0;p.mParticleType=0;
                p.mFaceCameraMode=ParticleRenderData::FaceCameraMode::RotateXYZ;
                if(r.kind==FPP_RAIN) {
                    p.mFaceCameraMode=ParticleRenderData::FaceCameraMode::EmitterTransformXY;
                    p.mCustomOrientation->_m.get()=glm::mat4(axis(basis.right),axis(basis.up),
                                                              axis(basis.normal),glm::vec4(0,0,0,1));
                }
                rows.push_back(p);
        },[&](size_t count) {
            batch.mMERSUniforms->resize(count);
            ParticleRenderer renderer{};
            renderer.renderParticles(screen,target,cameraPos,batch);
            rows.clear();
            ++detail::batches;detail::drawn+=count;submitted+=count;
        });
        detail::hidden+=f->rows.size()-submitted;
    } catch(std::exception const&) {++detail::errors;}
}

inline std::string diagnostics() {
    std::ostringstream out;
    auto f=detail::latest.load();
    out<<" [weatherBatch frames="<<detail::published<<" current="<<(f?f->rows.size():0)
       <<" peak="<<detail::peak<<" calls="<<detail::calls<<" batches="<<detail::batches
       <<" drawn="<<detail::drawn<<" hidden="<<detail::hidden
       <<" unculled="<<detail::unculled<<" lightReads="<<detail::reads<<" skipped="<<detail::skipped
       <<" missing="<<detail::textureMiss<<" pending="<<detail::pending<<" noModel="<<detail::noModel
       <<" unavailable="<<detail::unavailable<<" rejected="<<detail::rejected<<" errors="<<detail::errors<<']';
    return out.str();
}
}
