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
        // Particle calls take the whole map. Pass only this effect's variables,
        // not everything on the player. The SDK has no default constructor to
        // link, so copy once per draw and empty the copy with the game's clear.
        // The local copy ends with this call and leaves the player unchanged.
        auto& shared=*player.mMolangVariables;
        std::optional<::MolangVariableMap> own;
        // The SDK copy dereferences every slot. Keep the shared map if one is empty.
        if(std::ranges::all_of(shared.mVariables.get(),[](auto const& v){return bool(v);})) own.emplace(shared).clear();
        auto& vars=own?*own:shared;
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
