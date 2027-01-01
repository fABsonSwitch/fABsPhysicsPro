#pragma once
#include "DynamicBlockCapture.h"
#include "BreakDefaults.h"
#include "client/HardwareSigns.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/HangingSignBlock.h"
#include "mc/world/level/block/VanillaStates.h"
#include "mc/world/level/block/states/BlockStateVariant.h"
#include "mc/world/phys/AABB.h"
#include <set>

namespace physics_pro::hardware::client {
namespace db=dynamic_blocks;
using vegetation::Key;
using vegetation::key;
using vegetation::Model;
using vegetation::Slot;
using vegetation::Sample;

inline BlockPos pos(Cell cell,int dy=0) {return {cell.x,cell.y+dy,cell.z};}
inline Box visual(Block const& block) {
    AABB buffer{};
    auto const& box=block.getBlockType().getVisualShape(block,buffer);
    return {{box.min.x,box.min.y,box.min.z},{box.max.x,box.max.y,box.max.z}};
}
inline std::optional<Box> vertical(Block const& trap) {
    // Block::setState selects another existing palette permutation. There
    // is no BlockSource write, placement event or change to the live state.
    auto open=trap.setState<bool>(VanillaStates::OpenBit(),true);
    if(!open || open->getTypeName()!=trap.getTypeName() ||
       !open->getState<bool>(VanillaStates::OpenBit()).value_or(false)) return {};
    return visual(*open);
}
inline bool ceiling(Block const& b) {
    return b.getBlockType().getBlockEntityType()==BlockActorType::HangingSign &&
           HangingSignBlock::_isHangingSign(b) && !HangingSignBlock::isSideAttachedHangingSign(b);
}
inline bool hingedBreak(db::Catalog const& rules,Block const& block) {
    auto const* rule=rules.findBedrock(block.getTypeName());
    return rule && rule->linked && (rule->type==db::Type::Door || rule->type==db::Type::Trapdoor) &&
        block.getState<bool>(VanillaStates::OpenBit()).has_value();
}

struct Site {
    Cell cell;
    db::Rule const* rule{};
    uint64_t seen{},retry{};
    unsigned count=1;
    Box box() const {auto a=cell.position();return {a,a+Vec{1,double(count),1}};}
};
struct LeafBody {
    std::array<std::shared_ptr<Slot>,2> slots;
    std::array<Model,2> models;
    vegetation::Receipt receipt;
    HingedLeaf leaf;
    std::optional<LeafState> bind;
    Vec center;
    Cell lower;
    unsigned count{};
    bool currentOpen{},targetOpen{};
    uint64_t requested{};
    size_t faces{};
    bool ready() const {return bind && models[0] && (count==1 || models[1]);}

    template<class World> void retire(World& world) {
        for(unsigned i=0;i<count;++i) if(slots[i] && slots[i]->retire())
            world.fallback({lower.x,lower.y+int(i),lower.z});
        receipt={};
        slots={};models={};
    }
    void emit(BlockSource& source,double atTime,std::vector<Sample>& output) const {
        auto const& motion=leaf.motion();
        auto const look=motion.appearance();
        if(!look.drawable()) return;
        auto a=*motion.pose(0,0.),b=*motion.pose(0,atTime);
        for(unsigned i=0;i<count;++i) {
            auto const& mesh=models[i];
            auto const local=mesh->center+Vec{0,double(i),0};
            auto const light=source.getBrightnessPair(pos(lower,int(i)));
            output.push_back({mesh,capture::relative(a,*bind,currentOpen,center,local,look.scale),
                capture::relative(b,*bind,currentOpen,center,local,look.scale),look.scale,look.alpha,
                light.sky->mValue,light.block->mValue,true});
        }
    }
};
struct Signs {
    Solver solver;
    std::vector<Segment> blocks;
    std::vector<uint64_t> ids;
};
struct Metrics {
    uint64_t doors{},traps{},signs{},rebinds{},updates{},badState{},badShape{},moves{},hits{},draws{},cuts{},errors{};
};

class Runtime {
    std::map<Key,Site> seen;
    std::map<Key,LeafBody> leaves;
    std::map<Key,Signs> signs;
    std::vector<LeafBody> loose;
    bool signHook{};
    Metrics stats;
    static db::Rule const* match(db::Catalog const& rules,Block const& block) {
        if(block.isAir()) return nullptr;
        std::string_view const id=block.getTypeName();
        if(id.starts_with("minecraft:") && !id.ends_with("door") && !id.ends_with("_hanging_sign")) return nullptr;
        auto const* r=rules.findBedrock(id,-1,{false,true,false,0});
        if(!r || r->type==db::Type::Vine) return nullptr;
        if(r->type==db::Type::HangingSign) return ceiling(block)?r:nullptr;
        if(block.getBlockType().getBlockEntityType()!=BlockActorType::Undefined) return nullptr;
        return r;
    }
    template<class World>
    void drop(World& world,Key k) {
        auto it=leaves.find(k);
        if(it!=leaves.end()) {it->second.retire(world);leaves.erase(it);}
        signs.erase(k);
    }
    template<class World>
    void release(World& world,LeafBody& live) {
        if(!live.ready() || !live.receipt.confirmed || loose.size()>=16) return;
        LeafBody fallen;
        auto timing=world.rules.global();
        if(timing.lifetime==4. && timing.variance==3.) {
            timing.lifetime=::physics_pro::debris::compact::lifetime;
            timing.variance=::physics_pro::debris::compact::variance;
        }
        if(!live.leaf.detach(live.lower,fallen.leaf,{world.roll(),{world.roll(),world.roll(),world.roll()}},
                             timing) || fallen.leaf.motion().expired()) return;
        fallen.models=live.models;fallen.lower=live.lower;fallen.center=live.center;fallen.bind=live.bind;
        fallen.currentOpen=live.currentOpen;fallen.count=live.count;fallen.faces=live.faces;
        loose.push_back(std::move(fallen));++stats.cuts;
    }

