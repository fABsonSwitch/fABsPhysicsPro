#pragma once
#include "LiquidSurface.h"
#include "client/LiquidSimulation.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/MolangScriptArg.h"
#include <algorithm>
#include <optional>

namespace physics_pro::liquid {
// addParticleEffect copies its whole variable map for each particle.
// Keep a small, per-draw map for both stock and shader effects.
class EffectVariables {
    std::optional<::MolangVariableMap> own;
public:
    ::MolangVariableMap& forPlayer(LocalPlayer& player) {
        auto& shared=*player.mMolangVariables;
        // The SDK has no linked default constructor and copying a null slot is unsafe.
        if(!std::ranges::all_of(shared.mVariables.get(),[](auto const& v){return bool(v);})) return shared;
        own.emplace(shared).clear();
        return *own;
    }
};

class ClientLiquidRender {
    SurfaceFilter filter;
public:
    // Caller validates the opt-in, dimension and active shader ZIP marker.
    // ready means the transport is available, not that a frame was displayed.
    DrawStats draw(LocalPlayer& player,ClientSimulation const& simulation,bool activeTag=false,
                   DrawOptions options={}) {
        if(!activeTag) return {};
        static HashedString const signal("fabsphysicspro:liquid_surface");
        auto client=ll::service::getClientInstance();
        if(!client || !client->getMinecraftGame_DEPRECATED().getParticleEffectGroup().getParticleEffectInfo(signal))
            return {};
        auto& level=player.getLevel();
        EffectVariables variables;
        auto& vars=variables.forPlayer(player);
        static HashedString const dx("variable.fpp_ldx"),dy("variable.fpp_ldy"),dz("variable.fpp_ldz"),
                                  radius("variable.fpp_lcode");
        auto const eye=player.getEyePos();
        RadiusWrites<uint32_t> code;
        return simulation.surface(filter,{eye.x,eye.y,eye.z},options,[&](Billboard b){
            vars.setMolangVariable(dx,::MolangScriptArg(b.delta.x));
            vars.setMolangVariable(dy,::MolangScriptArg(b.delta.y));
            vars.setMolangVariable(dz,::MolangScriptArg(b.delta.z));
            if(code.changed(b.radiusCode)) vars.setMolangVariable(radius,::MolangScriptArg(float(b.radiusCode)));
            level.addParticleEffect(signal,Vec3{float(b.origin.x),float(b.origin.y),float(b.origin.z)},vars);
        });
    }
};
}
