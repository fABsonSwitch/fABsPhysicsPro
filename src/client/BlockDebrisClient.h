#pragma once
#include "client/ClientPhysics.h"
#include "BlockDebris.h"
#include "client/Vegetation.h"
#include "client/CameraWater.h"
#include "DebrisFlow.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/world/BlockChangedEvent.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"
#include "mc/world/phys/AABB.h"
#include <mutex>

namespace physics_pro::debris {
namespace native {
inline Bounds bounds(AABB const& b) {
    return {{b.min.x,b.min.y,b.min.z},{b.max.x,b.max.y,b.max.z}};
}
inline bool position(Vec p) {
    return std::abs(p.x)<=30000000 && std::abs(p.z)<=30000000 && std::abs(p.y)<65536;
}
struct Pending {
    uintptr_t dimension;
    Break event;
};
struct Queue {
    static constexpr size_t capacity=512;
    std::mutex guard;
    std::vector<Pending> events;
    unsigned dropped{};
    void changed(ll::event::BlockChangedEvent const& e) {
        if(controls::paused()) return;
        if(e.layer()!=0 || e.previousBlock().isAir() ||
           (!e.newBlock().isAir() && !e.newBlock().getMaterial().mLiquid)) return;
        auto& region=e.blockSource();
        auto const& block=e.previousBlock();
        bool hinged=false;
        if(!region.getLevel().isClientSide() || block.getMaterial().mLiquid || excluded(block.getTypeName()) ||
           vegetation::ownsBreak(block,region,e.pos(),hinged)) return;
        auto const& p=e.pos();
        AABB local;
        auto shape=bounds(block.getBlockType().getVisualShape(block,local));
        if(!shape.valid() && hinged)shape=Bounds{};
        if(!shape.valid() || shape.min.x< -1 || shape.min.y< -1 || shape.min.z< -1 ||
           shape.max.x>2 || shape.max.y>2 || shape.max.z>2) return;
        Pending entry{reinterpret_cast<uintptr_t>(&region.getDimension()),
                      {{double(p.x),double(p.y),double(p.z)},block.getTypeName(),shape,{},block.getData()}};
        entry.event.flammable=block.mDirectData->mFlameOdds!=FlameOdds::Never;
        entry.event.origin={p.x,p.y,p.z,block.mNetworkId,block.mHasRuntimeId};
        entry.event.hinged=hinged;
        std::lock_guard lock(guard);
        if(events.size()<capacity) events.push_back(std::move(entry));
        else ++dropped;
    }
};
struct Cell {
    int x{},y{},z{};
    uint32_t epoch{};
    bool available{};
    FlowCell fluid{};
    Vec flow{};
    bool sampled{};
    std::vector<AABB> boxes;
};
class Terrain {
    std::vector<Cell> cells=std::vector<Cell>(2048);
    uint32_t epoch=0;
public:
    struct View {
        Terrain& cache;
        BlockSource& source;
        int low,high;
        unsigned reads=0;
        unsigned waves=0,currents=0;
        ::Dimension* ocean=nullptr;
        Cell& get(int x,int y,int z) {
            uint32_t key=uint32_t(x)*0x9e3779b9U+uint32_t(y)*0x85ebca6bU+uint32_t(z)*0xc2b2ae35U;
            auto& cell=cache.cells[key>>21];
            if(cell.epoch==cache.epoch && x==cell.x && y==cell.y && z==cell.z) return cell;
            cell.x=x;cell.y=y;cell.z=z;cell.epoch=cache.epoch;
            cell.boxes.clear();cell.fluid={};cell.available=false;cell.sampled=false;cell.flow={};
            BlockPos const pos{x,y,z};
            if(y>=high) {cell.available=true;return cell;}
            if(y<low || !source.hasChunksAt(pos,0,false)) return cell;
            cell.available=true;
            ++reads;
            auto const& block=source.getBlock(pos);
            auto const& liquid=block.getMaterial().mLiquid ? block : source.getLiquidBlock(pos);
            cell.fluid.blocked=block.getMaterial().mBlocksMotion;
            if(liquid.getMaterial().mLiquid) {
                cell.fluid.kind=int(liquid.getMaterial().mType);
                unsigned const level=liquid.getData()&7u;
                cell.fluid.falling=(liquid.getData()&8u)!=0;
                cell.fluid.height=float(8u-level)/9.f;
                if(block.getTypeName()=="minecraft:bubble_column") {
                    for(bool down:{false,true}) {
                        auto state=Block::tryGetFromRegistry(HashedString("minecraft:bubble_column"),
                            Block::BlockStatesType{{"drag_down",down}});
                        if(state && *state==block) {cell.fluid.bubble=down ? -1 : 1;break;}
                    }
                }
            }
            if(!block.isAir() && !block.getMaterial().mLiquid)
                block.getBlockType().addAABBs(block,source,pos,nullptr,cell.boxes);
            return cell;
        }
        Fluid fluid(Vec p) {
            if(!position(p)) return {};
            int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
            Fluid f{};
            FppWaveSampleV1 wave{};
            if(ocean && debrisWave(*ocean,p.x,p.y,p.z,wave)) {
                f.wave=Vec{wave.force_x,wave.force_y,wave.force_z};
                ++waves;
            }
            auto& cell=get(x,y,z);
            auto const here=cell.fluid;
            if(here.height<=0) return f;
            if(cell.sampled) f.flow=cell.flow;
            else {
                f.flow=fluidCurrent(here,[&](int dx,int dy,int dz) {
                    auto const& v=get(x+dx,y+dy,z+dz);
                    return v.available ? v.fluid : FlowCell{0,0,true};
                });
                auto& owner=get(x,y,z);
                owner.flow=f.flow;owner.sampled=true;
            }
            if(f.flow.sq()>0.) ++currents;
            f.wet=p.y-y<here.height;
            if(!f.wet) {
                auto const above=get(x,y+1,z).fluid;
                f.wet=above.height>0 && above.kind==here.kind;
            }
            return f;
        }
        template<class Visit> bool visit(Bounds area,Visit&& callback) {
            if(!position(area.min) || !position(area.max)) return false;
            auto const size=area.size();
            if(size.x>8 || size.y>8 || size.z>8) return false;
            // Include the cell below for fences and walls taller than one block.
            for(int y=std::max(low,int(std::floor(area.min.y))-1);y<=int(std::floor(area.max.y));++y)
                for(int z=int(std::floor(area.min.z));z<=int(std::floor(area.max.z));++z)
                    for(int x=int(std::floor(area.min.x));x<=int(std::floor(area.max.x));++x) {
                        auto const& cell=get(x,y,z);
                        if(!cell.available) return false;
                        for(auto const& box:cell.boxes) callback(bounds(box));
                    }
            return area.min.y>=low;
        }
    };
    View begin(BlockSource& source) {
        if(++epoch==0) {for(auto& c:cells) c.epoch=0;++epoch;}
        return {*this,source,source.getMinHeight(),source.getMaxHeight()};
    }
};
}
struct ClientStats {
    Stats spawn{},motion{};
    unsigned observed{},dropped{},reads{},waves{},currents{};
    size_t live{};
};
class Client {
    std::shared_ptr<native::Queue> queue;
    ll::event::ListenerPtr listener;
    native::Terrain terrain;
    uintptr_t dimension=0;
    std::vector<native::Pending> pending;
    std::vector<Break> changes;
public:
    World world;
    Client()=default;
    Client(Client const&)=delete;
    Client& operator=(Client const&)=delete;

