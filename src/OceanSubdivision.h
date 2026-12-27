#pragma once
#include "Tessellation.h"
#include <cstddef>

namespace physics_pro::ocean_quad {
namespace ts=tessellation;
using Cell=std::array<int,3>; // section minimum, in blocks
using Coords=std::array<ts::UV,4>;
struct Eye { double x{},y{},z{}; };
struct View {
    Eye camera;
    ts::Settings settings;
    ts::Point relative(Cell const& origin) const {
        return {float(origin[0]-camera.x),float(origin[1]-camera.y),float(origin[2]-camera.z)};
    }
    bool usable() const {
        return settings.enabled && std::abs(camera.x)<=30000032 && std::abs(camera.z)<=30000032 &&
            std::abs(camera.y)<=100000;
    }
};
inline Cell section(int x,int y,int z) { return {x-(x&15),y-(y&15),z-(z&15)}; }
inline bool boundary(ts::Point a,ts::Point b) {
    return (a.x==b.x && (a.x==0 || a.x==16)) || (a.z==b.z && (a.z==0 || a.z==16));
}
// Asynchronous section rebuilds must agree on their common border, even
// if different camera snapshots produced the two meshes.
inline ts::Levels levels(ts::Quad const& q,Cell origin,View const& view) {
    if(!view.usable()) return {};
    auto result=ts::plan(q,view.relative(origin),view.settings);
    for(int i=0;i<4;++i) {
        auto const& a=q[(i+2)%4];
        auto const& b=q[(i+3)%4];
        if(boundary(a.base,b.base) || (a.weight<=0 && b.weight<=0)) result.outer[i]=1;
    }
    return result;
}
inline uint32_t color(std::array<uint32_t,4> const& values,std::array<float,4> const& w) {
    for(int i=0;i<4;++i) if(w[i]==1.f) return values[i];
    uint32_t out=0;
    for(int shift:{0,8,16,24}) {
        float sum=0;
        for(int i=0;i<4;++i) {
            auto const channel=(values[i]>>shift)&255u;
            // The depth decoder subtracts 130 and clamps at the shoreline.
            sum+=float(shift==24 ? std::max(channel,130u) : channel)*w[i];
        }
        out|=uint32_t(std::clamp(sum+.5f,0.f,255.f))<<shift;
    }
    return out;
}
inline bool fits(size_t before,size_t added,size_t limit) {
    size_t const available=limit ? std::min<size_t>(limit,65532u) : 65532u;
    return before<=available && added<=available-before;
}

struct Patch {
    std::array<Coords,32> quads{};
    size_t count{};
    bool build(ts::Levels const& l) {
        count=0;
        for(int k:l.outer) if(k<1 || k>4) return false;
        int const width=l.horizontal(),height=l.vertical();
        if(width==1 && height==1) return false;
        if(l.outer[0]==l.outer[2] && l.outer[1]==l.outer[3]) {
            for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
                float u=float(x)/width,U=float(x+1)/width;
                float v=float(y)/height,V=float(y+1)/height;
                quads[count++]={{{U,v},{U,V},{u,V},{u,v}}};
            }
            return true;
        }
        // Preserve the exact outer sample set on transitions. Encode the last
        // vertex twice for an unpaired triangle in a quad-list stream.
        ts::Topology grid;
        if(!grid.build(l)) return false;
        for(int i=0;i<grid.indexCount;i+=3) {
            if(count>=quads.size()) return false;
            auto a=grid.uv[grid.indices[i]],b=grid.uv[grid.indices[i+1]],c=grid.uv[grid.indices[i+2]];
            quads[count++]={{a,b,c,c}};
        }
        return count!=0;
    }
};

// A cached terrain section changes only when the camera crosses its adaptive
// distance band. Keep a small dead zone inside that band to avoid dirtying a
// section each tick. A fresh world or changed settings require a new decision.
inline int band(Cell const& origin,View const& view) {
    if(!view.usable()) return 0;
    auto const p=view.relative(origin);
    auto ext=[](float a) { return std::abs(a+8.f)+8.f; };
    auto gap=[](float a) { return std::max(0.f,std::abs(a+8.f)-8.f); };
    float const farDistance=float(std::clamp(view.settings.distance,16,512));
    if(ts::length({gap(p.x),gap(p.y),gap(p.z)})>=farDistance) return 0;
    if(ts::length({ext(p.x),ext(p.y),ext(p.z)})<=std::min(32.f,.5f*farDistance)) return 2;
    return 1;
}
inline bool changed(Cell origin,View previous,View now) {
    int const old=band(origin,previous),next=band(origin,now);
    if(old!=next) return true;
    if(!next || next==2) return false;
    auto const delta=ts::Point{float(previous.camera.x-now.camera.x),float(previous.camera.y-now.camera.y),
                               float(previous.camera.z-now.camera.z)};
    return previous.settings.distance!=now.settings.distance || ts::length(delta)>=8.f;
}

// Only sections that actually emitted an eligible surface enter this table.
// Keep the most recently observed four per bucket. Dropping a record leaves
// its existing terrain mesh intact until Bedrock next rebuilds that section.
class Tracker {
    struct Item {
        Cell origin{};
        View view{};
        uint64_t sequence{};
    };
    std::array<std::array<Item,4>,1024> buckets{};
    uint64_t seq=0;
    size_t cursor=0;
public:
    void clear() {
        for(auto& row:buckets) for(auto& item:row) item.sequence=0;
        cursor=0;
        seq=0;
    }
    void note(Cell origin,View view) {
        uint32_t key=0;
        for(int v:origin) key=key*16777619u ^ uint32_t(v/16);
        key^=key>>16;
        key*=0x7feb352du;
        key^=key>>15;
        auto& row=buckets[key%size_t(buckets.size())];
        Item* target=&row[0];
        for(auto& item:row) {
            if(item.sequence && item.origin==origin) {target=&item;break;}
            if(item.sequence<target->sequence) target=&item;
        }
        *target={origin,view,++seq};
    }
    // One call per level tick. Complete a scan in at most eight ticks with
    // no changes, spreading larger moves across multiple rebuilds.
    template<size_t N>
    size_t requests(View view,std::array<Cell,N>& out) {
        if(!view.usable()) return 0;
        size_t count=0;
        for(size_t i=0;i<512 && count<N;++i) {
            auto& entry=buckets[cursor/4][cursor%4];
            cursor=(cursor+1)%(4*buckets.size());
            if(!entry.sequence || !changed(entry.origin,entry.view,view)) continue;
            out[count++]=entry.origin;
            entry.view=view;
        }
        return count;
    }
};
}