    template<class World,class Scene,class Targets>
    bool updateLeaf(World& world,Scene& scene,Site const& site,LeafBody& live,Targets& targets,
                    bool drawable,uint64_t oldTick,int result,std::vector<Sample>& output,size_t& faces) {
        auto& source=scene.terrain.source;
        auto const base=site.cell;
        bool const door=site.rule->type==db::Type::Door;
        auto const& lower=source.getBlock(pos(base));
        if(match(world.rules,lower)!=site.rule) {
            if(lower.isAir() || lower.getMaterial().mLiquid) release(world,live);
            return false;
        }
        auto const& upper=door?source.getBlock(pos(base,1)):lower;
        auto const opened=lower.template getState<bool>(VanillaStates::OpenBit());
        auto const side=door?upper.template getState<bool>(VanillaStates::DoorHingeBit()):
                             lower.template getState<bool>(VanillaStates::UpsideDownBit());
        if(!opened || !side || (door && (match(world.rules,upper)!=site.rule ||
           lower.template getState<bool>(VanillaStates::UpperBlockBit()).value_or(true) ||
           !upper.template getState<bool>(VanillaStates::UpperBlockBit()).value_or(false)))) {
            ++stats.badState;return false;
        }
        auto makeSlot=[](Block const& b) {
            std::optional<uint64_t> other;
            if(auto value=b.getState<bool>(VanillaStates::OpenBit())) {
                auto next=b.setState<bool>(VanillaStates::OpenBit(),!*value);
                if(next && next->getTypeName()==b.getTypeName() &&
                   next->getState<bool>(VanillaStates::OpenBit())==!*value) other=next->mSerializationIdHash;
            }
            return std::make_shared<Slot>(b.mSerializationIdHash,vegetation::Fixture::None,0,other);
        };
        auto matches=[&](unsigned index,Block const& block) {
            auto const& slot=live.slots[index];
            return slot && (slot->state==block.mSerializationIdHash ||
                (live.ready() && slot->covers(block.mSerializationIdHash)));
        };
        if(!matches(0,lower) || (door && !matches(1,upper))) {
            live.retire(world);
            live.lower=base;live.count=site.count;live.requested=world.age;
            live.slots[0]=makeSlot(lower);
            world.touch(base);
            if(door) {
                live.slots[1]=makeSlot(upper);
                world.touch({base.x,base.y+1,base.z});
            }
            ++stats.rebinds;
        }
        std::array<Model,2> acquired;
        bool complete=true;
        for(unsigned i=0;i<live.count;++i) {
            auto const& slot=live.slots[i];
            if(slot->rejected()) {++stats.badShape;return false;}
            targets.emplace(Key{base.x,base.y+int(i),base.z},slot);
            acquired[i]=slot->read();
            if(!acquired[i]) complete=false;
        }
        if(!complete) return world.age-live.requested<=60;
        if(acquired!=live.models) {
            auto const geometry=capture::bounds(std::span{acquired}.first(live.count));
            if(!geometry) {++stats.badShape;return false;}
            auto const kind=door?Leaf::Door:Leaf::Trapdoor;
            std::optional<LeafState> desired;
            if(live.bind && live.bind->right==(door && *side) && live.bind->top==(!door && *side)) {
                auto copy=*live.bind;
                copy.open=*opened;
                if(capture::matches(*geometry,capture::expected(copy))) desired=copy;
            }
            if(!desired) desired=capture::resolve(kind,*opened,door && *side,!door && *side,*geometry,
                                                   (!door && !*opened)?vertical(lower):std::optional<Box>{});
            if(!desired) {++stats.badShape;return false;}
            if(!live.bind || live.bind->facing!=desired->facing || live.bind->right!=desired->right ||
               live.bind->top!=desired->top || live.bind->kind!=desired->kind) {
                if(!live.leaf.initialize(base,*desired,*geometry,site.rule->leaf())) return false;
                live.bind=desired;
                live.center=geometry->center();
            }
            live.currentOpen=*opened;
            live.models=acquired;
            live.faces=2*(acquired[0]->quads.size()+(door?acquired[1]->quads.size():0));
            live.receipt={};
        }
        if(live.targetOpen!=*opened) ++stats.moves;
        live.targetOpen=*opened;
        if(!live.leaf.setOpen(base,*opened)) return false;
        scene.own=site.box();
        auto const step=live.leaf.advance(.05,scene);
        stats.hits+=step.contacts;
        bool const present=drawable && step.steps==2 && faces+live.faces<=debris::particles::faceCap;
        bool const visible=live.receipt.ready(world.age,present,oldTick,result);
        for(unsigned i=0;i<live.count;++i) {
            if(live.slots[i]->permit(visible?live.models[i]:Model{})) {
                Cell const at{base.x,base.y+int(i),base.z};
                if(visible) world.touch(at);else world.fallback(at);
            }
        }
        if(present) {
            live.emit(source,1.,output);
            live.receipt.sent=world.age;
            faces+=live.faces;
            ++stats.draws;
        }
        ++stats.updates;
        return true;
    }

