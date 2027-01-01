#pragma once
#include "OceanClassic.h"
#include <cstdint>
#include <vector>
#include <utility>

namespace physics_pro::classic {

// An exposed source column has positive clearance. Return {} for solid or
// unloaded columns and invalidate when data becomes available. Optional depth
// and height preserve the two separate gates of ProxyOceanLayer.
struct OceanColumn {
    int clearance=0;
    bool flowing=false;
    bool waterlogged=false;
    int depth=0;
    int height=0;
};

// Optional adapter for the signed water levels used by OceanProcessor.
// Input is 1..8 for water, -2 for waterlogged, 0 for air and -1 for solid or
// missing data. The caller decides top visibility from its actual block shapes.
template<class Read>
OceanColumn measureColumn(int x,int y,int z,int range,bool visible,Read&& read) {
    if(!visible || range<2 || range>96 || std::abs(int64_t(x))>=INT32_MAX ||
       std::abs(int64_t(z))>=INT32_MAX || std::abs(int64_t(y))>INT32_MAX-range) return {};
    int const kind=read(x,y,z);
    if(kind<=0 && kind!=-2) return {};
    int const level=kind==-2?8:kind;
    auto drop=[&](int a,int b) {
        int const adjacent=read(a,y,b);
        return adjacent==-2?level-8:adjacent>0?level-adjacent:0;
    };
    bool const flow=drop(x-1,z)!=drop(x+1,z) || drop(x,z-1)!=drop(x,z+1);
    if(flow) return {0,kind>0};
    int depth=1,height=1;
    while(depth<range && read(x,y-depth,z)>0) ++depth;
    while(height<range && read(x,y+height,z)==0) ++height;
    return {std::min(depth,height),false,kind==-2,depth,height};
}

class OceanMask {
    enum : uint8_t { Known=1, Flow=2, Logged=4 };
    struct Node {
        uint8_t clearance=0, depth=0, height=0, flags=0, horizontal=0, filtered=0;
    };
    std::vector<Node> cells;
    std::vector<int> pending;
    std::vector<uint8_t> line,rows,cols;
    size_t cursor=0;
    int startX=0,startZ=0,level=0,width=0,range=0;
    uint64_t generation=0;
    bool dirty=false,full=false;
    int index(int x,int z) const {
        int64_t const dx=int64_t(x)-startX,dz=int64_t(z)-startZ;
        return dx<0 || dz<0 || dx>=width || dz>=width ? -1 : int(dx+dz*width);
    }
    Node const* find(int x,int z) const {
        int const i=index(x,z);
        return i>=0 && (cells[i].flags&Known) ? &cells[i] : nullptr;
    }
    void queue(int x,int z) {
        int const i=z*width+x;
        if(!(cells[i].flags&Known)) pending.push_back(i);
    }

    void move(int x,int z,int y,int half,int newRange) {
        int const side=2*half+1;
        int const x0=x-half,z0=z-half;
        std::vector<Node> next(size_t(side)*side);
        if(width && y==level && range==newRange) {
            int const left=std::max(startX,x0),right=std::min(startX+width,x0+side);
            int const top=std::max(startZ,z0),bottom=std::min(startZ+width,z0+side);
            if(left<right) for(int row=top;row<bottom;++row)
                std::copy_n(cells.begin()+(row-startZ)*width+(left-startX),right-left,
                            next.begin()+(row-z0)*side+(left-x0));
        }
        cells.swap(next);
        width=side; range=newRange; level=y;
        startX=x0; startZ=z0;
        rows.assign(width,1);
        cols.assign(width,1);
        line.resize(width);
        dirty=full=true;
        pending.clear();
        cursor=0;
        queue(half,half);
        // Visit complete square rings. A small read budget fills the center first.
        for(int r=1;r<=half;++r) {
            int const a=half-r,b=half+r;
            for(int j=a;j<b;++j) {
                queue(j,a);queue(b,j);queue(a+b-j,b);queue(a,a+b-j);
            }
        }
    }
    void sweep() {
        line.front()=std::max(line.front(),uint8_t(range));
        line.back()=std::max(line.back(),uint8_t(range));
        for(int k=1;k<width;++k) if(line[k-1]>line[k]+1) line[k]=uint8_t(line[k-1]-1);
        for(int k=width-2;k>=0;--k) if(line[k+1]>line[k]+1) line[k]=uint8_t(line[k+1]-1);
    }
    void filter() {
        if(!dirty) return;
        for(int z=0;z<width;++z) if(rows[z]) {
            auto* row=cells.data()+z*width;
            for(int x=0;x<width;++x) line[x]=uint8_t(range+1-row[x].clearance);
            sweep();
            for(int x=0;x<width;++x) if(full || row[x].horizontal!=line[x]) {
                row[x].horizontal=line[x];
                cols[x]=1;
            }
            rows[z]=0;
        }
        for(int x=0;x<width;++x) if(cols[x]) {
            for(int z=0;z<width;++z) line[z]=cells[z*width+x].horizontal;
            sweep();
            for(int z=0;z<width;++z) cells[z*width+x].filtered=line[z];
            cols[x]=0;
        }
        full=dirty=false;
        ++generation;
    }
    static OceanColumn convert(OceanColumn c) {return c;}
    static OceanColumn convert(int clearance) {return {clearance};}
    void store(int i,OceanColumn c) {
        auto& n=cells[i];
        int const d=std::clamp(c.clearance,0,range);
        n.clearance=uint8_t(c.waterlogged || c.flowing?0:d);
        n.depth=uint8_t(std::clamp(c.depth>0?c.depth:d,0,range));
        n.height=uint8_t(std::clamp(c.height>0?c.height:d,0,range));
        n.flags=uint8_t(Known | (c.flowing?Flow:0) | (c.waterlogged?Logged:0));
        rows[i/width]=1;
        dirty=true;
    }
    float gated(int x,int z,double offset) const {
        for(int i=x-1;i<=x;++i) for(int j=z-1;j<=z;++j) {
            auto const* c=find(i,j);
            if(!c || (offset>=0?c->height:c->depth)<=std::abs(offset)) return 0.f;
        }
        return texel(x,z);
    }
public:
    // This limit bounds memory per layer and is independent of Java's 2..96 block search range.
    static constexpr int maxRadius=512;
    // A four-column margin amortizes camera drift. The full search halo plus
    // two columns keeps edge seeds away from usable vertices and bilinear taps.
    static constexpr int slack=4;
    void clear() {
        auto const next=generation+1;
        *this={};
        generation=next;
    }
    bool ready() const {return width>0 && !dirty && cursor==pending.size();}
    int remaining() const {return int(pending.size()-cursor);}
    uint64_t revision() const {return generation;}
    int layerY() const {return level;}
    int centerX() const {return startX+width/2;}
    int centerZ() const {return startZ+width/2;}
    bool within(int x,int z,int distance) const {
        return width && std::abs(int64_t(x)-centerX())<=distance && std::abs(int64_t(z)-centerZ())<=distance;
    }
    // True when update() with these arguments must move to a new area.
    bool moves(int x,int z,int layerY,int radius,int searchRange=32) const {
        return width!=2*(radius+searchRange+2+slack)+1 || layerY!=level || range!=searchRange || !within(x,z,slack);
    }
    int side() const {return width;}

