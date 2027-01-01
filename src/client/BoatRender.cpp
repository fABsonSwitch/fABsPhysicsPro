#include "client/ClientPhysics.h"
#include "client/BoatRender.h"
#include "client/WaterPick.h"
#include "client/CameraWater.h"
#ifdef LL_PLAT_C
#include "BoatPoseApi.h"
#include "BoatRegistry.h"
#include "Wake.h"
#include "RiderPose.h"
#include "mc/entity/systems/VanillaOffsetSystem.h"
#include <glm/gtc/type_ptr.hpp>
#include "ll/api/memory/Hook.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/actor/ActorRenderDispatcher.h"
#include "mc/client/renderer/actor/v2/DataDrivenRendererV2.h"
#include "mc/deps/minecraft_renderer/game/ShadowContext.h"
#include "mc/deps/core/math/Vec2.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/ActorType.h"
#include "mc/world/level/Level.h"
#include <glm/gtc/matrix_transform.hpp>
#include <atomic>
#include "mc/client/renderer/actor/ActorRenderer.h"
#include "mc/client/renderer/actor/ActorRenderData.h"
#include "ll/api/Versions.h"
#include <cstring>
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <numbers>
#include <thread>

namespace physics_pro {
namespace {
std::mutex lifecycle;
bool drawLive{},cameraLive{},riderLive{};
std::atomic_bool active{};
std::atomic<BoatRenderMode> mode{BoatRenderMode::Observe};
std::atomic_uint running{};
std::atomic<std::uint64_t> riders{},riderTilts{},cameraLifts{};
std::atomic<std::uint64_t> boats{},chests{},poses{},relative{},identities{},shifted{},tilted{};

struct InFlight {
    InFlight() {++running;}
    ~InFlight() {--running;}
};

bool same(Vec3 const& a,Vec3 const& b) {
    return a.x==b.x && a.y==b.y && a.z==b.z;
}
bool finitePosition(Vec3 const& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Draw positions may be world or camera-relative. Permit rotation only when
// the incoming arguments also match this frame's interpolated anchor.
bool relativeOrigin(BaseActorRenderContext& ctx,Actor& actor,Vec3 const& target,Vec3 const& pos,
                    glm::vec3& origin) {
    Vec3 const world=actor.getInterpolatedPosition(ctx.mFrameAlpha);
    Vec3 const& camera=ctx.mImpl->mCameraPosition;
    if(!finitePosition(world) || !finitePosition(camera)) return false;
    Vec3 const delta{world.x-camera.x,world.y-camera.y,world.z-camera.z};
    // The world dispatcher can supply an unspecified target (three NaNs).
    bool const unspecified=std::isnan(target.x) && std::isnan(target.y) && std::isnan(target.z);
    // Camera smoothing affects both hulls and passengers. Their actual draw
    // positions share the same camera origin within this pass.
    if(unspecified) {
        if(!rider::seatDraw({pos.x,pos.y,pos.z},{delta.x,delta.y,delta.z})) return false;
        origin={pos.x,pos.y,pos.z};
        return true;
    }
    if(!finitePosition(delta) || !same(target,camera) || (!same(pos,world) && !same(pos,delta))) return false;
    origin={delta.x,delta.y,delta.z};
    return true;
}

glm::mat4 hullTransform(glm::vec3 pivot,float yaw,FppBoatPoseV1 const& pose) {
    // v190b subtracts float PI from yaw in degrees *before* converting to
    // radians. Preserve this unusual order separately from the hull sampler.
    float const angle=float(-double(yaw-std::numbers::pi_v<float>)*std::numbers::pi/180.);
    float const fx=float(std::sin(double(angle))),fz=float(std::cos(double(angle)));
    auto matrix=glm::translate(glm::mat4(1.f),pivot);
    matrix=glm::rotate(matrix,-float(pose.roll),glm::vec3{fx,0.f,fz});
    matrix=glm::rotate(matrix, float(pose.pitch),glm::vec3{fz,0.f,-fx});
    return glm::translate(matrix,-pivot);
}

using RenderWithPosition=void (ActorRenderDispatcher::*)(
    BaseActorRenderContext&,Actor&,Vec3 const&,Vec3 const&,Vec2 const&,bool);

bool stockHull(Actor const& actor) {
    auto const type=actor.getEntityTypeId();
    return type==ActorType::BoatRideable || type==ActorType::ChestBoatRideable;
}
bool registeredHull(Actor const& actor) {
    return hasCustomBoats() && customBoat(actor.getTypeName());
}
bool hull(Actor const& actor) {
    return stockHull(actor) || registeredHull(actor);
}

// LL 26.60.14 x64 MSVC layout report for ActorRenderer: 360 bytes,
// renderWaterHole at slot 6, zero this adjustment. Use only the live
// renderer belonging to a supported hull, preserving its native mesh.
static_assert(sizeof(ActorRenderer)==360);
std::array<std::atomic<std::uintptr_t>,2> pendingMasks{};
std::array<std::thread::id,2> maskOwner{};
std::atomic_uint preparedMasks{};
std::atomic<std::uint64_t> maskDraws{},maskShifts{};
std::uintptr_t regularTarget{},chestTarget{};
bool regularHooked{},chestHooked{};

void discoverMask(ActorRenderDispatcher& dispatcher,Actor& actor,bool chest) {
    auto& pending=pendingMasks[chest];
    if(pending.load()) return;
    auto const renderer=dispatcher._getRenderer(actor);
    if(!renderer || !renderer->mHasWaterHole) return;
    auto const v=ll::getLoaderVersion();
    if(v.major!=26 || v.minor!=60 || v.patch!=14 ||
       ll::memory::getVtableIndex(&ActorRenderer::renderWaterHole).value_or(6)!=6) return;
    void const* table=nullptr;
    std::memcpy(&table,static_cast<void const*>(renderer.get()),sizeof(table));
    if(!table) return;
    std::array<std::uintptr_t,7> slots{};
    std::memcpy(slots.data(),table,sizeof(slots));
    if(!slots[6] || std::find(slots.begin(),slots.begin()+6,slots[6])!=slots.begin()+6) return;
    std::lock_guard lock(lifecycle);
    if(!active || pending.load()) return;
    maskOwner[chest]=std::this_thread::get_id();
    pending.store(slots[6]);
    preparedMasks.fetch_or(1u<<chest);
}

template<class Draw>
void maskDraw(BaseActorRenderContext& ctx,ActorRenderData& data,Draw draw) {
    InFlight guard;
    ++maskDraws;
    auto* a=data.mActor;
    auto const requested=mode.load();
    if(!active || controls::paused() || requested==BoatRenderMode::Observe || !a || !stockHull(*a) || !a->isInWorld() ||
       !a->hasRuntimeID() || !ctx.mImpl || ctx.mIsRenderingOnMap || data.mIsInUI ||
       !(ctx.mFrameAlpha>=0.f && ctx.mFrameAlpha<=1.f)) return draw();
    auto const* api=fABsPhysicsPro_GetBoatPoseApi(FPP_BOAT_POSE_ABI_V1);
    FppBoatPoseV1 pose{};
    if(!api || !api->read(a->getRuntimeID().rawID,ctx.mFrameAlpha,&pose)) return draw();
    Vec3 const& pos=data.position;
    auto const p=a->getInterpolatedPosition(ctx.mFrameAlpha);
    Vec3 const& c=ctx.mImpl->mCameraPosition;
    if(!rider::seatDraw({pos.x,pos.y,pos.z},{p.x-c.x,p.y-c.y,p.z-c.z})) return draw();
    auto& stack=ctx.mScreenContext.camera.worldMatrixStack.get();
    if(stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f)) return draw();
    float const raised=pos.y+float(pose.y_offset);
    if(!std::isfinite(raised)) return draw();
    auto matrix=glm::mat4(1.f);
    if(requested==BoatRenderMode::Tilt) {
        auto const v=a->getViewVector(ctx.mFrameAlpha);
        auto const yaw=float(std::atan2(-double(v.x),double(v.z))*180./std::numbers::pi);
        matrix=hullTransform({pos.x,raised+.375f,pos.z},stockBoatHeading(yaw),pose);
    }
    for(int i=0;i<4;i++) for(int j=0;j<4;j++) if(!std::isfinite(matrix[i][j])) return draw();
    auto const scope=stack.push(false);
    *stack.getTop()._m=matrix;
    // The native water pass can reconstruct translation from the draw data.
    // Shift this draw only, keeping the actor and subsequent passes intact.
    struct Restore {float& y;float old;~Restore(){y=old;}} restore{data.position->y,pos.y};
    data.position->y=raised;
    ++maskShifts;
    draw();
}

LL_TYPE_INSTANCE_HOOK(RegularMask,ll::memory::HookPriority::Normal,ActorRenderer,regularTarget,
                      void,BaseActorRenderContext& ctx,ActorRenderData& data) {
    maskDraw(ctx,data,[&]{origin(ctx,data);});
}
LL_TYPE_INSTANCE_HOOK(ChestMask,ll::memory::HookPriority::Normal,ActorRenderer,chestTarget,
                      void,BaseActorRenderContext& ctx,ActorRenderData& data) {
    maskDraw(ctx,data,[&]{origin(ctx,data);});
}

// Request Bedrock's per-actor draw path only when the mount has an active
// render pose. The batched path does not see the rider's world transform.
LL_TYPE_INSTANCE_HOOK(
    SeatDraw,ll::memory::HookPriority::Normal,DataDrivenRendererV2,
    &DataDrivenRendererV2::tryAddActor,bool,Actor& actor,
    std::shared_ptr<ActorRenderer> const& renderer,ShadowContext shadow
) {
    InFlight guard;
    if(active.load() && !controls::paused() && mode.load()!=BoatRenderMode::Observe && actor.isInWorld()) {
        auto* vehicle=actor.getVehicle();
        // Registered data-driven hulls need the same unbatched draw path as riders.
        if(!stockHull(actor) && registeredHull(actor)) vehicle=&actor;
        if(vehicle && vehicle->hasRuntimeID() && hull(*vehicle)) {
            auto const* api=fABsPhysicsPro_GetBoatPoseApi(FPP_BOAT_POSE_ABI_V1);
            FppBoatPoseV1 p{};
            if(api && api->read(vehicle->getRuntimeID().rawID,1.f,&p)) return false;
        } else if(!hull(actor) && (entityLift(actor,1.f)!=0.f || entityLift(actor,0.f)!=0.f)) return false;
    }
    return origin(actor,renderer,shadow);
}

LL_STATIC_HOOK(BoatCamera,ll::memory::HookPriority::Normal,&VanillaOffsetSystem::getCameraPosition,
               ::Vec3,::Actor const& actor,float alpha) {
    InFlight guard;
    auto eye=origin(actor,alpha);
    if(evaluatingWaterPick()) return eye;
    if(!active.load() || controls::paused() || mode.load()==BoatRenderMode::Observe || !actor.isInWorld() ||
       !(alpha>=0.f && alpha<=1.f)) return eye;
    float const dy=entityLift(actor,alpha);
    if(dy!=0.f && std::isfinite(dy)) {
        eye.y+=dy;
        ++cameraLifts;
    }
    return eye;
}

LL_TYPE_INSTANCE_HOOK(
    BoatDraw,ll::memory::HookPriority::Normal,ActorRenderDispatcher,
    static_cast<RenderWithPosition>(&ActorRenderDispatcher::render),void,
    BaseActorRenderContext& ctx,Actor& actor,Vec3 const& target,Vec3 const& pos,Vec2 const& rot,bool ignoreLighting
) {
    InFlight guard;
    auto draw=[&](Vec3 const& at){origin(ctx,actor,target,at,rot,ignoreLighting);};
    if(!active.load() || controls::paused()) return draw(pos);
    auto const type=actor.getEntityTypeId();
    if(stockHull(actor) && actor.isInWorld()) discoverMask(*this,actor,type==ActorType::ChestBoatRideable);
    Actor* vehicle=nullptr;
    if(type==ActorType::BoatRideable) ++boats;
    else if(type==ActorType::ChestBoatRideable) ++chests;
    else if(!actor.isInWorld() || !registeredHull(actor)) {
        if(!actor.isInWorld()) return draw(pos);
        vehicle=actor.getVehicle();
        if(!vehicle || !hull(*vehicle)) {
            if(mode.load()==BoatRenderMode::Observe || !ctx.mIsOnScreen || ctx.mIsRenderingOnMap ||
               !ctx.mImpl || !actor.getLevel().isClientSide() || !finitePosition(pos) ||
               (same(pos,Vec3{0,0,0}) && same(target,Vec3{0,0,0}))) return draw(pos);
            float const dy=entityLift(actor,ctx.mFrameAlpha);
            if(!dy || !std::isfinite(dy)) return draw(pos);
            return draw(Vec3{pos.x,pos.y+dy,pos.z});
        }
        ++riders;
    }

    if(!ctx.mIsOnScreen || ctx.mIsRenderingOnMap || !ctx.mImpl ||
       !actor.isInWorld() || !actor.getLevel().isClientSide() || !finitePosition(pos) ||
       !std::isfinite(rot.y) || !(ctx.mFrameAlpha>=0.f && ctx.mFrameAlpha<=1.f)) return draw(pos);
    auto const* api=fABsPhysicsPro_GetBoatPoseApi(FPP_BOAT_POSE_ABI_V1);
    FppBoatPoseV1 pose{};
    auto& source=vehicle?*vehicle:actor;
    if(!api || !source.hasRuntimeID() || !api->read(source.getRuntimeID().rawID,ctx.mFrameAlpha,&pose) ||
       !std::isfinite(pose.y_offset) || !std::isfinite(pose.pitch) || !std::isfinite(pose.roll)) return draw(pos);
    ++poses;
    auto const selected=mode.load();
    // This is a private copy passed to this invocation only. Never touch
    // actor components, camera position, collision boxes, level or packets.
    Vec3 const at{pos.x,pos.y+float(pose.y_offset),pos.z};
    if(!finitePosition(at)) return draw(pos);
    bool const observe=selected==BoatRenderMode::Observe;
    if(vehicle && same(pos,Vec3{0,0,0}) && same(target,Vec3{0,0,0})) return draw(pos);
    if(selected==BoatRenderMode::Heave) {if(at.y!=pos.y) ++shifted; return draw(at);}
    glm::vec3 anchor{};
    if(!relativeOrigin(ctx,actor,target,pos,anchor)) return draw(observe || vehicle?pos:at);
    if(!observe && at.y!=pos.y) ++shifted;
    ++relative;
    auto& stack=ctx.mScreenContext.camera.worldMatrixStack.get();
    if(stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f)) return draw(observe?pos:at);
    ++identities;
    if(observe) return draw(pos);
    if(pose.roll==0. && pose.pitch==0.) return draw(at);
    if(vehicle) {
        float const alpha=ctx.mFrameAlpha;
        auto const p=actor.getInterpolatedPosition(alpha);
        auto const b=vehicle->getInterpolatedPosition(alpha);
        auto const v=vehicle->getViewVector(alpha);
        auto const yaw=float(std::atan2(-double(v.x),double(v.z))*180./std::numbers::pi);
        auto const t=rider::transform(pose,{anchor.x,anchor.y,anchor.z},
            {p.x,p.y,p.z},{b.x,b.y,b.z},actor.getInterpolatedBodyYaw(alpha),stockHull(*vehicle)?stockBoatHeading(yaw):yaw);
        if(!t) return draw(at);
        auto const scope=stack.push(false);
        *stack.getTop()._m=glm::make_mat4(t->matrix.data());
        ++riderTilts;
        return draw(pos);
    }

