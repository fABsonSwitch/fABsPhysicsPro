#pragma once
#include "LiquidSolver.h"
#include "LiquidRange.h"
#include "client/LiquidClient.h"
#include "client/LiquidAudio.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/phys/HitResult.h"
#include <unordered_map>

namespace physics_pro::liquid {
struct ClientStep {
    Change toggle{};
    unsigned changes{};
    bool crouching{},hasStick{};
    unsigned generated{},water{},magma{},missing{},retired{},expired{},sounds{},reads{};
    size_t live{},sources{};
};
inline Config clientDefaults() {return clientConfig(Settings{});}

// Game-thread, per-tick voxel memo. Never keep Block or region pointers in
// the solver. Treat unavailable chunks as missing rather than loading them.
class ClientVoxels {
    struct Entry { BlockKey key{}; Voxel value{};uint32_t epoch=0; };
    std::vector<Entry> cache=std::vector<Entry>(8192);
    // Shapes of partial blocks for this tick. The limit is the reference's.
    static constexpr size_t shapeLimit=16384;
    // Kept apart from the cache, whose entries can be evicted within a tick.
    struct Hash {size_t operator()(BlockKey k) const {return mixBits(spatialHash(k));}};
    struct Range {uint32_t first,count;};
    std::unordered_map<BlockKey,Range,Hash> partial;
    std::vector<Box> shapes;
    std::vector<AABB> found;
    uint32_t stamp=0;
    int bottom{},top{};
    unsigned lookups=0;
    using Mat=SharedTypes::v1_26_20::MaterialType;
    // Collision shapes decide, as in the reference, not the material.
    Voxel shape(BlockSource& blocks,Block const& block,BlockPos const& pos,BlockKey key) {
        if(partial.contains(key)) return Voxel::Partial;
        found.clear();
        block.getBlockType().addAABBs(block,blocks,pos,nullptr,found);
        auto const first=shapes.size();
        if(first+found.size()>shapeLimit) return found.empty() ? Voxel::Empty : Voxel::Solid;
        for(auto const& b:found) {
            Box const local{{b.min.x-float(pos.x),b.min.y-float(pos.y),b.min.z-float(pos.z)},
                            {b.max.x-float(pos.x),b.max.y-float(pos.y),b.max.z-float(pos.z)}};
            if(local.hi.x>local.lo.x && local.hi.y>local.lo.y && local.hi.z>local.lo.z) shapes.push_back(local);
        }
        auto const value=shapeVoxel(std::span(shapes).subspan(first));
        if(value==Voxel::Partial) partial.emplace(key,Range{uint32_t(first),uint32_t(shapes.size()-first)});
        else shapes.resize(first);
        return value;
    }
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
            if(waterCell(material.mType==Mat::Water,block.isAir(),[&] {
                return blocks.getLiquidBlock(pos).getMaterial().mType==Mat::Water;
            })) value=Voxel::Water;
            else if(block.isAir()) value=Voxel::Empty;
            else {
                auto const& name=block.getTypeName();
                if(name=="minecraft:magma" || name=="magma" || name=="minecraft:magma_block") value=Voxel::Magma;
                else value=shape(blocks,block,pos,key);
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
        shapes.clear();
        partial.clear();
    }
    std::span<Box const> boxes(BlockKey key) const {
        auto const it=partial.find(key);
        if(it==partial.end()) return {};
        return std::span<Box const>(shapes).subspan(it->second.first,it->second.count);
    }
    unsigned reads() const {return lookups;}
    Voxel get(BlockSource& blocks,BlockKey key) {
        return boundaryVoxel(key,[&](BlockKey p){return query(blocks,p);});
    }
};

class ClientSimulation {
    Sources sources;
    Solver solver;
    ClientFlowAudio audio;
    ClientVoxels voxels;
    CollisionRange range;
    TickTrail trail;
    uintptr_t dimension=0;
    static Vector toVector(Vec3 const& p) {return {p.x,p.y,p.z};}
    static bool stick(ItemStack const& item) {
        if(item.isNull()) return false;
        auto const name=item.getTypeName();
        return name=="minecraft:stick" || name=="stick";
    }
    static std::optional<Hit> target(Level& level) {
        auto const& hit=level.getHitResult();
        if(hit.mType!=HitResultType::Tile) return {};
        auto const& b=hit.mBlock;
        return blockTarget({b.x,b.y,b.z},hit.mFacing);
    }
public:
    static bool holdsStick(LocalPlayer& player) {
        return stick(player.getSelectedItem()) || stick(player.getOffhandSlot());
    }
    explicit ClientSimulation(Config cfg=clientDefaults()):solver(cfg) {}
    void setThreads(int value){solver.setThreads(value);}
    ClientFlowAudio const& flowAudio() const {return audio;}
    float baseRadius() const {return solver.settings().radius;}
    void setGravity(V value) {solver.setGravity(value);}
    void clear() {
        solver.clear();trail.clear();range.clear();sources.clear();audio.reset();dimension=0;
    }
    std::span<Source const> active() const {return sources.active();}
    template<class Draw> void positions(Draw&& draw) const {
        stockParticles(solver,[&](Instance const& p){draw(trail.joined(p));});
    }

