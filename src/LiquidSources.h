#pragma once
#include "LiquidFlowAudio.h"
#include <span>

namespace physics_pro::liquid {
struct SourceCell {uint32_t state;bool airOrWater;};
struct Source {BlockKey key;Outlet outlet;bool fresh;std::optional<uint32_t> lastState{};};
struct Hit {BlockKey block;Outlet face;};
enum class Change { None,Added,Removed };
struct Toggle {Change change{};BlockKey key{};};

// Client input is supplied explicitly. No global use, item or block changes.
class Sources {
    std::array<Source,32> values{};
    size_t count=0;
    bool held=false;
    size_t find(BlockKey p) const {
        size_t i=0;
        while(i<count && values[i].key!=p) ++i;
        return i;
    }
    std::optional<BlockKey> along(Vector eye,Vector direction) const {
        double const norm=std::hypot(direction.x,direction.y,direction.z);
        if(!finiteSplashVector(eye) || !std::isfinite(norm) || norm<1.e-9) return {};
        double const origin[]{eye.x,eye.y,eye.z};
        double const d[]{6.*direction.x/norm,6.*direction.y/norm,6.*direction.z/norm};
        double closest=1.;
        std::optional<BlockKey> ret;
        for(auto const& s:active()) {
            double const low[]{s.key.x-.25,s.key.y-.25,s.key.z-.25};
            double lo=0.,hi=1.;
            for(int i=0;i<3;++i) {
                double a=low[i]-origin[i],b=a+1.5;
                if(std::abs(d[i])<1.e-7) {
                    if(a>0. || b<0.) {hi=-1.;break;}
                } else {
                    a/=d[i];b/=d[i];
                    lo=std::max(lo,std::min(a,b));
                    hi=std::min(hi,std::max(a,b));
                }
            }
            if(lo>0. && lo<=hi && lo<closest) {ret=s.key;closest=lo;}
        }
        return ret;
    }
public:
    std::span<Source const> active() const {return {values.data(),count};}
    void clear(){count=0;held=false;}
    // PhysicsWorld uses the camera and integer source position, not the
    // centre of the supporting block. An unloaded cell isn't a block update.
    template<class Read,class Retire>
    void reconcile(Vector camera,Read&& read,Retire&& retire) {
        size_t kept=0;
        for(size_t i=0;i<count;++i) {
            auto& source=values[i];
            auto const p=source.key;
            double const x=camera.x-p.x,y=camera.y-p.y,z=camera.z-p.z;
            bool stop=x*x+y*y+z*z>16384.;
            if(!stop) {
                if(auto cell=read(p)) {
                    stop=source.lastState && *source.lastState!=cell->state && !cell->airOrWater;
                    source.lastState=cell->state;
                }
            }
            if(stop) retire(p);
            else {
                if(kept!=i) values[kept]=source;
                ++kept;
            }
        }
        count=kept;
    }
    bool remove(BlockKey key) {
        size_t index=find(key);
        if(index==count) return false;
        for(size_t i=index+1;i<count;++i) values[i-1]=values[i];
        --count;return true;
    }
    bool add(BlockKey p,Outlet direction) {
        if(!p.valid() || !batch(p,direction,1,true) || count==values.size() || find(p)<count) return false;
        values[count++]={p,direction,true};
        return true;
    }
    Toggle input(bool useDown,bool screenOpen,bool sneaking,bool stick,std::optional<Hit> hit,
                 Vector eye,Vector forward,bool physicalPress=false) {
        if(!useDown) {held=false;return {};}
        // A captured down after a physical release is a new edge even if
        // the previous level tick also sampled the button as down.
        if((held && !physicalPress) || screenOpen) return {};
        held=true;
        if(!sneaking || !stick) return {};
        if(!hit) {
            auto target=along(eye,forward);
            if(target && remove(*target)) return {Change::Removed,*target};
            return {};
        }
        auto opposite=batch(hit->block,hit->face,1,false);
        if(!opposite) return {};
        auto const b=hit->block,s=opposite->spawnCell;
        BlockKey p{b.x+(b.x-s.x),b.y+(b.y-s.y),b.z+(b.z-s.z)};
        if(remove(p)) return {Change::Removed,p};
        if(remove(b)) return {Change::Removed,b};
        if(add(p,hit->face)) return {Change::Added,p};
        return {};
    }
    template<class Admit>
    uint32_t produce(int amount,FlowAudio& flow,Admit&& admit) {
        uint32_t total=0;
        for(size_t i=0;i<count;++i) {
            auto& s=values[i];
            auto submit=[&](bool initial) {
                auto b=batch(s.key,s.outlet,amount,initial);
                if(!b || total>=pendingLimit) return;
                b->count=std::min(b->count,pendingLimit-total);
                auto n=std::min(b->count,uint32_t(admit(*b)));
                total+=flow.accepted(b->spawnCell,n);
            };
            if(s.fresh) {submit(true);flow.add(s.key);s.fresh=false;}
            submit(false);
        }
        return total;
    }
};
}
