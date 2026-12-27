#pragma once
#include "LiquidSolver.h"
#include "LiquidUse.h"
#include "client/LiquidAudio.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/phys/HitResult.h"

namespace physics_pro::liquid {
struct ClientStep {
    Change toggle{};
    unsigned changes{};
    bool crouching{},hasStick{};
    unsigned generated{},water{},magma{},missing{},retired{},expired{},sounds{},reads{};
    size_t live{},sources{};
};
inline Config clientDefaults() {Config c;c.capacity=3072;return c;}

// Game-thread, per-tick voxel memo. Never keep Block or region pointers in
// the solver. Treat unavailable chunks as missing rather than loading them.
class ClientVoxels {
    struct Entry { BlockKey key{}; Voxel value{};uint32_t epoch=0; };
    std::vector<Entry> cache=std::vector<Entry>(8192);
    uint32_t stamp=0;
    int bottom{},top{};
    unsigned lookups=0;
    using Mat=SharedTypes::v1_26_20::MaterialType;
    Voxel query(BlockSource& blocks,BlockKey key) {
        if(key.y>=top) return Voxel::Empty;
        if(key.y<bottom || !key.valid()) return Voxel::Missing;
        auto& entry=cache[mixBits(spatialHash(key))&(cache.size()-1)];
        if(entry.epoch==stamp && entry.key==key) return entry.value;
        BlockPos pos{key.x,key.y,key.z};
        Voxel value=Voxel::Missing;
        ++lookups;
        if(blocks.hasChunksAt(pos,0,false)) {
            auto const& block=blocks.getBlock(pos);
            auto const& material=block.getMaterial();
            if(material.mType==Mat::Water) value=Voxel::Water;
            else if(block.isAir()) value=Voxel::Empty;
            else {
                auto const& name=block.getTypeName();
                if(name=="minecraft:magma" || name=="magma" || name=="minecraft:magma_block") value=Voxel::Magma;
                else value=material.mBlocksMotion ? Voxel::Solid : Voxel::Empty;
            }
        }
        entry={key,value,stamp};
        return value;
    }
public:
    void begin(BlockSource& source) {
        if(++stamp==0) {for(auto& entry:cache) entry.epoch=0;++stamp;}
        bottom=source.getMinHeight();
        top=source.getMaxHeight();
        lookups=0;
    }
    unsigned reads() const {return lookups;}
    Voxel get(BlockSource& blocks,BlockKey key) {
        auto const kind=query(blocks,key);
        if(kind!=Voxel::Water) return kind;
        for(auto d:offsets) if(query(blocks,plus(key,d))!=Voxel::Water) return Voxel::Water;
        return Voxel::Empty;
    }
};

class ClientSimulation {
    Sources sources;
    Solver solver;
    ClientFlowAudio audio;
    ClientVoxels voxels;
    uintptr_t dimension=0;
    static Vector toVector(Vec3 const& p) {return {p.x,p.y,p.z};}
    static bool stick(ItemStack const& item) {
        if(item.isNull()) return false;
        auto const name=item.getTypeName();
        return name=="minecraft:stick" || name=="stick";
    }
    static std::optional<Hit> target(Level& level) {
        auto const& hit=level.getHitResult();
        if(hit.mType!=HitResultType::Tile || hit.mFacing>=6) return {};
        constexpr Outlet faces[]{Outlet::Down,Outlet::Up,Outlet::North,Outlet::South,Outlet::West,Outlet::East};
        auto const& b=hit.mBlock;
        return Hit{{b.x,b.y,b.z},faces[hit.mFacing]};
    }
public:
    explicit ClientSimulation(Config cfg=clientDefaults()):solver(cfg) {}
    void clear() {
        solver.clear();sources.clear();audio.reset();dimension=0;
    }
    std::span<Source const> active() const {return sources.active();}
    template<class Draw> void positions(Draw&& draw) const {solver.positions(draw);}

    // Caller supplies the actual use action and UI gate. This helper never
    // changes inventory, consumes the original input or modifies a block.
    template<class Sink>
    ClientStep tick(LocalPlayer& player,bool useDown,bool screenOpen,float volume,Sink&& sink,
                    unsigned physicalPresses=0) {
        auto& level=player.getLevel();
        auto& dim=player.getDimension();
        auto const id=reinterpret_cast<uintptr_t>(&dim);
        if(dimension!=id) { clear();dimension=id; }
        audio.levelTick(id);
        ClientStep result;
        auto const eye=toVector(player.getEyePos());
        result.crouching=useDown && !screenOpen && player.isSneaking();
        result.hasStick=result.crouching && (stick(player.getSelectedItem()) || stick(player.getOffhandSlot()));
        auto const hit=result.hasStick ? target(level) : std::nullopt;
        auto const forward=result.hasStick ? toVector(player.getViewVector(1.f)) : Vector{};
        // Multiple captured clicks share the current level hit. Native use
        // signals fill in missing mouse input, never add a second action.
        for(unsigned i=0;i<std::clamp(physicalPresses,1u,LiquidUse::limit);++i) {
            auto const action=sources.input(useDown,screenOpen,result.crouching,result.hasStick,
                                            hit,eye,forward,physicalPresses!=0);
            if(action.change==Change::Removed) audio.flow.remove(action.key);
            if(action.change!=Change::None) {
                result.toggle=action.change;
                ++result.changes;
            }
        }
        result.sources=sources.active().size();
        if(!result.sources && solver.data().empty()) {
            audio.step(Backend::Ready,eye,volume,.05f);
            return result;
        }
        auto& blocks=dim.getBlockSourceFromMainChunkSource();
        voxels.begin(blocks);
        auto read=[&](BlockKey pos){return voxels.get(blocks,pos);};
        for(int i=0;i<2;++i) {
            sources.produce(solver.settings().amount,audio.flow,[&](Batch const& b){return solver.enqueue(b);});
            result.sounds+=unsigned(audio.step(Backend::Ready,eye,volume));
            auto step=solver.advance(read,sink);
            if constexpr(requires {sink.finishStep();}) sink.finishStep();
            result.generated+=step.admitted;
            result.water+=step.water;result.magma+=step.magma;result.missing+=step.missing;
            result.retired+=step.retired;result.expired+=step.expired;
        }
        result.reads=voxels.reads();
        result.live=solver.data().size();
        return result;
    }
};
}
