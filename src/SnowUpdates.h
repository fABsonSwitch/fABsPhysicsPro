#pragma once
#include "SnowTerrain.h"
#include <map>
#include <span>
#include <vector>

namespace physics_pro::snow_terrain {
enum class Work { Lod, TrackHalo, Track, PlayerHalo, Player };
struct Region {
    Cell low,high;  // inclusive world coordinates inside one 16-block section
    bool player;
    Work work=Work::Lod;
};

// A batch has one owner on the level thread. Drain or discard it explicitly
// before the next batch. Never request a rebuild of the complete world.
class Changes {
    std::map<Cell,Region> regions;
    static Cell section(Cell p) {
        for(auto& x:p) x=blockAt(x,16);
        return p;
    }
public:
    void touch(Cell block,bool player=false,bool track=false) {
        for(auto v:block) if(v<-INT32_MAX/8 || v>INT32_MAX/8) return;
        Cell low=block,high=block;
        for(int i=0;i<3;++i){--low[i];++high[i];}
        Cell const first=section(low),last=section(high),owner=section(block);
        for(int x=first[0];x<=last[0];++x)
        for(int y=first[1];y<=last[1];++y)
        for(int z=first[2];z<=last[2];++z) {
            Cell const key{x,y,z};
            // Changed density precedes LOD requests. At section boundaries send
            // the actual imprint before the adjacent one-voxel halo.
            Region r{low,high,player};
            if(player) r.work=track && key==owner ? Work::Player : Work::PlayerHalo;
            else if(track) r.work=key==owner ? Work::Track : Work::TrackHalo;
            for(int i=0;i<3;++i) {
                r.low[i]=std::max(r.low[i],key[i]*16);
                r.high[i]=std::min(r.high[i],key[i]*16+15);
            }
            auto [it,inserted]=regions.try_emplace(key,r);
            if(!inserted) {
                auto& old=it->second;
                old.player|=r.player;
                old.work=std::max(old.work,r.work);
                for(int i=0;i<3;++i) {
                    old.low[i]=std::min(old.low[i],r.low[i]);
                    old.high[i]=std::max(old.high[i],r.high[i]);
                }
            }
        }
    }
    size_t pending() const {return regions.size();}
    template<class Accept>
    size_t drain(size_t budget,Accept&& accept) {
        size_t sent=0,attempts=0;
        for(auto work:{Work::Player,Work::PlayerHalo,Work::Track,Work::TrackHalo,Work::Lod}) {
            for(auto i=regions.begin();i!=regions.end() && attempts<budget;) {
                if(i->second.work!=work) {++i;continue;}
                ++attempts;
                if(accept(i->second)) {
                    ++sent;
                    i=regions.erase(i);
                } else ++i;
            }
        }
        return sent;
    }
};

// Publish a complete revision before dispatching changes to the renderer.
// find() remains valid until this snapshot is replaced.
class Snapshot {
    std::vector<FppSnowBlockV1> data;
    static Cell key(FppSnowBlockV1 const& s){return {s.x,s.y,s.z};}
    static bool equivalent(FppSnowBlockV1 const& a,FppSnowBlockV1 const& b) {
        int const n=a.resolution;
        return a.layers==b.layers && n==b.resolution &&
               std::equal(a.density,a.density+n*n*n,b.density);
    }
public:
    FppSnowBlockV1 const* find(Cell p) const {
        auto i=std::lower_bound(data.begin(),data.end(),p,[](auto const& a,Cell b){return key(a)<b;});
        return i!=data.end() && key(*i)==p ? &*i : nullptr;
    }
    bool assign(std::span<FppSnowBlockV1 const> source) {
        if(source.size()>FPP_SNOW_MAX_BLOCKS_V1) return false;
        for(auto const& b:source) {
            if(b.reserved || b.layers<1 || b.layers>8 || (b.resolution!=2 && b.resolution!=4)) return false;
            for(auto v:key(b)) if(v<-INT32_MAX/8 || v>INT32_MAX/8) return false;
        }
        std::vector<FppSnowBlockV1> next(source.begin(),source.end());
        auto less=[](auto const& a,auto const& b){return key(a)<key(b);};
        if(!std::is_sorted(next.begin(),next.end(),less)) std::sort(next.begin(),next.end(),less);
        for(size_t i=1;i<next.size();++i) if(key(next[i-1])==key(next[i])) return false;
        next.swap(data);
        return true;
    }
    void diff(Snapshot const& old,Changes& out) const {
        auto a=old.data.begin(),b=data.begin();
        while(a!=old.data.end() || b!=data.end()) {
            if(b==data.end() || (a!=old.data.end() && key(*a)<key(*b))) {
                out.touch(key(*a),false,true);
                ++a;
            } else if(a==old.data.end() || key(*b)<key(*a)) {
                out.touch(key(*b),b->priority!=0,true);
                ++b;
            } else {
                if(!equivalent(*a,*b)) out.touch(key(*b),b->priority!=0,true);
                ++a;
                ++b;
            }
        }
    }
};
}