    bool enable() {
        if(listener) return true;
        auto fresh=std::make_shared<native::Queue>();
        auto& bus=ll::event::EventBus::getInstance();
        listener=bus.emplaceListener<ll::event::BlockChangedEvent>(
            [fresh](ll::event::BlockChangedEvent const& e){fresh->changed(e);});
        if(listener) queue=std::move(fresh);
        return bool(listener);
    }
    void reset() {
        world.clear();pending.clear();changes.clear();dimension=0;
        if(queue) {std::lock_guard lock(queue->guard);queue->events.clear();queue->dropped=0;}
    }
    bool disable() {
        if(listener && !ll::event::EventBus::getInstance().removeListener(listener)) return false;
        listener.reset();reset();queue.reset();
        return true;
    }
    // No hooks or output effects. The caller supplies presentation and any
    // optional per-block settings or water-entry forwarding on the tick thread.
    template<class Configure,class Splash>
    ClientStats tick(LocalPlayer& player,Configure&& configure,Splash&& splash,StepEvents* events=nullptr,
                     bool oceanEnabled=false,std::optional<Vec> replayEye={}) {
        ClientStats result;
        if(!queue || !world.config.enabled || !player.getLevel().isClientSide()) {reset();return result;}
        auto& dim=player.getDimension();
        auto const id=reinterpret_cast<uintptr_t>(&dim);
        if(dimension!=id) {world.clear();dimension=id;}
        auto const n=unsigned(int(player.getDimensionId()));
        if(n>=3) {reset();return result;}
        pending.clear();changes.clear();
        {
            std::lock_guard lock(queue->guard);
            pending.swap(queue->events);
            result.dropped=queue->dropped;queue->dropped=0;
        }
        result.observed=unsigned(pending.size());
        // Avoid a quadratic search when a blast removes a large wall.
        // Keep the first pre-break state if the same cell changed twice.
        std::array<uint16_t,native::Queue::capacity*2> cells{};
        for(auto& item:pending) if(item.dimension==dimension) {
            auto const p=item.event.block;
            auto const& o=item.event.origin;
            size_t slot=(uint32_t(o.x)*73856093u ^ uint32_t(o.y)*19349663u ^ uint32_t(o.z)*83492791u)&(cells.size()-1);
            while(cells[slot] && (changes[cells[slot]-1].block-p).sq()!=0)slot=(slot+1)&(cells.size()-1);
            if(cells[slot])continue;
            configure(item.event);
            changes.push_back(std::move(item.event));
            cells[slot]=uint16_t(changes.size());
        }
        auto const eye=player.getEyePos();
        result.spawn=world.spawn(changes,replayEye.value_or(Vec{eye.x,eye.y,eye.z}));
        auto view=terrain.begin(dim.getBlockSourceFromMainChunkSource());
        if(oceanEnabled) view.ocean=&dim;
        result.motion=world.advance(.05,n,view,splash,events);
        result.waves=view.waves;result.currents=view.currents;
        result.reads=view.reads;result.live=world.bodies().size();
        return result;
    }
    ClientStats tick(LocalPlayer& player) {return tick(player,[](Break&){},[](Impact){});}
};
}
