#pragma once
#include "BlockDebrisTriangles.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/model/models/DataDrivenModel.h"
#include "mc/client/particlesystem/particle/ParticleRenderData.h"
#include "mc/client/particlesystem/particle/ParticleRenderer.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/actor/ActorResourceDefinition.h"
#include "mc/deps/core/renderer/RenderMaterialInfo.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/file/PathBuffer.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/RenderMaterial.h"
#include "mc/deps/minecraft_renderer/resources/MERSUniformData.h"
#include "mc/deps/minecraft_renderer/resources/PBRTexturePtrs.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/RenderParams.h"
#include "mc/world/actor/animation/AnimationComponent.h"

namespace physics_pro::debris::particles {
using Resource=std::shared_ptr<::ActorResourceDefinition>;
inline Resource definition(Actor const& actor) {
    if(!actor.mAnimationComponent) return {};
    auto const model=actor.mAnimationComponent->mRenderParams->mModel.lock();
    return model?model->mResourceDefinition.lock():Resource{};
}
// The definition only opens the particle path, its textures are not used. A
// spectating or replayed viewer has none, so another actor can supply it.
inline Resource otherDefinition(Actor const& viewer,std::span<Actor* const> actors) {
    unsigned checked=0;
    for(auto* actor:actors) {
        if(++checked>256) break;
        if(!actor || actor==&viewer || !actor->isAlive() || &actor->getDimension()!=&viewer.getDimension()) continue;
        if(auto other=definition(*actor)) return other;
    }
    return {};
}
// Last definition found in this scene, kept across replay seeks. A seek or an
// export clears every effect, and an export may then have no actor to ask.
// Client tick only. Weak, so an unloaded resource is never reused.
inline std::weak_ptr<::ActorResourceDefinition> lastDefinition;
inline Resource definition(Actor const& viewer,std::span<Actor* const> actors,
                           std::weak_ptr<::ActorResourceDefinition> const& held={}) {
    auto found=definition(viewer);
    if(!found) found=held.lock();
    if(!found) found=lastDefinition.lock();
    if(!found) found=otherDefinition(viewer,actors);
    if(found) lastDefinition=found;
    return found;
}

// The pinned SDK does not expose both auxiliary PBR texture types. Ask the
// engine to return a complete, independently owned no-fallback texture record
// directly into a reserved vector slot, then rebind just its typed color map.
// Never shallow-copy a PBRTexturePtrs or construct its opaque fields by hand.
struct EmptyTexture {
    Resource const& resource;
    operator PBRTexturePtrs() const {
        static std::string const key="fabsphysicspro:debris_unbound";
        return ActorResourceDefinition::getActorTexturePtrs(resource,key,false);
    }
};
inline thread_local bool drawing=false;
enum class Result {Submitted,Busy,NoDefinition,NoAtlas,NoMaterial,NoFaces,Unavailable};
struct Stats {
    Result result=Result::Unavailable;
    size_t count{};
    unsigned bodies{},skipped{},approximated{};
    size_t tagged{};
};
inline Stats submit(ScreenContext& screen,Vec3 const& target,Vec3 const& cameraPos,
                    mce::TexturePtr const& atlas,Resource const& resource,Build const& built,float daylight=1.f) {
    auto& stack=screen.camera.worldMatrixStack.get();
    if(drawing || !resource || !atlas.mResourceLocationPtr || !atlas.mClientTexture ||
       built.faces.empty() || stack.stack->empty()) return {Result::Unavailable};
    ParticleRenderData batch{};
    auto& textures=batch.mTexturesList.get();
    textures.reserve(1);
    textures.emplace_back(EmptyTexture{resource});
    textures.front().mColorTexture.get()=atlas;
    batch.mTexturesMap->emplace(HashedString(atlas.mResourceLocationPtr->mPath->value),ushort(0));
    auto& materials=batch.mMaterialsList.get();
    materials.reserve(2);
    auto& group=mce::RenderMaterialGroup::common();
    for(auto name:{"particles_alpha","particles_blend"}) {
        auto& mat=materials.emplace_back(group,HashedString(name));
        auto const& info=mat.mRenderMaterialInfoPtr;
        if(!info || !info->mPtr || info->mHashedName->getString()!=name) return {Result::NoMaterial};
        batch.mMaterialsMap->emplace(HashedString(name),ushort(materials.size()-1));
    }
    auto& rows=batch.mParticles.get();
    rows.reserve(built.faces.size());
    batch.mMERSUniforms->resize(built.faces.size());
    auto const& identity=stack.top();
    auto axis=[](Vec v){return glm::vec4(float(v.x),float(v.y),float(v.z),0.f);};
    size_t tagged=0;
    for(auto const& s:built.faces) {
        ParticleRenderData::ParticleData p{.mCustomOrientation=identity};
        p.mWorldPos.get()=Vec3{float(s.center.x),float(s.center.y),float(s.center.z)};
        p.mParticleDirection.get()=Vec3{float(s.normal.x),float(s.normal.y),float(s.normal.z)};
        p.mColor.get()=mce::Color(float(s.color.x),float(s.color.y),float(s.color.z),float(s.alpha));
        p.mLightColor.get()=mce::Color(daylight,daylight,daylight,1.f);
        p.mAmbientLighting->sky->mValue=s.sky;
        p.mAmbientLighting->block->mValue=s.blockLight;
        p.mUV0.get()=Vec2{float(s.lo.u),float(s.lo.v)};
        p.mUV1.get()=Vec2{float(s.hi.u),float(s.hi.v)};
        p.mSize.get()=Vec2{float(s.halfWidth),float(s.halfHeight)};
        p.mRandomNumbers.get()={0.f,0.f,0.f,0.f};
        p.mRotation=0;
        p.mTextureIdx=0;
        p.mMaterialIdx=s.alpha<1.?1:0;
        if(s.marker[0]) {
            ++tagged;
            auto const& m=s.marker;
            p.mColor.get()=mce::Color(m[0]/255.f,m[1]/255.f,m[2]/255.f,m[3]/255.f);
        }
        p.mFaceCameraMode=ParticleRenderData::FaceCameraMode::EmitterTransformXY;
        p.mCustomOrientation->_m.get()=glm::mat4(axis(s.right),axis(s.up),axis(s.normal),glm::vec4(0,0,0,1));
        p.mParticleType=0;
        rows.push_back(p);
    }
    // A fresh instance owns its own bucket map. Direct re-entry traverses
    // the native particle entry point with the caller's original data intact.
    struct Scope {Scope(){drawing=true;} ~Scope(){drawing=false;}} guard;
    ParticleRenderer renderer{};
    renderer.renderParticles(screen,target,cameraPos,batch);
    return {Result::Submitted,rows.size(),built.bodies,built.skipped,built.approximated,tagged};
}
inline Stats render(ScreenContext& screen,Vec3 const& target,Vec3 const& cameraPos,
                    mce::TexturePtr const& atlas,Resource const& resource,
                    std::span<draw::Instance const> instances,std::span<draw::Skin const> skins,
                    double partial,bool strips=false,bool nether=false,bool taggedPack=false) {
    if(drawing || screen.isDrawingUI || screen.isDrawingFirstPersonObjects || screen.isCapturingPanorama)
        return {Result::Busy};
    if(!resource) return {Result::NoDefinition};
    if(!atlas.mClientTexture || !atlas.mResourceLocationPtr ||
       atlas.mResourceLocationPtr->mPath->value!="atlas.terrain") return {Result::NoAtlas};
    auto& stack=screen.camera.worldMatrixStack.get();
    if(stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f)) return {Result::Unavailable};
    auto const built=taggedPack && !nether ? triangles::prepareTagged(instances,skins,partial) :
                                             prepare(instances,skins,partial,strips,faceCap,nether);
    if(built.faces.empty()) return {Result::NoFaces,0,0,built.skipped};
    return submit(screen,target,cameraPos,atlas,resource,built);
}
}
