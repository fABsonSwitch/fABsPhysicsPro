#include "client/HardwareSigns.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/blockactor/HangingSignRenderer.h"
#include "mc/client/renderer/blockactor/BlockActorRenderData.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/deps/minecraft_renderer/resources/OffscreenCaptureDescription.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include <atomic>

namespace physics_pro::hardware::client {
namespace {
std::atomic<std::shared_ptr<SignFrame const>> frame;
std::atomic_uint pending{};
std::atomic_uint64_t matched{},transformed{},badView{},badStack{};
bool hooked{};
LL_TYPE_INSTANCE_HOOK(SignPass,ll::memory::HookPriority::Normal,HangingSignRenderer,
    &HangingSignRenderer::$render,void,BaseActorRenderContext& ctx,BlockActorRenderData& data) {
    struct Guard {Guard(){++pending;} ~Guard(){--pending;}} guard;
    auto current=frame.load();
    if(!current || !ctx.mImpl || !ctx.mIsOnScreen || ctx.mIsRenderingOnMap ||
       ctx.mImpl->mOffscreenCaptureDescription->index()!=0 || data.actorRenderMetadata->mIsItem ||
       current->dimension!=reinterpret_cast<uintptr_t>(&data.renderSource.getDimension())) return origin(ctx,data);
    auto const& p=data.worldPosition.get();
    auto const it=current->poses.find({p.x,p.y,p.z});
    if(it==current->poses.end()) return origin(ctx,data);
    ++matched;
    auto& stack=ctx.mScreenContext.camera.worldMatrixStack.get();
    if(stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f)) {
        ++badStack;return origin(ctx,data);
    }
    auto const& eye=ctx.mImpl->mCameraPosition.get();
    Vec const camera{eye.x,eye.y,eye.z};
    Vec const block{double(p.x),double(p.y),double(p.z)};
    auto const& rp=data.renderPosition;
    Vec const pos{rp.x,rp.y,rp.z};
    auto transform=capture::transform(it->second,data.block.mSerializationIdHash,ctx.mFrameAlpha,camera);
    if(!transform || !((block-camera-pos).sq()<1.e-4)) {
        ++badView;return origin(ctx,data);
    }
    auto axis=[](Vec v,float w){return glm::vec4(float(v.x),float(v.y),float(v.z),w);};
    auto const q=transform->rotation;
    glm::mat4 const matrix{axis(q.apply({1,0,0}),0),axis(q.apply({0,1,0}),0),
                           axis(q.apply({0,0,1}),0),axis(transform->translation,1)};
    // Keep stock board, straps, glyphs, editing overlays and materials in one
    // native call. MatrixStackRef restores the previous matrix on return.
    auto const scope=stack.push(false);
    *stack.getTop()._m=matrix;
    ++transformed;
    origin(ctx,data);
}
} // namespace
void publishSigns(std::shared_ptr<SignFrame const> next) {frame.store(std::move(next));}
bool enableSigns() {
    if(!hooked) hooked=SignPass::hook()>=0;
    return hooked;
}
bool disableSigns() {
    frame.store({});
    if(hooked && !SignPass::unhook()) return false;
    if(hooked) ll::mod::NativeMod::current()->getLogger().info(
        "Hanging sign calls {} transformed {} skippedView {} skippedStack {}",
        matched.load(),transformed.load(),badView.load(),badStack.load());
    hooked=false;
    return pending.load()==0;
}
} // namespace physics_pro::hardware::client
