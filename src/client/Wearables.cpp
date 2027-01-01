#include "Wearables.h"
#include "PhysicsJobs.h"
#include "WearableMask.h"
#include "CapeDraw.h"
#include "client/WearableSelection.h"
#include "SkinCape.h"
#include "ClothPlayer.h"
#include "mc/world/level/material/Material.h"
#include "mc/world/level/BlockSource.h"
#include "mc/client/renderer/actor/ActorResourceDefinition.h"
#include "mc/client/renderer/actor/ActorRenderData.h"
#include "mc/util/MolangScriptArg.h"
#include "ll/api/memory/Hook.h"
#include "mc/client/renderer/actor/v2/RequestedDataDrivenRender.h"
#include "mc/client/renderer/actor/v2/GameplayRelatedRenderData.h"
#include "mc/client/renderer/actor/v2/DataDrivenRendererV2.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/world/actor/player/SkinImage.h"
#include "BlockDebrisConfig.h"
#include "BlockDebrisClient.h"
#include "BlockDebrisWindClient.h"
#include "BlockDebrisParticles.h"
#include "BlockDebrisSprites.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/client/renderer/actor/ActorTextureInfo.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/resources/OffscreenCaptureDescription.h"
#include "mc/deps/shared_types/legacy/actor/ArmorSlot.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/platform/UUID.h"
#include "mc/world/item/Item.h"
#include "mc/client/world/actor/animation/ClientAnimationComponent.h"
#include "mc/world/actor/animation/BoneOrientation.h"
#include "mc/world/actor/animation/BoneTransformType.h"
#include "mc/world/actor/RenderParams.h"
#include "mc/client/model/models/DataDrivenGeometry.h"
#include "mc/client/model/models/DataDrivenModel.h"
#include "mc/client/model/geom/ModelPart.h"
#include "mc/client/model/geom/Cube.h"
#include "mc/client/renderer/controller/RenderController.h"
#include "mc/client/renderer/controller/RenderControllerToProcess.h"
#include <glm/gtc/quaternion.hpp>
#include <atomic>
#include <bit>
#include <Windows.h>
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/core/file/PathView.h"

