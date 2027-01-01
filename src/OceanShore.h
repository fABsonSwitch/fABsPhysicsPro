#pragma once
#include "OceanMask.h"
#include <cmath>

namespace physics_pro::classic {

// The obstruction field around the local player. Crossing its margin queues
// more columns than one tick may read. Until those arrive, the last complete
// field still answers wherever its own data reaches. It never answers for
// another dimension or layer, after a teleport, or beside an unloaded chunk.
// The caller serializes update() with every view() and its use.
class OceanShore {
public:
    static constexpr int radius=8,budget=384;
    // Longest time a replaced field may answer. Ordinary steps need two to four ticks.
    static constexpr int holdTicks=8;
private:
    static constexpr int refreshSide=81,refreshColumns=64;
    // Two more columns than the margin allows. Beyond its taps, edge seeds begin.
    static constexpr int reach=14,taps=reach+1;
    OceanMask mask,held;
    std::uintptr_t world{};
    int x{},z{},refresh{},age{},dryTicks{};
    bool holding{};

    template<class Loaded>
    static bool present(OceanMask const& held,Loaded&& loaded) {
        // At most nine chunks. Shifts round negative coordinates down.
        int const left=(held.centerX()-taps)>>4,right=(held.centerX()+taps)>>4;
        int const top=(held.centerZ()-taps)>>4,bottom=(held.centerZ()+taps)>>4;
        for(int i=left;i<=right;++i) for(int j=top;j<=bottom;++j) if(!loaded(i*16,j*16)) return false;
        return true;
    }
public:
    void clear() {*this={};}
    bool retained() const {return holding;}
    // Never serve wet contacts while crossing a dock. Keep the completed
    // neighbourhood briefly so stepping back into water has no warmup.
    void dry(std::uintptr_t dimension,int px,int pz) {
        if(!world)return;
        if(dimension!=world || !mask.ready() || !mask.within(px,pz,4) || ++dryTicks>holdTicks)
            clear();
    }

    // read(x,y,z) measures one column. loaded(x,z) tests the chunk holding
    // that column. Returns the number of columns read.
    template<class Read,class Loaded>
    int update(std::uintptr_t dimension,int centerX,int centerZ,int layer,Read&& read,Loaded&& loaded) {
        if(!dimension) {clear();return 0;}
        if(dimension!=world || (dryTicks && (mask.moves(centerX,centerZ,layer,radius) || !present(mask,loaded)))) clear();
        dryTicks=0;
        world=dimension;
        x=centerX; z=centerZ;
        if(mask.ready()) {
            holding=false;
            if(mask.moves(x,z,layer,radius) && mask.layerY()==layer && mask.within(x,z,reach)) {
                held=mask;
                holding=true;
                age=0;
            }
            // Refresh the local obstruction field without scanning the entire
            // volume every tick. The column directly below the player comes first.
            mask.invalidate(x,z);
            for(int i=0;i<refreshColumns;++i) {
                int const n=refresh;
                refresh=(n+1)%(refreshSide*refreshSide);
                mask.invalidate(x+n%refreshSide-refreshSide/2,z+n/refreshSide-refreshSide/2);
            }
        }
        int reads=mask.update(x,z,layer,radius,read,budget-int(holding));
        if(mask.ready()) holding=false;
        if(holding) {
            holding=++age<=holdTicks && held.layerY()==layer && held.within(x,z,reach) && present(held,loaded);
            if(holding) {
                // An edit below the player must not wait for the new field.
                held.invalidate(x,z);
                reads+=held.finish(read,1);
            }
        }
        return reads;
    }
    // Null means the surface here is unknown. Valid until the next update.
    OceanMask const* view(std::uintptr_t dimension,double px,double pz) const {
        if(dryTicks || !dimension || dimension!=world || !(std::abs(px-x)<=radius && std::abs(pz-z)<=radius)) return nullptr;
        if(mask.ready()) return &mask;
        return holding && held.within(int(std::floor(px)),int(std::floor(pz)),reach) ? &held : nullptr;
    }
};
}
