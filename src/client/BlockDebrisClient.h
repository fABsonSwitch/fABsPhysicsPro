#pragma once
#include "BlockDebris.h"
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
    std::mutex guard;
    std::vector<Pending> events;
    unsigned dropped{};
    void changed(ll::event::BlockChangedEvent const& e) {
        if(e.layer()!=0 || !e.newBlock().isAir() || e.previousBlock().isAir()) return;
        auto& region=e.blockSource();
        auto const& block=e.previousBlock();
        if(!region.getLevel().isClientSide() || block.getMaterial().mLiquid || excluded(block.getTypeName())) return;
        auto const& p=e.pos();
        AABB local;
        auto shape=bounds(block.getBlockType().getVisualShape(block,local));
        if(!shape.valid() || shape.min.x< -1 || shape.min.y< -1 || shape.min.z< -1 ||
           shape.max.x>2 || shape.max.y>2 || shape.max.z>2) return;
        Pending entry{reinterpret_cast<uintptr_t>(&region.getDimension()),
                      {{double(p.x),double(p.y),double(p.z)},block.getTypeName(),shape,{},block.getData()}};
        std::lock_guard lock(guard);
        if(events.size()<128) events.push_back(std::move(entry));
        else ++dropped;
    }
};
struct Cell {
    int x{},y{},z{};
    uint32_t epoch{};
    bool available{};
    double fluidHeight{};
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
        Cell& get(int x,int y,int z) {
            uint32_t key=uint32_t(x)*0x9e3779b9U+uint32_t(y)*0x85ebca6bU+uint32_t(z)*0xc2b2ae35U;
            auto& cell=cache.cells[key>>21];
            if(cell.epoch==cache.epoch && x==cell.x && y==cell.y && z==cell.z) return cell;
            cell.x=x;cell.y=y;cell.z=z;cell.epoch=cache.epoch;
            cell.boxes.clear();cell.fluidHeight=0;cell.available=false;
            BlockPos const pos{x,y,z};
            if(y>=high) {cell.available=true;return cell;}
            if(y<low || !source.hasChunksAt(pos,0,false)) return cell;
            cell.available=true;
            ++reads;
            auto const& block=source.getBlock(pos);
            auto const& liquid=block.getMaterial().mLiquid ? block : source.getLiquidBlock(pos);
            if(liquid.getMaterial().mLiquid) {
                unsigned const level=liquid.getData()&7u;
                cell.fluidHeight=double(8u-level)/9.;
            }
            if(!block.isAir() && !block.getMaterial().mLiquid)
                block.getBlockType().addAABBs(block,source,pos,nullptr,cell.boxes);
            return cell;
        }
        Fluid fluid(Vec p) {
            if(!position(p)) return {};
            int const x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
            auto const h=get(x,y,z).fluidHeight;
            if(h<=0) return {};
            bool const submerged=p.y-y<h || get(x,y+1,z).fluidHeight>0;
            return {submerged,{},{}};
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
    unsigned observed{},dropped{},reads{};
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
    ClientStats tick(LocalPlayer& player,Configure&& configure,Splash&& splash,StepEvents* events=nullptr) {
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
        for(auto& item:pending) if(item.dimension==dimension) {
            auto const p=item.event.block;
            bool duplicate=std::any_of(changes.begin(),changes.end(),[&](Break const& e){return (e.block-p).sq()==0;});
            if(!duplicate) {configure(item.event);changes.push_back(std::move(item.event));}
        }
        auto const eye=player.getEyePos();
        result.spawn=world.spawn(changes,{eye.x,eye.y,eye.z});
        auto view=terrain.begin(dim.getBlockSourceFromMainChunkSource());
        result.motion=world.advance(.05,n,view,splash,events);
        result.reads=view.reads;result.live=world.bodies().size();
        return result;
    }
    ClientStats tick(LocalPlayer& player) {return tick(player,[](Break&){},[](Impact){});}
};
}
