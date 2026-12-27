#pragma once
#include "RippleRelay.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/LevelEventManager.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"
#include <memory>
#include <mutex>
#include <span>

namespace physics_pro::ripple {
struct RelayStats {
    uint64_t notifications{},wet{},packets{},badLayer{},overBudget{},missing{};
};

class Emitter {
    using Event=SharedTypes::Legacy::LevelEvent;
    using Subscription=Bedrock::PubSub::Subscription;
    using Mat=SharedTypes::v1_26_20::MaterialType;
    struct Queue {
        std::mutex lock;
        std::array<Camera,32> pending{};
        size_t count{};
        uint64_t dropped{};
    };
    uintptr_t levelId{},dimensionId{};
    std::shared_ptr<Queue> queue;
    std::unique_ptr<Subscription> connection;
    RelayStats counters{};

    void attach(Level& level,Dimension& dimension) {
        auto const id=reinterpret_cast<uintptr_t>(&level),d=reinterpret_cast<uintptr_t>(&dimension);
        if(connection && levelId==id && dimensionId==d) return;
        reset();
        auto q=std::make_shared<Queue>();
        auto manager=level.getLevelEventManager();
        auto& events=manager->getLevelEventDataConnector();
        connection.reset(new Subscription(events.connect([q](Event event,Vec3 const& pos,int) {
            if(event!=Event::ParticlesExplosion) return;
            std::lock_guard lock(q->lock);
            if(q->count<q->pending.size()) q->pending[q->count++]={pos.x,pos.y,pos.z};
            else ++q->dropped;
        },Bedrock::PubSub::ConnectPosition::AtBack,nullptr)));
        levelId=id;dimensionId=d;
        queue=std::move(q);
    }
public:
    void reset() {
        if(connection) connection->disconnect();
        connection.reset();
        queue.reset();
        levelId=dimensionId=0;
    }
    RelayStats stats() const {return counters;}

    // Call once per enabled level tick even with zero ordinary events.
    // Publish independent copies only after the input span has been consumed.
    template<class Emit>
    uint32_t send(Level& level,Actor& camera,std::span<FppRippleV1 const> ordinary,
                  uint64_t sequence,float oceanHeight,Emit&& emitWaterExplosion,bool sendMarkers=true) {
        auto& dimension=camera.getDimension();
        attach(level,dimension);
        std::array<Camera,32> pending{};
        size_t total=0;
        {
            std::lock_guard lock(queue->lock);
            total=queue->count;
            std::copy_n(queue->pending.begin(),total,pending.begin());
            counters.notifications+=total;
            counters.overBudget+=queue->dropped;
            queue->dropped=queue->count=0;
        }
        if(!total && (!sendMarkers || ordinary.empty())) return 0;
        auto& blocks=dimension.getBlockSourceFromMainChunkSource();
        int const bottom=blocks.getMinHeight(),top=blocks.getMaxHeight();
        std::array<FppRippleV1,32> blasts{};
        size_t wet=0;
        for(size_t i=0;i<total;++i) {
            auto const& p=pending[i];
            if(!finite(p) || p.y<bottom || p.y>=top) continue;
            BlockPos const cell{int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))};
            if(!blocks.hasChunksAt(cell,0,false)) continue;
            bool const water=blocks.getBlock(cell).getMaterial().mType==Mat::Water ||
                blocks.getLiquidBlock(cell).getMaterial().mType==Mat::Water;
            if(auto e=explosion(p,water)) {
                blasts[wet++]=*e;
                ++counters.wet;
            }
        }
        auto publish=[&] {
            for(size_t i=0;i<wet;++i) emitWaterExplosion(FppRippleV1(blasts[i]));
        };
        // Explosion spray uses the level notification independently of the
        // optional ripple transport, shader pack, camera pose and marker RP.
        if(!sendMarkers || (!wet && ordinary.empty())) {
            publish();
            return 0;
        }
        auto const eye=camera.getEyePos(),forward=camera.getViewVector(1.f);
        Camera const center{eye.x,eye.y,eye.z};
        auto const proxy=carrier(center,{forward.x,forward.y,forward.z});
        if(!proxy) {publish();return 0;}
        static HashedString const signal(markerEffect);
        auto client=ll::service::getClientInstance();
        if(!client || !client->getMinecraftGame_DEPRECATED().getParticleEffectGroup().getParticleEffectInfo(signal)) {
            ++counters.missing;
            publish();
            return 0;
        }
        auto& vars=*camera.mMolangVariables;
        auto set=[&](char const* name,float value) {
            vars.setMolangVariable(HashedString(name),::MolangScriptArg(value));
        };
        Vec3 const origin{float(proxy->x),float(proxy->y),float(proxy->z)};
        uint32_t slots=0,reads=0;
        constexpr uint32_t budget=8192;
        auto read=[&](int x,int y,int z) {
            if(y>=top) return 0;
            if(y<bottom || reads>=budget) return -1;
            ++reads;
            BlockPos const cell{x,y,z};
            if(!blocks.hasChunksAt(cell,0,false)) return -1;
            auto const& b=blocks.getBlock(cell);
            if(b.getMaterial().mType==Mat::Air) return 0;
            if(b.getMaterial().mType==Mat::Water) return 8-int(b.getData()&7);
            return -1;
        };
        auto push=[&](FppRippleV1 const& e) {
            if(!inField(e,center)) return;
            if(slots>=FPP_MAX_RIPPLES_V1 || reads>=budget) {++counters.overBudget;return;}
            auto const y=resolve(e,oceanHeight,read);
            if(reads>=budget) {++counters.overBudget;return;}
            if(!y) {++counters.badLayer;return;}
            auto packet=encodeRelay(e,*y,sequence,slots,center);
            if(!packet) return;
            for(auto const& p:packet->parts) {
                set("variable.fpp_ru",p.u);set("variable.fpp_rv",p.v);
                set("variable.fpp_rr",p.r);set("variable.fpp_rg",p.g);
                set("variable.fpp_rb",p.b);set("variable.fpp_ra",p.a);
                level.addParticleEffect(signal,origin,vars);
            }
            ++slots;
        };
        for(size_t i=0;i<wet;++i) push(blasts[i]);
        for(auto const& event:ordinary) push(event);
        publish();
        counters.packets+=slots;
        return slots;
    }
};
}