    // The read callback is invoked only here. All queries below are read-only.
    // Complete this call after invalidation and before publishing to a render thread.
    // Maintain one instance per world/layer. Never race updates with readers.
    template<class Read>
    int update(int centerX,int centerZ,int layerY,int radius,Read&& read,
               int columnBudget=INT32_MAX,int searchRange=32) {
        if(radius<0 || radius>maxRadius || searchRange<2 || searchRange>96 ||
           std::abs(int64_t(centerX))>INT32_MAX-1024 || std::abs(int64_t(centerZ))>INT32_MAX-1024) {
            clear();
            return 0;
        }
        if(moves(centerX,centerZ,layerY,radius,searchRange))
            move(centerX,centerZ,layerY,radius+searchRange+2+slack,searchRange);
        return finish(read,columnBudget);
    }
    // Read queued columns without moving.
    template<class Read>
    int finish(Read&& read,int columnBudget=INT32_MAX) {
        int reads=0;
        while(cursor<pending.size() && reads<columnBudget) {
            int const i=pending[cursor];
            store(i,convert(read(startX+i%width,level,startZ+i/width)));
            ++reads;
            ++cursor;
        }
        if(cursor==pending.size()) { pending.clear(); cursor=0; }
        else if(cursor>cells.size()/2) {
            pending.erase(pending.begin(),pending.begin()+cursor);
            cursor=0;
        }
        filter();
        return reads;
    }
    void invalidate(int x,int z) {
        int const i=index(x,z);
        if(i<0 || !(cells[i].flags&Known)) return;
        pending.push_back(i);
        cells[i].flags=0;
        cells[i].clearance=0;
        rows[i/width]=1;
        dirty=true;
    }
    void invalidateChunk(int chunkX,int chunkZ) {
        auto const x=int64_t(chunkX)*16,z=int64_t(chunkZ)*16;
        if(x>=startX+width || z>=startZ+width || x+16<=startX || z+16<=startZ) return;
        for(int i=0;i<16;++i) for(int j=0;j<16;++j) invalidate(int(x)+i,int(z)+j);
    }

    bool hasWater(int x,int z) const {
        auto const* c=find(x,z);
        return c && !(c->flags&Flow) && (c->clearance || (c->flags&Logged));
    }
    OceanColumn column(int x,int z) const {
        auto const* c=find(x,z);
        if(!c) return {};
        return {c->clearance,bool(c->flags&Flow),bool(c->flags&Logged),c->depth,c->height};
    }
    int clearance(int x,int z) const {
        auto const* c=find(x,z);
        return c ? int(c->clearance):0;
    }
    int filteredClearance(int x,int z) const {
        auto const* c=find(x,z);
        return c ? std::clamp(range+1-c->filtered,0,range):0;
    }
    float vertex(int x,int z) const {
        auto const* c=find(x,z);
        if(!c) return 0.f;
        if(c->flags&Flow) return -1.f;
        return 1.f-std::clamp(float(c->filtered+1)/float(range),0.f,1.f);
    }
    float texel(int x,int z) const {
        auto const* c=find(x,z);
        if(!c) return 0.f;
        int const loss=std::clamp(int(float(c->filtered+1)*(256.f/float(range))),0,255);
        return float(255-loss)/255.f;
    }
    float texture(double x,double z,double verticalOffset=0.) const {
        if(!(std::abs(x)<INT32_MAX-4 && std::abs(z)<INT32_MAX-4 && std::isfinite(verticalOffset))) return 0.f;
        int const i=int(std::floor(x)), j=int(std::floor(z));
        float const fx=float(x-i),fz=float(z-j);
        auto row=[&](int n) {
            float const left=gated(i,n,verticalOffset);
            return fx==0.f?left:left+fx*(gated(i+1,n,verticalOffset)-left);
        };
        float const a=row(j);
        return fz==0.f?a:a+fz*(row(j+1)-a);
    }
};
}
