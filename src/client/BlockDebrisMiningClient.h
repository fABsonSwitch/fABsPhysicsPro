#pragma once
#include "BlockDebrisMining.h"
#include "BlockDebrisClient.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "mc/world/level/LevelEventManager.h"

namespace physics_pro::debris::mining {

// This is a passive event connection. It never removes stock effects, or
// assumes the legacy un-oriented crack event packs a particular face.
class Observer {
    using Event=SharedTypes::Legacy::LevelEvent;
    using Subscription=Bedrock::PubSub::Subscription;
    struct Hit {Vec block;Face face;};
    struct Frame {
        std::array<Hit,64> hits{};
        std::array<Blast,32> explosions{};
        unsigned blasts{};
        unsigned count{},generic{},destroy{},dropped{};
    };
    struct Queue {std::mutex mutex;Frame frame;};
    std::shared_ptr<Queue> pending;
    std::unique_ptr<Subscription> connection;
    uintptr_t levelId{},dimensionId{};
    Random rng{0x20399A7u};
    static std::optional<Face> direction(Event event) {
        switch(event) {
        case Event::ParticlesCrackBlockDown:return Face::Down;
        case Event::ParticlesCrackBlockUp:return Face::Up;
        case Event::ParticlesCrackBlockNorth:return Face::North;
        case Event::ParticlesCrackBlockSouth:return Face::South;
        case Event::ParticlesCrackBlockWest:return Face::West;
        case Event::ParticlesCrackBlockEast:return Face::East;
        default:return {};
        }
    }
    void attach(::Level& level,::Dimension& dim) {
        auto const id=reinterpret_cast<uintptr_t>(&level),d=reinterpret_cast<uintptr_t>(&dim);
        if(connection && id==levelId && d==dimensionId) return;
        reset();
        auto q=std::make_shared<Queue>();
        auto manager=level.getLevelEventManager();
        auto& events=manager->getLevelEventDataConnector();
        connection.reset(new Subscription(events.connect([q](Event event,Vec3 const& pos,int) {
            auto face=direction(event);
            bool const generic=event==Event::ParticlesCrackBlock;
            bool const destroy=event==Event::ParticlesDestroyBlock || event==Event::ParticlesDestroyBlockNoSound;
            bool const blast=event==Event::ParticlesExplosion;
            if(!face && !generic && !destroy && !blast) return;
            std::lock_guard guard(q->mutex);
            auto& f=q->frame;
            if(generic) {++f.generic;return;}
            if(destroy) {++f.destroy;return;}
            if(blast) {
                Vec const center{pos.x,pos.y,pos.z};
                if(native::position(center) && f.blasts<f.explosions.size()) f.explosions[f.blasts++]={center};
                else ++f.dropped;
                return;
            }
            Vec const p{std::floor(pos.x),std::floor(pos.y),std::floor(pos.z)};
            if(f.count>=f.hits.size() || !native::position(p)) {++f.dropped;return;}
            f.hits[f.count++]={p,*face};
        },Bedrock::PubSub::ConnectPosition::AtBack,nullptr)));
        pending=std::move(q);
        levelId=id;dimensionId=d;
    }
public:
    struct Stats {
        unsigned oriented{},generic{},destroy{},dropped{},valid{},admitted{};
        std::array<unsigned,6> faces{};
        unsigned blasts{},queued{};
    };
    void reset() {
        if(connection) connection->disconnect();
        connection.reset();pending.reset();
        levelId=dimensionId=0;
    }
    // Call after Client::tick and before publishRender. Pass a null World for
    // observation only. Drain and disconnect on world exit and before unload.
    Stats tick(LocalPlayer& player,RuleBook const& rules,World* world=nullptr,Timing timing=crackTiming) {
        auto& level=player.getLevel();
        if(!level.isClientSide()) {reset();return {};}
        auto& dim=player.getDimension();
        attach(level,dim);
        Frame frame;
        {
            std::lock_guard guard(pending->mutex);
            frame=pending->frame;
            pending->frame={};
        }
        Stats stats{frame.count,frame.generic,frame.destroy,frame.dropped};
        stats.blasts=frame.blasts;
        if(world && rules.settings.enabled && world->config.enabled) {
            for(unsigned i=0;i<frame.blasts;++i) {
                if(world->blasts.enqueue(frame.explosions[i])) ++stats.queued;
                else ++stats.dropped;
            }
        }
        auto const camera=player.getEyePos();
        Vec const eye{camera.x,camera.y,camera.z};
        auto& source=dim.getBlockSourceFromMainChunkSource();
        for(unsigned i=0;i<frame.count;++i) {
            auto const& hit=frame.hits[i];
            ++stats.faces[unsigned(hit.face)];
            auto const p=hit.block;
            if(!rules.settings.enabled || !rules.cracks || !visible(eye,p,rules.settings.range) ||
               p.y<source.getMinHeight() || p.y>=source.getMaxHeight()) continue;
            BlockPos const pos{int(p.x),int(p.y),int(p.z)};
            if(!source.hasChunksAt(pos,0,false)) continue;
            auto const& block=source.getBlock(pos);
            if(block.isAir() || block.getMaterial().mLiquid) continue;
            auto const* graphics=BlockGraphics::getForBlock(block);
            if(!graphics || graphics->mBlockShape==BlockShape::Invisible || graphics->mTextureItems->empty()) continue;
            AABB local;
            auto const bounds=native::bounds(block.getBlockType().getVisualShape(block,local));
            Break tile{p,block.getTypeName(),bounds,{},block.getData()};
            tile.origin={pos.x,pos.y,pos.z,block.mNetworkId,block.mHasRuntimeId};
            auto body=crack(tile,hit.face,eye,rules,rng,timing);
            if(!body) continue;
            ++stats.valid;
            if(world && world->admitParticle(std::move(*body))) ++stats.admitted;
        }
        return stats;
    }
};
}
