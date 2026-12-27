#pragma once
#include "BlockDebrisContacts.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "mc/client/sound/Sound.h"
#include "mc/client/sound/SoundMapping.h"
#include "mc/client/sound/SoundEngine.h"
#include "mc/deps/audio/ServerSoundHandle.h"
#include "mc/deps/core/math/Vec3.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/shared_types/legacy/LevelSoundEvent.h"
#include "mc/world/level/block/Block.h"

namespace physics_pro::debris::sound {
// Client level thread. Resolve the active pack's hit event for the exact
// debris block instead of guessing an asset name from its identifier.
struct NativeHits {
    std::optional<std::string> hit(Body const& body) const {
        if(body.name.empty() || body.data>65535) return {};
        auto client=ll::service::getClientInstance();
        if(!client) return {};
        auto block=Block::tryGetFromRegistry(HashedString(body.name),ushort(body.data));
        if(!block || block->isAir()) return {};
        auto graphics=BlockGraphics::getForBlock(*block);
        if(!graphics || !graphics->mSoundType.get()) return {};
        auto engine=client->getSoundEngine();
        auto const& sets=engine->mSounds->mBlockSounds.get();
        auto next=sets.find(*graphics->mSoundType.get());
        if(next==sets.end()) return {};
        for(unsigned i=0;i<8 && next!=sets.end();++i) {
            auto const& sounds=next->second.mSounds.get();
            auto it=sounds.find(::SharedTypes::Legacy::LevelSoundEvent::Hit);
            if(it!=sounds.end()) return it->second.mName.get();
            auto const& base=next->second.mBaseBlock.get();
            if(base.empty() || base==next->first) break;
            next=sets.find(base);
        }
        return std::string{};
    }
    bool play(std::string const& event,Cue const& cue) const {
        auto client=ll::service::getClientInstance();
        if(!client || event.empty()) return false;
        auto const p=cue.position;
        auto engine=client->getSoundEngine();
        return engine->play(event,Vec3{float(p.x),float(p.y),float(p.z)},cue.volume,cue.pitch,std::nullopt)!=0;
    }
};
using ClientFeedback=Feedback<NativeHits>;
}