    // The private draw position already includes heave. Move the rotation
    // pivot by the same amount to avoid rotating the vertical displacement.
    anchor.y+=float(pose.y_offset)+0.375f;
    auto const transform=hullTransform(anchor,stockHull(actor)?stockBoatHeading(rot.y):rot.y,pose);
    for(int c=0;c<4;++c) for(int r=0;r<4;++r)
        if(!std::isfinite(transform[c][r])) return draw(at);
    auto const scope=stack.push(false);
    *stack.getTop()._m=transform;
    ++tilted;
    draw(at);
    // MatrixStackRef pops on scope exit, including C++ unwinding.
}
} // namespace

void updateBoatMasks() {
    if(!preparedMasks.load() || !active || running.load()) return;
    std::lock_guard lock(lifecycle);
    if(!active || running.load()) return;
    // The client tick is between render passes. Only register on the thread
    // that drew this hull. Suspending unrelated workers here can stop a
    // heap owner while the loader itself is waiting for that heap.
    for(unsigned i=0;i<2;++i) {
        if(!(preparedMasks.load() & (1u<<i)) || maskOwner[i]!=std::this_thread::get_id()) continue;
        auto const target=pendingMasks[i].load();
        preparedMasks.fetch_and(~(1u<<i));
        if(!target || target==regularTarget || target==chestTarget) continue;
        if(i==0) {
            regularTarget=target;
            regularHooked=RegularMask::hook(false)>=0;
            if(!regularHooked) regularTarget=0;
        } else {
            chestTarget=target;
            chestHooked=ChestMask::hook(false)>=0;
            if(!chestHooked) chestTarget=0;
        }
    }
}

