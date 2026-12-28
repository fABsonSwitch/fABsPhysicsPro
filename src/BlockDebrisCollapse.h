#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <string_view>
#include <vector>

namespace physics_pro::debris::collapse {
using Pos=std::array<int,3>;
enum class Cell {Unknown,Air,Water,Lava,Web,Protected,Other};
inline Cell classify(std::string_view id) {
    if(id.starts_with("minecraft:")) id.remove_prefix(10);
    if(id.empty()) return Cell::Unknown;
    if(id=="air" || id=="cave_air" || id=="void_air") return Cell::Air;
    if(id=="water" || id=="flowing_water") return Cell::Water;
    if(id=="lava" || id=="flowing_lava") return Cell::Lava;
    if(id=="web" || id=="cobweb") return Cell::Web;
    if(id=="bedrock" || id=="obsidian" || id=="portal" || id=="nether_portal" ||
       id=="end_portal" || id=="end_portal_frame") return Cell::Protected;
    return Cell::Other;
}
inline bool canFall(Cell self,Cell below) {
    return (self==Cell::Other || self==Cell::Web) &&
           (below==Cell::Air || below==Cell::Water || below==Cell::Lava || below==Cell::Web);
}
enum class Limit {Hard,JavaGroup};
struct Rules {
    bool enabled=true;
    unsigned maxObjects=100,speed=10;
    bool dropBlocks=true;
    Limit limit=Limit::Hard;
};
struct Removal {Pos block;bool drop;};
struct Batch {
    std::vector<Removal> removals;
    unsigned rounds{},checked{};
    bool done{},limited{};
};

// One independent dry-run chain per completed player break. No game writes.
// The reader returns Unknown for unloaded cells and inaccessible regions.
// A shadow of previously removed cells makes same-tick cascades observable.
class Plan {
    static constexpr unsigned cap=10000;
    Rules rules{};
    uint64_t ticks=0;
    std::vector<Pos> frontier;
    std::set<Pos> checked,removed;
    static bool valid(Pos p) {
        return p[0]>=-30000000 && p[0]<=30000000 && p[2]>=-30000000 && p[2]<=30000000 &&
               p[1]>=-65536 && p[1]<=65536;
    }
    // Java puts the next wave of unique coordinates into a fresh set.
    // A position is examined only once, so even a different order within
    // the same wave can change which neighbors have lost support.
    static void orderFrontier(std::vector<Pos>& wave) {
        if(wave.size()<2) return;
        // JOML 1.10.9 Vector3i and fastutil 8.5.19, with 32-bit wrap.
        // Store indices plus one to leave zero free for an unused slot.
        auto place=[&](std::vector<unsigned>& table,unsigned item) {
            uint32_t key=1;
            for(int v:wave[item-1]) key=31u*key+uint32_t(v);
            key*=0x9e3779b9u;
            auto const mask=table.size()-1;
            size_t index=(key^(key>>16))&mask;
            while(table[index]) index=(index+1)&mask;
            table[index]=item;
        };
        std::vector<unsigned> table(32);
        for(unsigned item=1;item<=wave.size();++item) {
            place(table,item);
            if(item>table.size()*3/4) {
                std::vector<unsigned> larger(table.size()*2);
                for(auto i=table.rbegin();i!=table.rend();++i)
                    if(*i) place(larger,*i);
                table.swap(larger);
            }
        }
        std::vector<Pos> ordered;
        ordered.reserve(wave.size());
        for(auto i=table.rbegin();i!=table.rend();++i)
            if(*i) ordered.push_back(wave[*i-1]);
        wave.swap(ordered);
    }
public:
    Plan(Pos broken,Rules options={}) : rules(options) {
        if(rules.enabled && valid(broken) && rules.maxObjects<=cap &&
           (rules.maxObjects || rules.limit==Limit::JavaGroup)) {
            frontier.push_back(broken);
            checked.insert(broken);
            removed.insert(broken);
        }
    }
    bool done() const {return frontier.empty();}
    size_t fallen() const {return removed.empty()?0:removed.size()-1;}
    template<class Read>
    Batch step(Read&& read) {return step(read,[](Pos){return true;});}
    // Cells that are not owned may still support a block, but never fall.
    template<class Read,class Own>
    Batch step(Read&& read,Own&& owned) {
        Batch batch;
        if(done()) {batch.done=true;return batch;}
        auto const stepIndex=ticks++;
        if(rules.speed && stepIndex%rules.speed) return batch;
        auto cell=[&](Pos p){
            if(!valid(p)) return Cell::Unknown;
            return removed.contains(p)?Cell::Air:read(p);
        };
        do {
            ++batch.rounds;
            std::vector<Pos> next;
            for(auto const& parent:frontier) {
                for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) for(int z=-1;z<=1;++z) {
                    if(!(x||y||z)) continue;
                    Pos p{parent[0]+x,parent[1]+y,parent[2]+z};
                    if(!valid(p) || !checked.insert(p).second) continue;
                    ++batch.checked;
                    if(!owned(p)) continue;
                    auto const self=cell(p);
                    if(self!=Cell::Other && self!=Cell::Web) continue;
                    auto below=p;
                    --below[1];
                    if(!canFall(self,cell(below))) continue;
                    removed.insert(p);
                    batch.removals.push_back({p,rules.dropBlocks});
                    next.push_back(p);
                    if(fallen()>=cap || (rules.limit==Limit::Hard && fallen()>=rules.maxObjects)) {
                        batch.limited=batch.done=true;
                        frontier.clear();
                        return batch;
                    }
                }
                // Java checks strictly greater only after all neighbors of
                // this parent. Keep this behavior opt-in in the dry run.
                if(fallen()>rules.maxObjects) {
                    batch.limited=batch.done=true;
                    frontier.clear();
                    return batch;
                }
            }
            orderFrontier(next);
            frontier.swap(next);
        } while(!rules.speed && !done());
        batch.done=done();
        return batch;
    }
};
}
