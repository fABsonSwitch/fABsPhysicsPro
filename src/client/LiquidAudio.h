#pragma once
#include "LiquidFlowAudio.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/client/sound/SoundEngine.h"
#include "mc/deps/audio/ServerSoundHandle.h"
#include "mc/deps/core/math/Vec3.h"
#include <random>

namespace physics_pro::liquid {
// Client level thread only. Supply actual simulation registration and accepted
// spawn batches via flow. No environmental water scans or vanilla overrides.
class ClientFlowAudio {
    uintptr_t world{};
    void play(FlowCue const& cue) {
        auto client=ll::service::getClientInstance();
        if(!client) return;
        auto engine=client->getSoundEngine();
        auto const p=cue.position;
        if(engine->play(eventName,Vec3{float(p.x),float(p.y),float(p.z)},cue.volume,cue.pitch,std::nullopt)!=0)
            ++started;
    }
public:
    uint64_t started{};
    FlowAudio flow;
    static Vector listener(Vector eye) {
        auto client=ll::service::getClientInstance();
        if(!client) return eye;
        auto const& camera=client->getCamera().mPosition.get();
        return flowListener(eye,{camera.x,camera.y,camera.z});
    }
    void levelTick(uintptr_t dimension,std::optional<Vector> camera={}) {
        if(dimension!=world || !dimension) {
            started=0;
            flow.clear();
            world=dimension;
        }
        if(dimension) flow.levelTick([this](FlowCue const& cue){play(cue);},camera);
    }
    size_t step(Backend state,Vector eye,float volume=1.f,float seconds=timeStep) {
        if(!world) return 0;
        static thread_local std::minstd_rand generator{std::random_device{}()};
        return flow.advance(seconds,state,eye,volume,[] {
            return std::generate_canonical<float,24>(generator);
        },[this](FlowCue const& cue){play(cue);});
    }
    void reset() {levelTick(0);}
};
}
