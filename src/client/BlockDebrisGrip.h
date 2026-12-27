#pragma once
#include "BlockDebrisJoint.h"
#include "BlockDebrisClient.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/deps/renderer/Camera.h"

namespace physics_pro::debris::grab {
// Called only on the local simulation thread. No input registration, event
// interception, actor mutation or retained engine objects. User bindings
// supply the actual held state, including releases during menu transitions.
class Grip {
    std::unique_ptr<native::Terrain> terrain;
    bool down=false,blocked=false;
    uintptr_t dimension=0;
public:
    uint64_t picked{},missed{},cancelled{},reads{};
    uint64_t presses{},taps{},rejectedPlayer{},rejectedActor{},rejectedView{},noBodies{};
    void cancel(Joint& joint) {
        if(joint.id()) ++cancelled;
        joint.cancel();
        blocked=down;
    }
    void reset(Joint& joint) {
        joint.reset();terrain.reset();down=blocked=false;dimension=0;
    }
    bool sample(LocalPlayer& player,Joint& joint,std::span<Body const> bodies,bool held) {
        if(!held) {
            down=blocked=false;
            joint.reset();
            return false;
        }
        bool const start=!down;
        down=true;
        if(blocked || (!start && !joint.id())) return false;
        auto client=ll::service::getClientInstance();
        auto fail=[&] {cancel(joint);return false;};
        if(!client || client->getLocalPlayer()!=&player || !client->isInGameInputEnabled() ||
           player.isSpectator() || !player.isAlive() || !player.getLevel().isClientSide()) {
            ++rejectedPlayer;return fail();
        }
        auto* viewed=client->getCameraActor();
        if(!viewed) viewed=client->getCameraTargetActor();
        if(viewed!=&player) {++rejectedActor;return fail();}
        auto& dim=player.getDimension();
        auto const id=reinterpret_cast<uintptr_t>(&dim);
        if(!start && dimension!=id) return fail();
        dimension=id;
        auto& camera=client->getCamera();
        auto vector=[](auto const& v) {return Vec{v.x,v.y,v.z};};
        View view{vector(camera.mPosition.get()),vector(camera.mForward.get()),vector(camera.mUp.get())};
        auto const distance=(view.eye-vector(player.getEyePos())).sq();
        if(!(distance<=64.) || !basis(view)) {
            // A renderer may supply a camera-relative origin on the client tick.
            auto const forward=vector(player.getViewVector(1.f));
            auto const yaw=double(player.getRotation().y)*.017453292519943295;
            Vec const right{-std::cos(yaw),0,-std::sin(yaw)};
            view={vector(player.getEyePos()),forward,right.cross(forward)};
            if(!basis(view)) {++rejectedView;return fail();}
        }
        double wall=0;
        if(start) {
            if(bodies.empty()) ++noBodies;
            if(!terrain) terrain=std::make_unique<native::Terrain>();
            auto source=terrain->begin(dim.getBlockSourceFromMainChunkSource());
            wall=wallDistance(source,view);
            reads+=source.reads;
        }
        bool const heldBody=joint.update(true,view,bodies,wall);
        if(start) {if(heldBody) ++picked;else ++missed;}
        return heldBody;
    }
};
}