    template<class World,class Scene>
    bool updateSigns(World& world,Scene& scene,Site const& site,Signs& stack,SignFrame& next) {
        auto& source=scene.terrain.source;
        auto const p=site.cell;
        if(p.y>source.getMinHeight() && ceiling(source.getBlock(pos(p,-1)))) return false;
        std::vector<uint64_t> ids;
        std::vector<Segment> parts;
        for(int i=0;i<=16 && p.y+i<source.getMaxHeight();++i) {
            auto const& b=source.getBlock(pos(p,i));
            auto const* rule=match(world.rules,b);
            if(!rule || rule->type!=db::Type::HangingSign) break;
            if(i==16 || (!i && rule!=site.rule)) return false;
            auto const& type=static_cast<HangingSignBlock const&>(b.getBlockType());
            auto const turn=capture::signRotation(type.getYRotationInDegrees(b));
            auto const box=visual(b);
            bool const v=HangingSignBlock::_isVShapedChainAttached(b);
            if(!turn || !box.valid() || (!v && !HangingSignBlock::_isDoubleChainAttached(b))) {
                ++stats.badState;return false;
            }
            ids.push_back(b.mSerializationIdHash);
            parts.push_back({{p.x,p.y+i,p.z},Kind::Sign,box.center(),box.size(),uint32_t(i),v,*turn});
        }
        if(ids.empty()) return false;
        if(stack.ids!=ids) {
            if(!db::initializeSigns(stack.solver,*site.rule,parts)) return false;
            stack.ids=std::move(ids);
            stack.blocks=std::move(parts);
        }
        scene.own=site.box();
        scene.own.max.y=double(p.y)+stack.blocks.size();
        auto const step=stack.solver.advance(.05,scene);
        stats.hits+=step.contacts;
        if(step.steps!=2) return true;
        for(size_t i=0;i<stack.blocks.size();++i) {
            auto const index=stack.blocks.size()-1-i;
            auto const& piece=stack.blocks[index];
            next.poses.emplace(key(piece.cell),capture::SignDraw{stack.ids[index],piece.cell.position()+piece.offset,
                *stack.solver.pose(i,0.),*stack.solver.pose(i)});
        }
        ++stats.updates;
        return true;
    }
public:
    void start(db::Draft const& draft) {
        if(std::any_of(draft.rows.begin(),draft.rows.end(),[](auto const& row){return row.type==db::Type::HangingSign;}))
            signHook=enableSigns();
    }
    void report() const {
        ll::mod::NativeMod::current()->getLogger().info(
            "Hardware doors {} trapdoors {} signs {} requests {} steps {} stateRejected {} shapeRejected {} "
            "toggles {} contacts {} published {} releases {} errors {}",
            stats.doors,stats.traps,stats.signs,stats.rebinds,stats.updates,stats.badState,stats.badShape,
            stats.moves,stats.hits,stats.draws,stats.cuts,stats.errors);
    }
    bool active() const {return !leaves.empty() || !signs.empty() || !loose.empty();}
    template<class World> void clear(World& world) {
        publishSigns({});
        for(auto& [k,v]:leaves) v.retire(world);
        leaves.clear();signs.clear();seen.clear();loose.clear();
    }
    static db::Rule const* classify(db::Catalog const& rules,Block const& block) {
        return match(rules,block);
    }
    template<class World> void discover(World& world,BlockSource& source,Cell p,Block const& block,db::Rule const* rule) {
        bool const door=rule->type==db::Type::Door;
        if(door && (p.y+1>=source.getMaxHeight() || block.getState<bool>(VanillaStates::UpperBlockBit()).value_or(true))) return;
        if(rule->type==db::Type::HangingSign && (!signHook ||
           (p.y>source.getMinHeight() && ceiling(source.getBlock(pos(p,-1)))))) return;
        auto const k=key(p);
        if(seen.size()>=1024 && !seen.contains(k)) return;
        auto& row=seen[k];
        if(row.rule!=rule) {drop(world,k);row={p,rule,world.age,0,door?2u:1u};}
        row.seen=world.age;
    }
    // Keep the same ordering for foliage alone and mixed hardware scenes.
    // An invalid plant can yield its slot to either type of object.
    template<class World,class List,class Accept>
    void choose(World& world,List& plants,Cell eye,Vec camera,BlockSource& source,Accept accept) {
        auto const limit=world.rules.global().maxLoadedDynamicBlocks;
        if(seen.empty()) {
            db::nearestEligible(plants,limit,[](auto const* a,auto const* b){
                return db::preferBlock(a->needsModel,a->distance,key(a->bottom),b->needsModel,b->distance,key(b->bottom));
            },[&](auto* plant){return accept(*plant);});
            return;
        }
        struct Choice {double distance;Key k;typename List::value_type plant;bool needsModel{};};
        std::vector<Choice> list;
        list.reserve(plants.size()+seen.size());
        for(auto* p:plants) list.push_back({p->distance,key(p->bottom),p,p->needsModel});
        for(auto it=seen.begin();it!=seen.end();) {
            auto const& row=it->second;
            if(world.age-row.seen>600 || !vines::inRange(eye,row.cell.x>>4,row.cell.z>>4,world.rules.global()) ||
               !source.hasChunksAt(pos(row.cell),0,false)) {
                drop(world,it->first);
                it=seen.erase(it);
                continue;
            }
            if(row.retry<=world.age) list.push_back({vines::distanceSquared(camera,row.box()),it->first,nullptr});
            ++it;
        }
        std::set<Key> selected;
        db::nearestEligible(list,limit,[](Choice const& a,Choice const& b){
            return db::preferBlock(a.needsModel,a.distance,a.k,b.needsModel,b.distance,b.k);
        },[&](Choice const& item){
            if(item.plant)return accept(*item.plant);
            auto const k=item.k;
            auto const type=seen.at(k).rule->type;
            selected.insert(k);
            if(type==db::Type::HangingSign) {
                if(signs.try_emplace(k).second) ++stats.signs;
            } else if(leaves.try_emplace(k).second) {
                if(type==db::Type::Door) ++stats.doors;else ++stats.traps;
            }
            return true;
        });
        for(auto it=leaves.begin();it!=leaves.end();) {
            if(selected.contains(it->first)) {++it;continue;}
            it->second.retire(world);it=leaves.erase(it);
        }
        std::erase_if(signs,[&](auto const& entry){return !selected.contains(entry.first);});
    }
    template<class World,class Scene,class Targets>
    void advance(World& world,Scene& scene,Targets& targets,bool drawable,uint64_t oldTick,int result,
                 std::vector<Sample>& output,size_t& faces) {
        if(!active()) {publishSigns({});return;}
        auto run=[&](auto& collection,auto update) {
            for(auto i=collection.begin();i!=collection.end();) {
                auto& site=seen.at(i->first);
                bool ok=false;
                try {ok=update(site,i->second);} catch(std::exception const&) {++stats.errors;}
                if(ok) {site.seen=world.age;++i;continue;}
                auto const k=i->first;
                site.retry=world.age+20;
                ++i;
                drop(world,k);
            }
        };
        run(leaves,[&](auto const& site,auto& live){
            return updateLeaf(world,scene,site,live,targets,drawable,oldTick,result,output,faces);
        });
        if(!signs.empty()) {
            auto frame=std::make_shared<SignFrame>();
            frame->dimension=world.dimension;
            run(signs,[&](auto const& site,auto& stack){return updateSigns(world,scene,site,stack,*frame);});
            publishSigns(frame->poses.empty()?nullptr:frame);
        } else publishSigns({});
        scene.own={{},{}};
        auto& source=scene.terrain.source;
        for(auto it=loose.begin();it!=loose.end();) {
            auto& fallen=*it;
            if(!source.hasChunksAt(pos(fallen.lower),0,false) || !fallen.leaf.advance(.05,scene).steps ||
               fallen.leaf.motion().expired()) {it=loose.erase(it);continue;}
            if(drawable && faces+fallen.faces<=debris::particles::faceCap) {
                fallen.emit(source,1.,output);
                faces+=fallen.faces;
            }
            ++it;
        }
    }
};
} // namespace physics_pro::hardware::client
