#pragma once
#include "TesseraFaces.h"
#include "mc/deps/nbt/CompoundTag.h"
#include "mc/world/level/block/Block.h"
#include "mc/client/renderer/block/BlockGraphics.h"
#include "mc/client/renderer/texture/TextureUVCoordinateSet.h"
#include <nlohmann/json.hpp>
#include <Windows.h>
#include <atomic>

namespace physics_pro::debris::pack {
inline std::atomic_uint64_t queries{}, replacements{}, unmapped{}, retries{}, recovered{};

inline std::string stateJson(Block const& block) {
    auto const& tag=block.mSerializationId.get();
    if(!tag.contains("states") || !tag.at("states").hold(Tag::Compound))return {};
    auto states=nlohmann::json::object();
    for(auto const& [key,value]:tag.at("states").get<CompoundTag>()) {
        switch(value.getId()) {
        case Tag::Byte: states[key]=value.get<ByteTag>().data!=0;break;
        case Tag::Short: states[key]=int(value.get<ShortTag>().data);break;
        case Tag::Int: states[key]=int(value.get<IntTag>().data);break;
        case Tag::Int64: states[key]=int64_t(value.get<Int64Tag>().data);break;
        case Tag::String: states[key]=std::string(value.get<StringTag>());break;
        default: return "null";
        }
    }
    return states.empty()?std::string{}:states.dump();
}

struct Epoch {
    uintptr_t module{};
    uint64_t revision{};
    bool operator==(Epoch const&) const=default;
};

// Hold a loader reference for one debris publication only. No import,
// global suppression, cached function pointer after unload or server dependency.
class Materials {
    HMODULE mod{};
    int (*faces)(char const*,char const*,Face*,int){};
    int (*geometry)(char const*,char const*,Quad*,int){};
public:
    Epoch epoch{};
    Materials() {
        if(!GetModuleHandleExW(0,L"Tessera.dll",&mod))return;
        auto version=reinterpret_cast<uint32_t(*)()>(GetProcAddress(mod,"tessera_api_version"));
        auto revision=reinterpret_cast<uint64_t(*)()>(GetProcAddress(mod,"tessera_revision"));
        if(!version || version()<5 || !revision)return;
        faces=reinterpret_cast<decltype(faces)>(GetProcAddress(mod,"tessera_block_faces"));
        geometry=reinterpret_cast<decltype(geometry)>(GetProcAddress(mod,"tessera_block_geometry"));
        if(faces)epoch={reinterpret_cast<uintptr_t>(mod),revision()};
    }
    ~Materials(){if(mod)FreeLibrary(mod);}
    Materials(Materials const&)=delete;
    Materials& operator=(Materials const&)=delete;

    bool resolve(Block const& block,std::string const& name,draw::Skin& skin,PendingFaces& pending) const {
        if(!faces)return false;
        auto states=stateJson(block);
        if(states=="null")return false;
        ++queries;
        bool const retry=pending.mask!=0;
        if(retry)++retries;
        std::array<Face,6> entries{};
        auto count=faces(name.c_str(),states.c_str(),entries.data(),6);
        if(count==0 && geometry) {
            std::array<Quad,64> quads;
            int n=geometry(name.c_str(),states.c_str(),quads.data(),int(quads.size()));
            if(n<=0 || n>int(quads.size()))return false;
            project(quads.data(),n,entries);
            count=6;
        }
        if(count<=0 || count>6)return false;
        auto missing=BlockGraphics::getTextureUVCoordinateSet("missing",0,0);
        auto lookup=[&](std::string_view key,int variant)->draw::Tile{
            auto uv=BlockGraphics::getTextureUVCoordinateSet(std::string(key),variant,0);
            if(uv._u0==missing._u0 && uv._v0==missing._v0 &&
               uv._u1==missing._u1 && uv._v1==missing._v1)return {};
            return {{uv._u0,uv._v0},{uv._u1,uv._v1},0};
        };
        auto result=applyFaces(skin,entries.data(),count,pending,lookup);
        if(result.missing)unmapped+=result.missing;
        if(result.mapped){
            replacements+=result.mapped;
            if(retry)recovered+=result.mapped;
        }
        return result.mapped!=0;
    }
};
}