bool enableBoatRender(BoatRenderMode requested) {
    if(requested!=BoatRenderMode::Observe && requested!=BoatRenderMode::Heave &&
       requested!=BoatRenderMode::Tilt) return false;
    std::lock_guard lock(lifecycle);
    if(drawLive || cameraLive || riderLive) {
        if(!active.load()) return false;
        mode=requested;
        return true;
    }
    if(running.load()) return false;
    boats=0;chests=0;poses=0;relative=0;identities=0;shifted=0;tilted=0;
    riders=0;riderTilts=0;cameraLifts=0;
    maskDraws=0;maskShifts=0;
    mode=requested;
    drawLive=BoatDraw::hook()>=0;
    if(drawLive) cameraLive=BoatCamera::hook()>=0;
    if(cameraLive) riderLive=SeatDraw::hook()>=0;
    if(!riderLive) {
        if(cameraLive && BoatCamera::unhook()) cameraLive=false;
        if(drawLive && BoatDraw::unhook()) drawLive=false;
        return false;
    }
    active=true;
    return true;
}

bool disableBoatRender() {
    std::lock_guard lock(lifecycle);
    active=false;
    if(running.load()) return false;
    if(regularHooked && !RegularMask::unhook()) return false;
    regularHooked=false;
    if(chestHooked && !ChestMask::unhook()) return false;
    chestHooked=false;
    regularTarget=chestTarget=0;
    preparedMasks=0;
    maskOwner={};
    for(auto& candidate:pendingMasks) candidate.store(0);
    if(riderLive && !SeatDraw::unhook()) return false;
    riderLive=false;
    if(cameraLive && !BoatCamera::unhook()) return false;
    cameraLive=false;
    if(drawLive && !BoatDraw::unhook()) return false;
    drawLive=false;
    return !running.load();
}

BoatRenderStats boatRenderStats() {
    return {boats.load(),chests.load(),poses.load(),relative.load(),identities.load(),shifted.load(),tilted.load(),
            riders.load(),riderTilts.load(),cameraLifts.load(),maskDraws.load(),maskShifts.load(),preparedMasks.load()};
}
} // namespace physics_pro
#endif