    template<class Draw>
    DrawStats surface(SurfaceFilter& filter,Vector eye,DrawOptions options,Draw&& draw) const {
        return filter.submitWithHistory(solver,eye,options,draw,[&](Instance p){return trail.joined(p);});
    }

    // Caller supplies the actual use action and UI gate. This helper never
    // changes inventory, consumes the original input or modifies a block.
    template<class Sink>
    ClientStep tick(LocalPlayer& player,ClientUseFrame const& frame,float volume,Sink&& sink) {
        auto const useDown=frame.use.down,screenOpen=frame.use.blocked;
        auto const physicalPresses=frame.use.presses;
        auto& level=player.getLevel();
        auto& dim=player.getDimension();
        auto const id=reinterpret_cast<uintptr_t>(&dim);
        if(dimension!=id) { clear();dimension=id; }
        ClientStep result;
        auto const eye=toVector(player.getEyePos());
        auto const listener=audio.flow.waitingCount() || !sources.active().empty() || useDown ?
            ClientFlowAudio::listener(eye) : eye;
        audio.levelTick(id,listener);
        result.crouching=useDown && !screenOpen && player.isSneaking();
        result.hasStick=result.crouching && holdsStick(player);
        auto const hit=result.hasStick ? target(level) : std::nullopt;
        auto const forward=result.hasStick ? toVector(player.getViewVector(1.f)) : Vector{};
        // Use captured block targets when they match the input edge count.
        // Air, unknown and ambiguous requests use the original level pick.
        for(unsigned i=0;i<std::clamp(physicalPresses,1u,LiquidUse::limit);++i) {
            auto const action=sources.input(useDown,screenOpen,result.crouching,result.hasStick,
                                            frame.target(i,hit),eye,forward,physicalPresses!=0);
            if(action.change==Change::Removed && audio.flow.remove(action.key)) range.retire(action.key);
            if(action.change!=Change::None) {
                result.toggle=action.change;
                ++result.changes;
            }
        }
        if(!sources.active().empty()) {
            auto& region=dim.getBlockSourceFromMainChunkSource();
            sources.reconcile(listener,[&](BlockKey k)->std::optional<SourceCell> {
                if(k.y<region.getMinHeight() || k.y>=region.getMaxHeight()) return {};
                BlockPos const pos{k.x,k.y,k.z};
                if(!region.hasChunksAt(pos,0,false)) return {};
                auto const& block=region.getBlock(pos);
                using Mat=SharedTypes::v1_26_20::MaterialType;
                return SourceCell{block.mNetworkId,block.isAir() || block.getMaterial().mType==Mat::Water};
            },[&](BlockKey p) {
                if(audio.flow.remove(p)) range.retire(p);
                result.toggle=Change::Removed;
                ++result.changes;
            });
        }
        result.sources=sources.active().size();
        if(!result.sources && solver.data().empty()) {
            range.drained();
            audio.step(Backend::Ready,listener,volume,.05f);
            return result;
        }
        auto& blocks=dim.getBlockSourceFromMainChunkSource();
        voxels.begin(blocks);
        auto query=[&](BlockKey pos){
            return range.contains(pos,audio.flow.activeSources()) ? voxels.get(blocks,pos) : Voxel::Empty;
        };
        auto shape=[&](BlockKey pos){return voxels.boxes(pos);};
        struct {
            decltype(query)& voxel;
            decltype(shape)& shapes;
            Voxel operator()(BlockKey pos) {return voxel(pos);}
            std::span<Box const> boxes(BlockKey pos) {return shapes(pos);}
        } read{query,shape};
        for(int i=0;i<2;++i) {
            sources.produce(solver.settings().amount,audio.flow,[&](Batch const& b){return solver.enqueue(b);});
            range.advance(timeStep,!solver.data().empty());
            result.sounds+=unsigned(audio.step(Backend::Ready,listener,volume));
            auto step=solver.advance(read,sink);
            if(i==0) trail.capture(solver);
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
