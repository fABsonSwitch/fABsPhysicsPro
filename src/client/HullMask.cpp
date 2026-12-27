#include "client/HullMask.h"

#ifdef LL_PLAT_C
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/common/client/renderer/helpers/MeshHelpers.h"
#include "mc/deps/core/renderer/RenderMaterialInfo.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/RenderMaterial.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/resources/OffscreenCaptureDescription.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/renderer/Camera.h"
#include <limits>

namespace physics_pro::hull_mask {
namespace {
mce::RenderMaterial const* resolved(mce::MaterialPtr const& ptr,char const* name) {
    auto const& info=ptr.mRenderMaterialInfoPtr;
    if(!info || info->mHashedName->getString()!=name) return nullptr;
    return info->mPtr.get();
}

bool depthOnly(mce::RenderMaterial const& mask,mce::RenderMaterial const& shadow,
               mce::RenderMaterial const& opaque) {
    // VertexField and DepthWriteMask have no named enumerators in 26.60.14.
    // Compare with the position-only, depth-write-disabled shadow_front
    // and the default depth state of particles_opaque in the same group.
    auto const& blend=*mask.blendStateDescription;
    auto const& depth=*mask.depthStencilStateDescription;
    auto const& off=*shadow.depthStencilStateDescription;
    auto const& on=*opaque.depthStencilStateDescription;
    return mask.mVertexFields->size()==1 && *mask.mVertexFields==*shadow.mVertexFields &&
           !blend.enableBlend && !blend.enableAlphaToCoverage && blend.colorWriteMask==0 &&
           shadow.blendStateDescription->colorWriteMask==0 && opaque.blendStateDescription->colorWriteMask!=0 &&
           depth.depthTestEnabled && !depth.stencilTestEnabled && off.stencilTestEnabled && on.depthTestEnabled &&
           depth.depthWriteMask!=off.depthWriteMask && depth.depthWriteMask==on.depthWriteMask &&
           depth.depthFunc==on.depthFunc;
}
} // namespace

Result submit(ScreenContext& screen,std::span<Patch const> patches,Pass pass) {
    if(pass!=Pass::AfterOpaqueBeforeWater) return Result::Disabled;
    if(patches.empty()) return Result::Empty;
    if(patches.size()>std::numeric_limits<std::uint16_t>::max()/triangles.size()) return Result::BadMesh;
    auto& stack=screen.camera.worldMatrixStack.get();
    if(screen.isCapturingPanorama || stack.stack->empty() || *stack.top()._m!=glm::mat4(1.f))
        return Result::WrongContext;
    auto& shared=screen.tessellator;
    if(shared.mTessellating || shared.mVoidBeginEnd || shared.mForceTessellateIntercept) return Result::Busy;
    auto service=shared.mBufferResourceService.lock();
    if(!service) return Result::WrongContext;

    auto& group=mce::RenderMaterialGroup::common();
    mce::MaterialPtr mask(group,HashedString("water_hole"));
    mce::MaterialPtr shadow(group,HashedString("shadow_front"));
    mce::MaterialPtr opaque(group,HashedString("particles_opaque"));
    auto const* m=resolved(mask,"water_hole");
    auto const* s=resolved(shadow,"shadow_front");
    auto const* o=resolved(opaque,"particles_opaque");
    if(!m || !s || !o) return Result::MissingMaterial;
    if(!depthOnly(*m,*s,*o)) return Result::UnsafeState;

    std::size_t const count=patches.size()*triangles.size();
    Tessellator t(service);
    t.begin({},mce::PrimitiveMode::TriangleList,int(count),false);
    if(!t.mTessellating) return Result::BadMesh;
    for(auto const& patch:patches) for(auto i:triangles) {
        auto const& p=patch[i];
        t.vertex(p.x,p.y,p.z);
    }
    if(t.mMeshData->mPositions->size()!=count || !t.mMeshData->mColors->empty() ||
       !t.mMeshData->mTextureUVs[0]->empty()) return Result::BadMesh;
    MeshHelpers::renderMeshImmediately(screen,t,mask,OffscreenCaptureDescription{});
    return Result::Submitted;
}
} // namespace physics_pro::hull_mask
#endif