namespace physics_pro::wearables {
namespace {
using namespace cloth;
namespace a=cloth::assignments;
using Batch=ragdoll::native::Batch;
struct Piece {a::Wearable mesh;std::string path;};
struct Slot {
    std::shared_ptr<std::atomic_uint64_t> drawn=std::make_shared<std::atomic_uint64_t>(0);
    // Read and changed under the guard.
    std::shared_ptr<masking::CapeLease> cape=std::make_shared<masking::CapeLease>();
    Simulation sim;
    Pose last,now;
    Vec lastFeet{},nowFeet{};
    bool live{},dynamic{},seen{},sneaking{},chestplate{};
    std::shared_ptr<mce::TexturePtr const> texture,skin;
    std::shared_ptr<ActorResourceDefinition> model;
};
struct Part {Pose pose;Box box;};
using Rig=std::map<std::string,Part,std::less<>>;
// Only the six anchors are retained. A player can keep both dormant Epic
// Fight variants alongside their active skin, with valid *old* matrices.
struct DrawPose {
    std::array<glm::mat4,6> matrices{};
    AnimationComponent const* component{};
    SkeletalHierarchyIndex key{SkeletalHierarchyIndex::Unknown};
    std::int64_t frame{};
    std::uint64_t tick{};
};
struct PlayerState {
    DrawPose draw;
    Actor const* owner{};
    bool customBack{};
    uint8_t sky=15,blockLight=0;
    float daylight=1.f;
    Rig rig;
    std::map<std::pair<std::string,std::string>,Slot> slots;
};
std::map<uint64_t,PlayerState> states;
std::map<std::string,Piece,std::less<>> pieces;
a::Book book;
a::Catalog catalog;
Visibility settings;
bool smooth{};
masking::CapeSource capeSource(Player const& player) {
    auto const& skin=player.mSkin.get();
    if(!skin || !skin->mSkinImpl.get())return masking::CapeSource::None;
    auto const& data=skin->mSkinImpl.get()->mObject;
    return masking::capeSource(data.mCapeImage->mWidth!=0,data.mCapeImage->mHeight!=0,
                               *data.mCapeId,data.mIsPersonaCapeOnClassicSkin);
}
// Some resource packs bind the cape directly through the render controller.
// An unused cape bone on the player body is not evidence of a worn cape.
bool drawsCape(Player const& player) {
    auto* anim=player.mAnimationComponent.get();
    if(!anim || anim->mRenderParams->mActor!=&player)return false;
    auto* client=anim->tryGetClient();
    if(!client)return false;
    for(auto const& entry:*client->mRenderControllersToProcess) {
        auto geometry=entry.mGeo.lock();
        if(geometry && masking::capeGeometry(geometry->mGeoName->getString()))return true;
    }
    return false;
}
bool capeTexture(debris::particles::Resource const& model,mce::TexturePtr const& tex,bool equipped) {
    if(!tex.mClientTexture)return false;
    auto const& map=*model->mTextureMap;
    auto body=map.find("default");
    std::string_view path;
    if(tex.mResourceLocationPtr)path=tex.mResourceLocationPtr->mPath->value;
    return masking::usableCape(path,
        body!=map.end() && body->second.mTexturePtrs->mColorTexture.get().mClientTexture.get()==tex.mClientTexture.get(),equipped);
}
std::atomic_bool enabled{};
uintptr_t world{};
Dimension* dimensionKey{};
std::atomic_uintptr_t visible{};
std::mutex guard;
std::string localId;
debris::native::Terrain terrain;
struct Stats {
    uint64_t ticks{},rigs{},steps{},touches{},terrain{},wind{},hidden{},missing{},frames{},failed{};
    uint64_t fallback{},part{},unsupported{},unresolved{},pending{},badTexture{},wingSteps{},skinSteps{};
    uint64_t capes{},capeless{},noModel{},placeholder{},clientCapes{},clientReady{};
} stats;
void clear(){localId.clear();visible=0;world=0;dimensionKey=nullptr;states.clear();}


// Never mutate a pooled render controller or a skin. A bone mask belongs to
// one player's animation component and lasts only while V2 consumes its pose.
struct Mask {
    a::Names bones;
    unsigned armor{};
    bool tracked{},wings{},legs{}; // legs: no visible armour hangs on them
};
std::atomic_uint64_t bonesHidden{},armorHidden{},playerFrames{};
std::atomic_uint busy{};
bool frameHook{},armorHook{},geometryHook{},modelHook{};
std::atomic_uint64_t restEdits{},restRestored{},restRebuilt{},restDrawn{},legsKept{},individualFrames{};
std::atomic_uint64_t geometryCalls{},lateEdits{};
std::atomic_uint64_t legEdits{},localEdits{},localRestored{},scaledMatrices{},freshMatrices{};
Mask maskFor(Actor& actor,bool pose=true) {
    Mask mask;
    if(!actor.isPlayer() || !actor.hasRuntimeID() || actor.isInvisible())return mask;
    std::lock_guard lock(guard);
    auto found=states.find(uint64_t(actor.getRuntimeID().rawID));
    if(found==states.end() || found->second.owner!=&actor)return mask;
    mask.tracked=!found->second.slots.empty();
    if(found->second.customBack)a::include(mask.bones,"cape");
    static constexpr char const* armorNames[]={"head","chest","legs","feet"};
    for(auto const& [tag,slot]:found->second.slots) {
        if(tag.second.empty()) {
            if(pose && actor.mAnimationComponent &&
               slot.cape->hides(actor.mAnimationComponent->mLastUpdateFrame,stats.ticks))
                a::include(mask.bones,"cape");
            continue;
        }
        auto stamp=slot.drawn->load();
        if(!stamp || stamp+1<stats.ticks)continue;
        auto const& rules=pieces.at(tag.second).mesh.rules;
        if(rules.category!="Elytra")for(auto const& name:rules.hideParts)a::include(mask.bones,name);
        if(rules.category=="Back")a::include(mask.bones,"cape");
        if(rules.category=="Elytra")mask.wings=true;
        if(!settings.forceArmor)for(unsigned i=0;i<4;++i)
            if(a::contains(rules.hideArmor,armorNames[i]))mask.armor|=1u<<i;
    }
    if(!mask.bones.empty()) {
        unsigned worn=0;
        for(unsigned i=2;i<4;++i)
            if(!static_cast<Player&>(actor).getArmor(SharedTypes::Legacy::ArmorSlot(i)).isNull())worn|=1u<<i;
        mask.legs=masking::legHideable(worn,mask.armor);
    }
    return mask;
}
struct PoseScope {
    struct Saved {
        std::shared_ptr<AnimationComponent> component;
        SkeletalHierarchyIndex key;
        size_t index;
        glm::mat4 original;
        masking::DrawScale scale;
        masking::RestScale rest{};
        int root=-1; // the hidden bone above this one
        glm::mat4 pin(glm::mat4 const& m) const {
            if(rest.active)return masking::RestScale::pin(m);
            if(root>=0) {
                auto& rigs=*component->mBoneOrientations;
                auto it=masking::findRig(rigs,key);
                if(it==rigs.end() || it->second.size()<=size_t(root))return m;
                return masking::RestScale::follow(*it->second[size_t(root)].mMatrix->_m,m);
            }
            if(scale.active)return scale.pin(original,m);
            return masking::DrawScale::basis(m)==0.f ? original : m;
        }
    };
    static inline thread_local PoseScope* current{};
    PoseScope* previous=current;
    PoseScope(){current=this;}
    std::vector<Saved> edits;
    struct Watch {
        std::shared_ptr<AnimationComponent> component;
        Actor const* owner{};
        uint64_t id{};
        std::vector<SkeletalHierarchyIndex> requested;
    };
    std::vector<Watch> watched;
    void watch(Actor& actor,Mask const& mask) {
        if(!mask.tracked || !actor.mAnimationComponent)return;
        for(auto const& item:watched)if(item.owner==&actor)return;
        watched.push_back({actor.mAnimationComponent,&actor,uint64_t(actor.getRuntimeID().rawID),{}});
    }
    void requested(Actor& actor,Mask const& mask,std::vector<BoneOrientation> const& bones) {
        if(!mask.tracked)return;
        watch(actor,mask);
        for(auto& item:watched)if(item.owner==&actor)
            for(auto const& [key,rig]:*item.component->mBoneOrientations)if(&rig==&bones) {
                if(std::find(item.requested.begin(),item.requested.end(),key)==item.requested.end())
                    item.requested.push_back(key);
                return;
            }
    }
    void capture();
    // A draw callback can sample the rig inside the geometry scope. Never
    // feed the hidden draw pose back into the attachment simulation.
    static glm::mat4 unmasked(AnimationComponent const* component,SkeletalHierarchyIndex key,
                              size_t index,glm::mat4 const& matrix) {
        for(auto* scope=current;scope;scope=scope->previous)
            for(auto it=scope->edits.rbegin();it!=scope->edits.rend();++it)
                if(it->component.get()==component && it->key==key && it->index==index)
                    return it->pin(matrix);
        return matrix;
    }
    static Vec3& localScale(BoneOrientation& bone) {
        return *bone.mTransform->mData[size_t(BoneTransformType::Scale)];
    }
    static Vec3& restScale(BoneOrientation& bone) {
        return *bone.mDefaultTransform->mData[size_t(BoneTransformType::Scale)];
    }
    static bool owned(AnimationComponent const* component,SkeletalHierarchyIndex key,size_t index) {
        for(auto* scope=current;scope;scope=scope->previous)
            for(auto const& edit:scope->edits)
                if(edit.component.get()==component && edit.key==key && edit.index==index)return true;
        return false;
    }
    // The player can have a second, dedicated cape rig. Cover both cached
    // matrices and scales rebuilt by the animator, only for this draw.
    void hideCape(Actor& actor,Mask const& mask) {
        if(!actor.mAnimationComponent || !a::includesPart(mask.bones,"cape"))return;
        for(auto& [key,bones]:*actor.mAnimationComponent->mBoneOrientations) {
            for(size_t i=0;i<bones.size();++i) {
                auto& bone=bones[i];
                if(!masking::capeBone(bone.mName->getString()) ||
                   owned(actor.mAnimationComponent.get(),key,i))continue;
                auto& matrix=*bone.mMatrix->_m;
                Saved edit{actor.mAnimationComponent,key,i,matrix,{}};
                if(!edit.rest.hide(restScale(bone),localScale(bone)))continue;
                for(unsigned j=0;j<3;++j)matrix[j]*=masking::RestScale::factor;
                edits.push_back(std::move(edit));
                ++restEdits;++bonesHidden;
            }
        }
    }
    // Before the draw: hide a fully replaced leg and its outer skin layer.
    // Only a complete replacement hides the limb. An outer layer alone, held
    // items and the torso are left to the late mask.
    void hideLegs(Actor& actor,Mask const& mask) {
        if(mask.bones.empty() || !actor.mAnimationComponent)return;
        bool sides[2];
        for(int i=0;i<2;++i)sides[i]=a::includesPart(mask.bones,i?"right_leg":"left_leg") &&
                                    a::includesPart(mask.bones,i?"right_pants":"left_pants");
        if(!sides[0] && !sides[1])return;
        if(!mask.legs) {++legsKept;return;}
        for(auto& [rig,bones]:*actor.mAnimationComponent->mBoneOrientations) {
            auto const key=rig;
            int const count=int(bones.size());
            auto masked=[&](int i) {
                auto const name=masking::part(bones[size_t(i)].mName->getString());
                return (sides[1] && (name=="right_leg" || name=="right_pants")) ||
                       (sides[0] && (name=="left_leg" || name=="left_pants"));
            };
            auto parent=[&](int i) {
                auto const& bone=bones[size_t(i)];
                return bone.mParentSkeletalHierarchyIndex==key ? int(bone.mParentBoneIndex) : -1;
            };
            std::vector<int> roots(bones.size());
            for(int i=0;i<count;++i) {
                roots[size_t(i)]=masking::hiddenRoot(i,count,parent,masked);
                if(roots[size_t(i)]!=i || owned(actor.mAnimationComponent.get(),key,size_t(i)))continue;
                auto& bone=bones[size_t(i)];
                Saved edit{actor.mAnimationComponent,key,size_t(i),*bone.mMatrix->_m,{}};
                if(!edit.rest.hide(restScale(bone),localScale(bone)))continue;
                edits.push_back(std::move(edit));
                ++restEdits;++bonesHidden;
            }
            // Restored in reverse, while the bone above is still hidden.
            for(int i=0;i<count;++i) {
                int const root=roots[size_t(i)];
                if(root<0 || root==i || owned(actor.mAnimationComponent.get(),key,size_t(i)) ||
                   !owned(actor.mAnimationComponent.get(),key,size_t(root)))continue;
                Saved edit{actor.mAnimationComponent,key,size_t(i),*bones[size_t(i)].mMatrix->_m,{}};
                edit.root=root;
                edits.push_back(std::move(edit));
            }
        }
    }
    void apply(Actor& actor,Mask const& mask,std::vector<BoneOrientation>* requested=nullptr) {
        if(mask.bones.empty() || !actor.mAnimationComponent)return;
        for(auto& [key,bones]:*actor.mAnimationComponent->mBoneOrientations) {
            if(requested && requested!=&bones)continue;
            for(size_t i=0;i<bones.size();++i) {
                auto& bone=bones[i];
                auto const name=masking::part(bone.mName->getString());
                if(!a::includesPart(mask.bones,name))continue;
                if(owned(actor.mAnimationComponent.get(),key,i))continue;
                auto& matrix=*bone.mMatrix->_m;
                bool const leg=name=="right_leg" || name=="left_leg";
                if(!mask.legs && (leg || name=="right_pants" || name=="left_pants"))continue;
                bool const pair=leg && a::includesPart(mask.bones,name=="right_leg"?"right_pants":"left_pants");
                bool const overlay=name=="right_pants" || name=="left_pants" || name=="cape" ||
                                   name=="hat" || name=="right_sleeve" || name=="left_sleeve";
                edits.push_back({actor.mAnimationComponent,key,i,matrix,{}});
                // A new matrix replaces the cached matrix during V2 evaluation.
                // Change the scale input for complete leg replacements and
                // leaf overlays only. Never shrink a torso or a held item.
                if(requested && (pair || overlay) && edits.back().scale.shrink(localScale(bone))) {
                    ++localEdits;
                    if(leg)++legEdits;
                } else {
                    for(unsigned j=0;j<3;++j)matrix[j]=glm::vec4(0.f);
                }
                ++bonesHidden;
                if(requested)++lateEdits;
            }
        }
    }
    ~PoseScope() {
        current=previous;
        for(auto pos=edits.rbegin();pos!=edits.rend();++pos) {
            auto const& edit=*pos;
            auto const& component=edit.component;
            auto& rigs=*component->mBoneOrientations;
            auto it=masking::findRig(rigs,edit.key);
            if(it==rigs.end() || it->second.size()<=edit.index)continue;
            auto& bone=it->second[edit.index];
            auto& matrix=*bone.mMatrix->_m;
            if(edit.rest.active) {
                if(edit.rest.restore(restScale(bone),localScale(bone)))++restRestored;
                else {++restRebuilt;continue;}
                if(masking::RestScale::hidden(matrix))++restDrawn;
            } else if(edit.scale.active) {
                if(!edit.scale.restore(localScale(bone)))continue;
                ++localRestored;
                if(matrix!=edit.original) {
                    if(masking::DrawScale::basis(matrix)<=masking::DrawScale::factor*32.f)++scaledMatrices;
                    else ++freshMatrices;
                }
            }
            matrix=edit.pin(matrix);
        }
    }
};
// A render controller can reference one player body and several overlays.
// Read the resolved draw list without re-evaluating Molang or modifying it.
void PoseScope::capture() {
    if(previous || watched.empty())return;
    for(auto const& item:watched) {
        auto* component=item.component.get();
        auto* client=component->tryGetClient();
        if(!client)continue;
        auto const& draws=*client->mRenderControllersToProcess;
        auto const& live=*client->mSkeletalHierarchiesToProcess;
        auto const& rigs=*component->mBoneOrientations;
        DrawPose best;
        int priority=0;
        unsigned candidates=0;
        for(auto const& [key,bones]:rigs) {
            if(!masking::playerRig(bones,
                [](auto const& b)->decltype(auto){return b.mName->getString();},
                [](auto const& b){return glm::vec3((*b.mMatrix->_m)[3]);}))continue;
            bool const selected=std::any_of(draws.begin(),draws.end(),[&](auto const& entry){
                auto geometry=entry.mGeo.lock();
                return geometry && geometry->mSkeletalHierarchyIndex==key &&
                    geometry->mDefaultBoneOrientations->size()==bones.size();
            });
            bool const evaluated=std::find(live.begin(),live.end(),key)!=live.end();
            auto request=std::find(item.requested.begin(),item.requested.end(),key);
            int const rank=masking::drawPriority(selected,evaluated,request!=item.requested.end());
            ++candidates;
            if(rank<priority || !rank)continue;
            // Preserve renderer order for ties, never unordered-map order.
            if(rank==priority && std::find(item.requested.begin(),item.requested.end(),best.key)<=request)continue;
            best.component=component;
            best.key=key;
            best.frame=component->mLastUpdateFrame;
            priority=rank;
            for(size_t i=0;i<bones.size();++i) {
                auto const& b=bones[i];
                auto pin=masking::anchor(a::playerPart(b.mName->getString()));
                if(pin<best.matrices.size())best.matrices[pin]=unmasked(component,key,i,*b.mMatrix->_m);
            }
        }
        {
            std::lock_guard lock(guard);
            auto found=states.find(item.id);
            if(found==states.end() || found->second.owner!=item.owner)continue;
            best.tick=stats.ticks;
            if(priority)found->second.draw=best;
        }
    }
}
struct Busy {Busy(){++busy;}~Busy(){--busy;}};
// Cloth is never drawn in these views. Leave their native cape alone, and do
// not take a menu or map pose as the attachment of the cape in the world.
bool otherView(BaseActorRenderContext const* context) {
    auto const& view=*context;
    auto const& screen=view.mScreenContext;
    return view.mIsRenderingOnMap || screen.isDrawingUI || screen.isDrawingPersistentUIElement ||
           screen.isCapturingPanorama ||
           (view.mImpl && view.mImpl->mOffscreenCaptureDescription->index()!=0);
}
LL_TYPE_INSTANCE_HOOK(ClothFrame,ll::memory::HookPriority::Normal,DataDrivenRendererV2,
    &DataDrivenRendererV2::generateFrame,uint,GameplayRelatedRenderData const& data) {
    if(!enabled || !visible || !data.mContext || otherView(data.mContext))return origin(data);
    Busy inUse;
    PoseScope pose;
    for(auto const& entry:*mRequestedActors) {
        Actor* actor=entry.mActor;
        if(!actor || !actor->isPlayer())continue;
        ++playerFrames;
        auto const mask=maskFor(*actor);
        pose.watch(*actor,mask);
        pose.hideCape(*actor,mask);
        pose.hideLegs(*actor,mask);
        if(!geometryHook)pose.apply(*actor,mask);
    }
    auto result=origin(data);
    pose.capture();
    return result;
}
// Some player draws, for example with attachables, bypass the V2 frame.
LL_TYPE_INSTANCE_HOOK(ClothModel,ll::memory::HookPriority::Normal,DataDrivenModel,
    &DataDrivenModel::render,void,std::shared_ptr<::DataDrivenRenderer> renderer,
    ::ActorRenderData& data,::Vec3 const& pos,::Vec3 const& camera) {
    if(!enabled || !visible || data.mIsInUI || !data.mActor || !data.mActor->isPlayer() || PoseScope::current)
        return origin(std::move(renderer),data,pos,camera);
    Busy inUse;
    PoseScope pose;
    ++individualFrames;
    auto const mask=maskFor(*data.mActor);
    pose.watch(*data.mActor,mask);
    pose.hideCape(*data.mActor,mask);
    pose.hideLegs(*data.mActor,mask);
    origin(std::move(renderer),data,pos,camera);
    pose.capture();
}
// The player pose is evaluated while V2 builds the frame. Hide the final
// geometry after that evaluation, retaining its unmasked pose for cloth pins.
LL_TYPE_INSTANCE_HOOK(ClothGeometry,ll::memory::HookPriority::Normal,ClientAnimationComponent,
    &ClientAnimationComponent::getBoneOrientationsFromGeometry,std::vector<::BoneOrientation>&,
    ::DataDrivenGeometry const& geometry) {
    auto& bones=origin(geometry);
    auto* scope=PoseScope::current;
    if(!scope || !enabled || !visible)return bones;
    auto* actor=mRenderParams->mActor;
    if(!actor || !actor->isPlayer() || actor->mAnimationComponent.get()!=this)return bones;
    ++geometryCalls;
    auto const mask=maskFor(*actor);
    if(a::includesPart(mask.bones,"cape"))scope->hideCape(*actor,mask);
    scope->requested(*actor,mask,bones);
    scope->apply(*actor,mask,&bones);
    return bones;
}
LL_TYPE_INSTANCE_HOOK(ClothArmor,ll::memory::HookPriority::Normal,DataDrivenModel,
    &DataDrivenModel::renderAttachableNoChecks,void,ItemStack const& item,
    AttachableSlotIndex const& slot,RenderParams& params,Actor& actor) {
    if(enabled && visible && unsigned(slot)<4 && actor.isPlayer()) {
        Busy inUse;
        auto mask=maskFor(actor,false);
        // A torso item can change between the simulation and render ticks.
        // Never suppress a newly equipped chestplate with a stale wing draw.
        bool const elytra=slot==AttachableSlotIndex::Torso && item.getTypeName()=="minecraft:elytra";
        if(elytra ? mask.wings : bool(mask.armor & (1u<<unsigned(slot)))) {++armorHidden;return;}
    }
    origin(item,slot,params,actor);
}

// Snapshot the player's posed model on the client thread. Matrices carry
// model-space pixel translations. Body yaw and the feet origin are separate.
Rig snapshot(Player& player,Vec feet,float partial=1.f,DrawPose const* draw=nullptr) {
    Rig out;
    auto* anim=player.mAnimationComponent.get();
    if(!anim)return out;
    auto const& rigs=*anim->mBoneOrientations;
    double const yaw=player.getInterpolatedBodyRot(partial)*std::numbers::pi/180.;
    double const c=std::cos(yaw),s=std::sin(yaw);
    double scale=double(player.mScale);
    // Player geometry is normally rendered at 15/16, but packs can change
    // this value. The animation matrices do not contain the entity scale.
    auto& params=*anim->mRenderParams;
    auto model=params.mModel.lock();
    if(model && params.mActor==&player)if(auto definition=model->mResourceDefinition.lock()) {
        for(auto const& [key,expr]:*definition->mActorScripts)if(key.getString()=="scale") {
            if(auto value=std::get_if<float>(&*expr.mImpl);value && *value>0.f && *value<128.f)
                scale*=*value;
            break;
        }
    }
    std::optional<SkeletalHierarchyIndex> active;
    int best=0;
    if(draw && !masking::recentDraw(draw->component==anim,draw->tick,stats.ticks,draw->frame,anim->mLastUpdateFrame))draw=nullptr;
    for(auto const& [id,rig]:rigs) {
        if(rig.size()<6)continue;
        int const score=masking::playerRig(rig,
            [](auto const& b)->decltype(auto){return b.mName->getString();},
            [](auto const& b){return glm::vec3((*b.mMatrix->_m)[3]);});
        if(score>best) {active=id;best=score;}
        if(draw && id==draw->key && score) {active=id;best=score;break;}
    }
    if(!active)return out;
    std::optional<Rotation> glide;
    if(player.isGliding()) {
        auto const angles=ActorRenderData::getDamageOrGlidingXYRotation(player,partial,false);
        if(angles && std::isfinite(angles->first)) glide=glidePitch(yaw,angles->first);
    }
    for(auto const& [index,bones]:rigs) {
        if(index!=*active)continue;
        bool const epic=best==2 && bones.size()==75 && std::any_of(bones.begin(),bones.end(),[](auto const& b){
            auto const& name=b.mName->getString();
            return name=="efBlade_sword" || name=="efblade_sword";
        });
        for(auto const& b:bones) {
            auto const& rawName=b.mName->getString();
            auto const name=a::playerPart(rawName);
            if(name!="body" && name!="head" && name!="left_arm" && name!="right_arm" &&
               name!="left_leg" && name!="right_leg")continue;
            auto const pin=masking::anchor(name);
            auto const& m=draw && draw->key==index ? draw->matrices[pin] :
                PoseScope::unmasked(anim,index,size_t(&b-bones.data()),*b.mMatrix->_m);
            auto axis=[&](int i){return glm::dvec3{c*m[i][0]+s*m[i][2],-double(m[i][1]),s*m[i][0]-c*m[i][2]};};
            auto x=axis(0),y=axis(1),z=axis(2),o=axis(3);
            Vec sizes{glm::length(x),glm::length(y),glm::length(z)};
            if(!(sizes.x>.01 && sizes.y>.01 && sizes.z>.01))continue;
            auto q=glm::normalize(glm::quat_cast(glm::dmat3(x/sizes.x,y/sizes.y,z/sizes.z)));
            Pose pose{feet+Vec{o.x,24.+o.y,o.z}*(scale/16.),{{q.x,q.y,q.z},q.w},sizes*scale};
            if(epic && (name=="right_arm" || name=="left_arm")) {
                auto const& rest=*b.mDefaultTransform->mData[size_t(BoneTransformType::Position)];
                pose=armAttachment(pose,name,{rest.x,rest.y,rest.z});
            }
            if(glide) pose=rotateAttachment(pose,feet,*glide);
            Box const bounds=playerBox(name);
            if(pose.valid() && (pose.origin-feet).sq()<12. && bounds.valid())out.try_emplace(std::string(name),Part{pose,bounds});
        }
        if(out.size()>=6)break;
    }
    return out;
}
}
void colliders(Player& player,Vec feet,std::vector<cloth::Collider>& out) {
    auto rig=snapshot(player,feet);
    for(auto const* name:{"head","body","right_arm","left_arm","right_leg","left_leg"}) {
        auto it=rig.find(name);
        if(it==rig.end())continue;
        auto const& part=it->second;
        out.push_back({part.pose,part.pose,part.box});
    }
}
a::Catalog installedCloth() {
    std::lock_guard lock(guard);
    return catalog;
}
std::string localIdentity() {
    std::lock_guard lock(guard);
    return localId;
}
void applyAssignments(a::Book next) {
    std::lock_guard lock(guard);
    book=std::move(next);
    // Drop any masks backed by the previous selection. New layers take
    // ownership of their bones only after a successful submission.
    states.clear();
    visible=0;
}
void reset(){std::lock_guard lock(guard);clear();}
uintptr_t levelKey(){return visible.load();}
void tick(Level& level,Dimension* dimension,WeatherConfig const& weather,WindDomain& field,bool smoothShading,int clothThreads) {
    if(!enabled)return;
    auto client=ll::service::getClientInstance();
    auto* local=client?client->getLocalPlayer():nullptr;
    std::lock_guard lock(guard);
    auto const key=reinterpret_cast<uintptr_t>(&level);
    if(!dimension || !local || world!=key || dimensionKey!=dimension)clear();
    if(!dimension || !local)return;
    // The same live shading option applies to banners, capes and simulated
    // outfit layers. Switching normals does not restart the cloth solver.
    smooth=smoothShading;
    ++stats.ticks;
    world=key;dimensionKey=dimension;
    if(localId.empty() && !catalog.empty() && local->getUuid()) localId=local->getUuid().asString();
    auto p=local->getFeetPos();
    Vec camera{p.x,p.y,p.z};
    // Most players have no custom pieces or equipped cape. Avoid a terrain
    // query, pose snapshot and collision scan when there is nothing to draw.
    auto group=client->getTextureGroup();
    debris::wind::Reader wind(*local,dimension,weather,field);
    for(auto& [id,state]:states) {
        state.customBack=false;
        for(auto& [tag,slot]:state.slots)slot.seen=false;
    }
    size_t active=0;
    auto updateWearer=[&](Player& player) {
        bool self=&player==local;
        if(active>=masking::layerLimit && catalog.empty())return true;
        if(!group || !player.hasRuntimeID() || &player.getDimension()!=dimension || player.isSpectator() ||
           player.isInvisible() || !player.isAlive() || (self && client->getOptions().getPlayerViewPerspective()==0))return true;
        a::Actor target;
        target.local=self;
        if(!catalog.empty()) {
            auto const& uuid=player.getUuid();
            if(uuid)target.uuid=uuid.asString();
            if(!self)target.playerName=player.getRealName();
        }
        auto sourceCape=capeSource(player);
        debris::particles::Resource model;
        if(sourceCape==masking::CapeSource::None) {
            model=debris::particles::definition(player);
            if(model) {
                auto const& map=*model->mTextureMap;
                auto cape=map.find("cape");
                if(cape!=map.end() && capeTexture(model,cape->second.mTexturePtrs->mColorTexture.get(),false) &&
                   drawsCape(player))
                    sourceCape=masking::CapeSource::Client;
            }
        }
        bool const equippedCape=sourceCape!=masking::CapeSource::None;
        if(sourceCape==masking::CapeSource::Client)++stats.clientCapes;
        ++(equippedCape?stats.capes:stats.capeless);
        if(!equippedCape && !book.resolve(target))return true;
        auto pos=player.getFeetPos();
        Vec feet{pos.x,pos.y,pos.z};
        if(!feet.valid() || !debris::native::position(feet) || (feet-camera).sq()>128.*128.)return true;
        Visibility view=settings;
        view.skinCape=equippedCape;
        a::Names armor;
        static constexpr char const* names[]={"head","chest","legs","feet"};
        for(int i=0;i<4;++i) {
            auto const& stack=player.getArmor(SharedTypes::Legacy::ArmorSlot(i));
            if(stack.isNull())continue;
            armor.emplace_back(names[i]);
            if(i==1)view.hasElytra=stack.getTypeName()=="minecraft:elytra";
        }
        auto plan=book.plan(target,catalog,view,camera,feet,armor);
        // The empty name is reserved for the built-in cape. Imported pieces
        // require a nonempty name and never override this internal slot.
        masking::includeSkinCape(plan);
        // Back owns the cape from selection until removal, including the
        // first frame, texture uploads, armour coverage and missed draws.
        bool const customBack=masking::replacesCape(plan.cape);
        if(plan.layers.empty() && !customBack){++stats.hidden;return true;}
        auto& state=states[uint64_t(player.getRuntimeID().rawID)];
        if(state.owner!=&player){state={};state.owner=&player;}
        state.customBack=customBack;
        if(plan.layers.empty() || active>=masking::layerLimit){++stats.hidden;return true;}
        auto rig=snapshot(player,feet,1.f,&state.draw);
        if(!rig.contains("body")) {
            ++stats.fallback;
            auto body=playerBody(feet,player.getInterpolatedBodyRot(1.f));
            body.scale={1,1,1};
            body.origin=feet+Vec{0,player.isSneaking()?1.25:1.5,0};
            rig.emplace("body",Part{body,{{-.25,0.,-.125},{.25,.75,.125}}});
        }
        ++stats.rigs;
        if(!model)model=debris::particles::definition(player);
        if(!model){++stats.noModel;return true;}
        // One loaded-cell lookup per wearer on the simulation thread.
        // Feed both channels to the light map. Pre-darkening vertex colours
        // here would double the shading applied by a shader pack.
        auto& blocks=dimension->getBlockSourceFromMainChunkSource();
        BlockPos const cell{int(std::floor(feet.x)),int(std::floor(feet.y+(player.isSneaking()?1.:1.3))),
                            int(std::floor(feet.z))};
        if(cell.y>=blocks.getMinHeight() && cell.y<blocks.getMaxHeight() && blocks.hasChunksAt(cell,0,false)) {
            auto const light=blocks.getBrightnessPair(cell);
            state.sky=light.sky->mValue;
            state.blockLight=light.block->mValue;
            float const daylight=blocks.getBrightness(cell);
            if(std::isfinite(daylight))state.daylight=std::clamp(daylight,0.f,1.f);
        }
        std::vector<Box> boxes;
        struct Step {Slot* slot;Frame frame;std::vector<Collider> parts;bool ok=false;};
        std::vector<Step> steps;
        steps.reserve(std::min(masking::layerLimit-active,plan.layers.size()));
        for(auto const& layer:plan.layers) {
            if(active>=masking::layerLimit)break;
            auto const& piece=pieces.at(layer.name);
            auto const& rules=piece.mesh.rules;
            auto it=rig.find(a::playerPart(layer.part));
            auto const source=a::textureSource(rules);
            if(it==rig.end() || !rules.allowed(layer.part)) {++stats.part;++stats.missing;continue;}
            if(source==a::TextureSource::Unsupported) {++stats.unsupported;++stats.missing;continue;}
            auto playerTexture=[&](char const* keyName)->std::shared_ptr<mce::TexturePtr const> {
                if(!player.mAnimationComponent || player.mAnimationComponent->mRenderParams->mActor!=&player)return {};
                auto const& map=*model->mTextureMap;
                auto entry=map.find(keyName);
                if(entry==map.end())return {};
                auto const& handle=entry->second.mTexturePtrs->mColorTexture.get();
                if(!handle.mResourceLocationPtr)return {};
                return std::make_shared<mce::TexturePtr>(handle);
            };
            std::shared_ptr<mce::TexturePtr const> tex,skin;
            if(piece.mesh.player) {
                skin=playerTexture("default");
                if(!skin || !skin->mClientTexture ||
                   !(unsigned(skin->mClientTexture->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit)) ||
                   skin->mClientTexture->mIsMissingTexture!=IsMissingTexture::No) {
                    ++stats.pending;continue;
                }
            }
            if(layer.name.empty() || source==a::TextureSource::PlayerSkin) {
                // Resolve each player's current body texture independently, including after skin changes.
                tex=playerTexture(layer.name.empty() ? "cape" : "default");
            } else if(group) {
                auto handle=group->getTexture(::ResourceLocation{Core::PathView(piece.path.c_str())},false,std::nullopt,cg::TextureSetLayerType::Color);
                tex=std::make_shared<mce::TexturePtr>(handle);
            }
            if(layer.name.empty() && tex && !capeTexture(model,*tex,true)) {
                ++stats.placeholder;continue;
            }
            if(!tex || !tex->mClientTexture) {++stats.unresolved;++stats.missing;continue;}
            if(!(unsigned(tex->mClientTexture->mTextureLoadState)&unsigned(TextureLoadState::LoadedBit))) {
                ++stats.pending;continue;
            }
            if(tex->mClientTexture->mIsMissingTexture!=IsMissingTexture::No) {
                ++stats.badTexture;++stats.missing;continue;
            }
            if(layer.name.empty() && sourceCape==masking::CapeSource::Client)++stats.clientReady;
            auto& slot=state.slots[{layer.part,layer.name}];
            if(slot.seen)continue;
            bool const armored=layer.name.empty() && !view.hasElytra && a::includesPart(armor,"chest");
            auto const pose=it->second.pose;
            bool fresh=!slot.live || slot.dynamic!=layer.dynamic || detached(slot.now.origin,pose.origin);
            slot.last=fresh?pose:slot.now;slot.now=pose;
            slot.chestplate=armored;
            slot.lastFeet=fresh?feet:slot.nowFeet;slot.nowFeet=feet;
            slot.dynamic=layer.dynamic;
            if(layer.dynamic) {
                auto const anchor=capeAnchor(pose,armored);
                if(fresh && !slot.sim.initialize(piece.mesh.cloth,anchor)){++stats.failed;continue;}
                std::vector<Collider> parts;
                parts.reserve(rig.size());
                for(auto const& [name,part]:rig) {
                    if(a::includesPart(rules.ignoreParts,name))continue;
                    auto old=state.rig.find(name);
                    parts.push_back({fresh || old==state.rig.end()?part.pose:old->second.pose,part.pose,part.box});
                }
                Frame frame{anchor,parts,{}};
                frame.localPlayer=self;
                frame.underwater=player.isUnderLiquid(SharedTypes::v1_26_20::MaterialType::Water);
                frame.changeInstantly=slot.sneaking!=player.isSneaking();
                slot.sneaking=player.isSneaking();
                if(auto effect=wind.state()) {
                    auto at=pose.apply(piece.mesh.cloth->nodes().front().position);
                    auto dir=wind.direction(int(std::floor(at.x)),int(std::floor(at.y)),int(std::floor(at.z)));
                    frame.windDirection={dir.x,0.,dir.z};
                    frame.windStrength=effect->physicalStrength;
                    if(frame.windStrength>0)++stats.wind;
                }
                steps.push_back({&slot,frame,std::move(parts)});
            }
            if(rules.category=="Elytra")++stats.wingSteps;
            if(layer.name.empty())++stats.skinSteps;
            slot.model=model;
            slot.texture=std::move(tex);slot.skin=std::move(skin);
            slot.live=slot.seen=true;
            ++active;
        }
        // Rigid outfits, distant capes and pending textures have no jobs.
        // Finish the shared terrain snapshot before workers borrow its span.
        if(!steps.empty()) {
            auto scene=terrain.begin(dimension->getBlockSourceFromMainChunkSource());
            scene.visit({feet-Vec{1.5,.5,1.5},feet+Vec{1.5,2.5,1.5}},[&](Box b){if(boxes.size()<256)boxes.push_back(b);});
        }
        jobs::clothBatch(unsigned(steps.size()),clothThreads,[&](unsigned i) {
            auto& job=steps[i];
            job.frame.world=boxes;
            job.frame.parts=job.parts;
            job.ok=job.slot->sim.step(job.frame);
        });
        for(auto const& job:steps) {
            if(!job.ok){job.slot->seen=false;--active;++stats.failed;continue;}
            ++stats.steps;
            stats.touches+=job.slot->sim.stats().bodyContacts;
            stats.terrain+=job.slot->sim.stats().worldContacts;
        }
        state.rig=std::move(rig);
        return true;
    };
    Player* priority=local->hasRuntimeID() && level.getRuntimePlayer(local->getRuntimeID())==local?local:nullptr;
    masking::visitWearers(priority,updateWearer,[&](auto&& visit){level.forEachPlayer(visit);});
    for(auto& [id,state]:states)std::erase_if(state.slots,[](auto const& s){return !s.second.seen;});
    std::erase_if(states,[](auto const& s){return s.second.slots.empty() && !s.second.customBack;});
    visible=states.empty()?0:key;
}

// A shoulder-camera exit hides the avatar before the native perspective
// returns to first person. Do not cache code pointers across mod reloads.
static uint32_t hiddenByMoves(uint32_t slot,uint64_t actor,int32_t tick) {
    using Query=uint32_t (*)(uint32_t,uint64_t,int32_t) noexcept;
    HMODULE module{};
    if(!GetModuleHandleExW(0,L"fABsPunchyMoves.dll",&module))return 0;
    auto query=std::bit_cast<Query>(GetProcAddress(module,"PunchyMoves_HideAvatarV1"));
    auto hidden=query ? query(slot,actor,tick) : 0u;
    FreeLibrary(module);
    return hidden;
}
void render(Level& level,BaseActorRenderContext& view,Vec camera,double partial,void* context,ragdoll::native::Submit draw) {
    auto const key=reinterpret_cast<uintptr_t>(&level);
    if(visible!=key || !camera.valid() || !(partial>=0 && partial<=1))return;
    auto* viewer=view.mClientInstance.getLocalPlayer();
    auto const hideLocal=viewer && viewer->hasRuntimeID() && masking::hideDraw(
        true,view.mClientInstance.getOptions().getPlayerViewPerspective(),
        uint32_t(view.mScreenContext.subClientId),uint64_t(viewer->getRuntimeID().rawID),int32_t(viewer->mTickCount),hiddenByMoves);
    struct Submission {Batch batch;std::optional<Batch> skin;std::shared_ptr<std::atomic_uint64_t> stamp;
                       std::shared_ptr<masking::CapeLease> cape;uint64_t tick;};
    std::vector<Submission> batches;
    {
        std::lock_guard lock(guard);
        if(visible!=key)return;
        for(auto const& [id,state]:states) {
            if(hideLocal && state.owner==viewer) {
                // The whole avatar is hidden. Own its cape again on the
                // first frame that shows it.
                for(auto const& [tag,slot]:state.slots)slot.cape->answered();
                continue;
            }
            if(state.slots.empty())continue;
            auto* actor=level.getRuntimePlayer(ActorRuntimeID{id});
            if(!actor || actor!=state.owner || actor->isInvisible() || !actor->isAlive())continue;
            auto point=actor->getInterpolatedPosition(float(partial));
            point.y+=actor->getFeetPos().y-actor->getPosition().y;
            Vec feet{point.x,point.y,point.z};
            if(!feet.valid())continue;
            auto const liveRig=snapshot(*actor,feet,float(partial),&state.draw);
            for(auto const& [tag,slot]:state.slots) {
                // The actor can be a tick ahead of the solver during fast falls.
                // Rebase the whole sheet, including locked points, to its current
                // render origin without adding a velocity to the simulation.
                auto offset=feet-(slot.lastFeet+(slot.nowFeet-slot.lastFeet)*partial);
                if(offset.sq()>64.) {slot.drawn->store(0);slot.cape->failed();continue;}
                if(tag.second.empty() && !slot.cape->beginDraw())continue;
                Batch batch;
                batch.sky=state.sky;batch.blockLight=state.blockLight;
                batch.capeGrid=tag.second.empty();
                batch.daylight=state.daylight;
                batch.definition=slot.model;batch.texture=slot.texture;batch.triangulated=true;
                auto const& piece=pieces.at(tag.second).mesh;
                batch.vertices.reserve(piece.cloth->drawVertices());
                auto pose=interpolate(slot.last,slot.now,partial);
                // Pins and rigid layers follow the part on this rendered frame.
                // Free points still interpolate between the physics ticks. The
                // shared vertex emitter below applies the feet correction once.
                if(auto part=liveRig.find(a::playerPart(tag.first));part!=liveRig.end()) {
                    pose=part->second.pose;
                    pose.origin=pose.origin-offset;
                }
                auto* target=&batch;
                auto textureSource=a::textureSource(piece.rules);
                Vec const eye=camera-offset;
                auto emit=[&](mesh::Triangle const& face,Vec color,double alpha){
                    visibleSide(face,eye,[&](auto const& v,double sign){
                        auto normal=v.normal*sign;
                        target->vertices.push_back({v.position+offset,normal,color*debris::particles::directional(normal),
                            {std::clamp(double(v.u),0.,1.),a::textureV(textureSource,v.v)},alpha});
                    });
                };
                bool ok;
                if(!slot.dynamic)ok=drawStatic(*piece.cloth,capeAnchor(pose,slot.chestplate),emit);
                else if(batch.capeGrid)ok=drawSkinCape(slot.sim,*piece.cloth,pose,slot.chestplate,partial,emit,smooth);
                else ok=slot.sim.draw(partial,emit,smooth,0,&pose);
                std::optional<Batch> skin;
                if(ok && piece.player) {
                    skin.emplace();
                    skin->sky=state.sky;skin->blockLight=state.blockLight;
                    skin->daylight=state.daylight;
                    skin->definition=slot.model;skin->texture=slot.skin;skin->triangulated=true;
                    skin->vertices.reserve(piece.player->drawVertices());
                    target=&*skin;
                    textureSource=a::TextureSource::PlayerSkin;
                    ok=drawStatic(*piece.player,pose,emit);
                }
                if(ok)batches.push_back({std::move(batch),std::move(skin),slot.drawn,slot.cape,stats.ticks});
                else {slot.drawn->store(0);slot.cape->failed();++stats.failed;}
            }
        }
    }
    for(auto const& [batch,skin,stamp,cape,tick]:batches) {
        bool ok=draw(context,batch) && (!skin || draw(context,*skin));
        stamp->store(ok?tick:0);
        std::lock_guard lock(guard);
        if(ok) {cape->answered();++stats.frames;}
        else {cape->failed();++stats.failed;}
    }
}
bool start() {
    auto& mod=*ll::mod::NativeMod::current();
    try {
        auto base=mod.getConfigDir();
        auto const filePath=base/"physics_cloth_config.json";
        auto config=a::Json::object();
        if(std::filesystem::exists(filePath)) {
            config=debris::config::read(filePath);
            if(!config.is_object() || (config.contains("entityCustomizations") && !book.read(config))) return false;
        }
        {
            Piece builtin;
            builtin.mesh.cloth=skinCapePattern();
            builtin.mesh.rules.parts={"body"};
            builtin.mesh.rules.category="Back";
            if(!builtin.mesh.cloth)return false;
            pieces.emplace("",std::move(builtin));
        }
        settings={};
        settings.forceArmor=config.value("forceArmor",false);
        settings.range=config.value("range",48.);
        if(!(settings.range>=0. && settings.range<=128.))return false;
        auto folder=base/"cloth";
        if(std::filesystem::is_directory(folder)) for(auto const& file:std::filesystem::directory_iterator(folder)) {
            if(!file.is_regular_file() || file.path().extension()!=".json")continue;
            auto stem=file.path().stem().string();
            if(stem.empty() || stem.size()>80 || stem.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=stem.npos)return false;
            Piece piece;
            if(catalog.size()>=128 || !piece.mesh.read(debris::config::read(file.path())))return false;
            piece.path="textures/fpp/cloth/"+stem;
            auto name=piece.mesh.name;
            if(!catalog.emplace(name,piece.mesh.rules).second)return false;
            pieces.emplace(name,std::move(piece));
        }
        if(!pieces.empty()) {
            if(!frameHook)frameHook=ClothFrame::hook()>=0;
            if(!frameHook)return false;
            // Even a plain cape with no hideParts needs the individual draw
            // and late geometry paths. The built-in simulated cape does too.
            {
                if(!modelHook)modelHook=ClothModel::hook()>=0;
                if(!modelHook)return false;
                if(!geometryHook)geometryHook=ClothGeometry::hook()>=0;
                if(!geometryHook)return false;
            }
            if(!catalog.empty() && !armorHook)armorHook=ClothArmor::hook()>=0;
            if(!catalog.empty() && !armorHook)return false;
        }
        enabled=!pieces.empty();
        mod.getLogger().info("Wearable cloth models {}, equipped cape physics enabled",catalog.size());
        return true;
    } catch(std::exception const& e) {
        mod.getLogger().error("Invalid wearable cloth: {}",e.what());return false;
    }
}
bool stop() {
    bool log=enabled.exchange(false);
    if(modelHook && !ClothModel::unhook())return false;
    modelHook=false;
    if(geometryHook && !ClothGeometry::unhook())return false;
    geometryHook=false;
    if(armorHook && !ClothArmor::unhook())return false;
    armorHook=false;
    if(frameHook && !ClothFrame::unhook())return false;
    frameHook=false;
    if(busy.load())return false;
    std::lock_guard lock(guard);
    if(log)ll::mod::NativeMod::current()->getLogger().info("Wearable geometry {} refreshed masks {}",
        geometryCalls.exchange(0),lateEdits.exchange(0));
    if(log)ll::mod::NativeMod::current()->getLogger().info("Wearable rest scales {} restored {} rebuilt {} drawn small {} kept for armour {} individual {}",
        restEdits.exchange(0),restRestored.exchange(0),restRebuilt.exchange(0),restDrawn.exchange(0),legsKept.exchange(0),individualFrames.exchange(0));
    if(log)ll::mod::NativeMod::current()->getLogger().info("Wearable leg scales {} local {} restored {} rebuilt small {} rebuilt full {}",
        legEdits.exchange(0),localEdits.exchange(0),localRestored.exchange(0),scaledMatrices.exchange(0),freshMatrices.exchange(0));
    if(log)ll::mod::NativeMod::current()->getLogger().info("Wearable player frames {} bone masks {} armor masks {}",
        playerFrames.exchange(0),bonesHidden.exchange(0),armorHidden.exchange(0));
    if(log) ll::mod::NativeMod::current()->getLogger().info(
        "Wearable fallback {} part {} unsupported {} unresolved {} pending {} invalid {} wings {} skin capes {}",
        stats.fallback,stats.part,stats.unsupported,stats.unresolved,stats.pending,stats.badTexture,stats.wingSteps,stats.skinSteps);
    if(log) ll::mod::NativeMod::current()->getLogger().info(
        "Skin cape ticks with cape {} without {} no model {} placeholder {} client lookup {} ready {}",
        stats.capes,stats.capeless,stats.noModel,stats.placeholder,stats.clientCapes,stats.clientReady);
    if(log) ll::mod::NativeMod::current()->getLogger().info(
        "Cloth ticks {} rigs {} steps {} body {} terrain {} wind {} hidden {} missing {} draws {} failures {}",
        stats.ticks,stats.rigs,stats.steps,stats.touches,stats.terrain,stats.wind,stats.hidden,stats.missing,stats.frames,stats.failed);
    clear();pieces.clear();catalog.clear();book={};stats={};
    return true;
}
}
