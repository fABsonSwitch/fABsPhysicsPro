#pragma once
#include "ExplosionSpray.h"
#include "SplashBlockQuery.h"
#include "SurfaceApi.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/particlesystem/particle/ParticleEffectGroup.h"
#include "mc/util/MolangVariableMap.h"
#include "mc/util/MolangScriptArg.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"
#include <memory>
#include <random>

namespace physics_pro::blast {
struct Counts { unsigned blasts{},generated{},sent{},contacts{},skipped{},queries{},reads{}; };

// Client level tick only. Inputs are confirmed wet explosions, never ordinary
// radial events. No camera, level or block references persist past the call.
template<size_t Limit=128>
Counts emit(Level& level,Actor& camera,std::span<FppRippleV1 const> events,float alpha) {
    Counts result;
    if(events.empty() || !(alpha>0.f)) return result;
    static HashedString const plain[]={
        HashedString("fabsphysicspro:ocean_splash_0_blast"),HashedString("fabsphysicspro:ocean_splash_1_blast"),
        HashedString("fabsphysicspro:ocean_splash_2_blast"),HashedString("fabsphysicspro:ocean_splash_3_blast"),
        HashedString("fabsphysicspro:ocean_splash_blast")
    };
    static HashedString const contacts[]={
        HashedString("fabsphysicspro:ocean_splash_0_blast_contact"),HashedString("fabsphysicspro:ocean_splash_1_blast_contact"),
        HashedString("fabsphysicspro:ocean_splash_2_blast_contact"),HashedString("fabsphysicspro:ocean_splash_3_blast_contact"),
        HashedString("fabsphysicspro:ocean_splash_blast_contact")
    };
    auto client=ll::service::getClientInstance();
    if(!client) return result;
    auto& group=client->getMinecraftGame_DEPRECATED().getParticleEffectGroup();
    auto available=[&](int i){return group.getParticleEffectInfo(plain[i]) && group.getParticleEffectInfo(contacts[i]);};
    if(!available(4)) {result.skipped=unsigned(events.size());return result;}
    bool const textured=available(0) && available(1) && available(2) && available(3);
    auto& blocks=camera.getDimension().getBlockSourceFromMainChunkSource();
    int const bottom=blocks.getMinHeight(),top=blocks.getMaxHeight();
    using Mat=SharedTypes::v1_26_20::MaterialType;
    struct Entry {int x{},y{},z{};Cell cell=Cell::Unavailable;};
    std::array<Entry,1024> local{};
    auto read=[&](Vector p) {
        if(p.y>=top) return Cell::Air;
        if(p.y<bottom) return Cell::Unavailable;
        int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
        auto& item=local[(uint32_t(x)*73856093u ^ uint32_t(y)*19349663u ^ uint32_t(z)*83492791u)&1023u];
        if(item.cell!=Cell::Unavailable && item.x==x && item.y==y && item.z==z) return item.cell;
        if(result.reads>=8192) return Cell::Unavailable;
        ++result.reads;
        BlockPos const pos{x,y,z};
        if(!blocks.hasChunksAt(pos,0,false)) return Cell::Unavailable;
        auto const& block=blocks.getBlock(pos);
        bool const water=block.getMaterial().mType==Mat::Water ||
            (!block.isAir() && blocks.getLiquidBlock(pos).getMaterial().mType==Mat::Water);
        item={x,y,z,water?Cell::Water:block.isAir()?Cell::Air:Cell::Solid};
        return item.cell;
    };
    static thread_local std::minstd_rand random{std::random_device{}()};
    static thread_local std::minstd_rand selection{std::random_device{}()};
    auto unit=[](){return std::generate_canonical<float,24>(random);};
    auto bounded=[](int n){return std::uniform_int_distribution<int>(0,n-1)(random);};
    auto choose=[](int n){return std::uniform_int_distribution<int>(0,n-1)(selection);};
    // Keep the optional full 2,000-drop buffer off the level thread's stack.
    auto reservoir=std::make_unique<Reservoir<Limit>>();
    for(auto const& e:events) {
        if(result.blasts==4 || result.reads>=8192) break;
        if(e.kind!=FPP_RADIAL || e.strength!=-1.f || e.radius!=10.f) continue;
        ++result.blasts;
        auto const summary=generate({e.x,e.y,e.z},read,unit,[&](Splash const& s){reservoir->add(s,choose);});
        result.generated+=summary.drops;
    }
    auto& vars=*camera.mMolangVariables;
    auto set=[&](char const* name,float v){vars.setMolangVariable(HashedString(name),::MolangScriptArg(v));};
    spray::BlockQuery query(blocks);
    for(auto const& splash:reservoir->selected()) {
        Drop const drop{splash,style(alpha,unit,bounded)};
        auto path=forecast(drop,{},read);
        if(!path) {++result.skipped;continue;}
        // If the center enters a solid, refine the free-flight estimate with
        // static shapes. Limit both the queried volume and number of requests.
        auto const& p=splash.position;
        auto const& last=path->offset[path->end];
        if(result.queries<8 && read({p.x+last[0],p.y+last[1],p.z+last[2]})==Cell::Solid) {
            auto search=spray::body(splash,drop.style);
            auto const base=search;
            for(int t=1;t<=path->end;++t) for(int i=0;i<3;++i) {
                search.low[i]=std::min(search.low[i],base.low[i]+path->offset[t][i]);
                search.high[i]=std::max(search.high[i],base.high[i]+path->offset[t][i]);
            }
            double volume=1;
            for(int i=0;i<3;++i) {
                search.low[i]=std::floor(search.low[i])-1;
                search.high[i]=std::ceil(search.high[i])+1;
                volume*=search.high[i]-search.low[i];
            }
            if(volume<=768.) {
                ++result.queries;
                std::array<spray::Box,spray::maxShapes> shapes{};
                size_t count=0;
                bool const ok=query(search,[&](spray::Box box){
                    if(count>=shapes.size()) return false;
                    shapes[count++]=box;return true;
                });
                if(ok && count) {
                    auto clipped=forecast(drop,{shapes.data(),count},read);
                    if(clipped) path=clipped;
                }
            }
        }
        constexpr float degrees=180.f/std::numbers::pi_v<float>;
        auto const& s=drop.style;
        set("variable.fpp_size",s.size);
        set("variable.fpp_life",.05f*s.lifetime);
        set("variable.fpp_alpha",s.baseAlpha);
        set("variable.fpp_gravity",s.gravity);
        set("variable.fpp_roll",s.roll*degrees);
        set("variable.fpp_spin",s.spin*degrees);
        set("variable.fpp_vx",float(splash.velocity.x));
        set("variable.fpp_vy",float(splash.velocity.y));
        set("variable.fpp_vz",float(splash.velocity.z));
        blast::bind(*path,s.lifetime,set);
        int const k=textured?bounded(4):4;
        auto const& effect=path->contact ? contacts[k] : plain[k];
        level.addParticleEffect(effect,Vec3{float(p.x),float(p.y),float(p.z)},vars);
        ++result.sent;
        if(path->contact) ++result.contacts;
    }
    return result;
}
}
