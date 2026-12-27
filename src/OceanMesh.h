#pragma once
#include "OceanMask.h"
#include <span>
#include <vector>

namespace physics_pro::classic {

// Absolute integral horizontal coordinates, heights relative to layerY().
// Subtract the camera in double precision before converting to renderer floats.
struct OceanVertex {
    int x, z;
    float y, baseY, weight;
    float nx=0.f, ny=1.f, nz=0.f;
};

// Owns a snapshot of the selected water faces. Build on the column owner's
// thread, then transfer exclusive ownership to the renderer. No references to
// the source mask or to the height reader survive prepare().
class OceanMesh {
    struct Cell {
        float h;
        bool water;
    };
    struct Corner {
        float base;
        uint32_t id;
    };
    std::vector<OceanVertex> points;
    std::vector<uint32_t> triangles;
    // Rolling halo and vertex lookup. Capacity is retained across moves.
    std::vector<Cell> cells;
    std::vector<Corner> corners;
    int level=0;
    uint64_t generation=0;
    bool prepared=false;

    // The four cells are NW, NE, SW, SE. Use a canonical source owner even
    // on the boundary of a separately built tile. This also fixes the order
    // of floating-point addition when multiple source faces share a corner.
    static float base(Cell const* north,Cell const* south) {
        Cell const taps[4]={north[0],north[1],south[0],south[1]};
        int owner=-1;
        for(int i=0;i<4;++i) {
            float const h=taps[i].h;
            if(!(h==-1.f || (h>=0.f && h<=1.f))) return -1.f;
            if(taps[i].water && h>0.f && owner<0) owner=i;
        }
        if(owner<0) return -1.f;
        return cornerY(taps[owner].h,taps[owner^2].h,taps[owner^1].h,taps[owner^3].h);
    }

    static bool usable(FppWaveStateV1 const& s,float detailLevel) {
        // Bounds implied by the three independent 0..3 weather settings.
        constexpr float weatherMax=9.f;
        return !s.reserved && s.ocean_time>=0. &&
            s.ocean_time<=double(std::numeric_limits<float>::max())/detail::table().back().speed &&
            s.speed_factor>=0.f && s.speed_factor<=0.9f+0.2f*weatherMax &&
            s.height_factor>=0.f && s.height_factor<=0.7f+0.4f*weatherMax &&
            s.base_speed>=0.f && s.base_speed<=3.f &&
            s.horizontal_scale>=0.1f && s.horizontal_scale<=2.f &&
            s.height_multiplier>=0.f && s.height_multiplier<=2.f &&
            detailLevel>=0.f && detailLevel<=1.f;
    }
public:
    static constexpr int maxSide=2*OceanMask::maxRadius;
    std::span<OceanVertex const> vertices() const {return points;}
    std::span<uint32_t const> indices() const {return triangles;}
    int layerY() const {return level;}
    uint64_t revision() const {return generation;}
    void clear() {
        points.clear();
        triangles.clear();
        level=0;
        generation=0;
        prepared=false;
    }

    // Width/depth count unit faces, starting at the inclusive minimum.
    // Call after mask.update(), including after budgeted partial updates. Only
    // mask.hasWater cells yield faces. A valid all-dry rectangle is successful.
    // Read is called once per cell including a one-block halo, never per frame.
    // Return water fraction (normally level/9, or 1 with water above), 0 air,
    // -1 solid, NaN for unavailable data to omit all faces touching that tap.
    template<class Read>
    bool prepare(OceanMask const& mask,int minX,int minZ,int width,int depth,Read&& read) {
        clear();
        if(!mask.side() || width<=0 || depth<=0 || width>maxSide || depth>maxSide ||
           minX==INT32_MIN || minZ==INT32_MIN || minX>INT32_MAX-width || minZ>INT32_MAX-depth) return false;
        level=mask.layerY();
        generation=mask.revision();
        int const stride=width+2;
        cells.resize(2*stride);
        corners.resize(2*(width+1));
        auto cellRow=[&](int r){return cells.data()+(r%2)*stride;};
        auto cornerRow=[&](int r){return corners.data()+(r%2)*(width+1);};
        for(int r=0;r<=depth+1;++r) {
            int const z=minZ+(r-1);
            auto* row=cellRow(r);
            for(int k=0;k<stride;++k) {
                int const x=minX+(k-1);
                row[k]={float(read(x,level,z)),mask.hasWater(x,z)};
            }
            if(r==0) continue;
            auto* prev=cellRow(r-1);
            auto* south=cornerRow(r-1);
            for(int k=0;k<=width;++k)
                south[k]={base(prev+k,row+k),UINT32_MAX};
            if(r==1) continue;
            auto* north=cornerRow(r-2);
            auto index=[&](Corner& c,int x,int j) {
                if(c.id==UINT32_MAX) {
                    c.id=uint32_t(points.size());
                    points.push_back({x,j,c.base,c.base,mask.vertex(x,j)});
                }
                return c.id;
            };
            for(int k=0;k<width;++k) {
                if(!prev[k+1].water || !(prev[k+1].h>0.f) || north[k].base<0.f ||
                   north[k+1].base<0.f || south[k].base<0.f || south[k+1].base<0.f) continue;
                // Reserve on the first visible face. A dry tile only needs
                // the rolling rows, and a moving fixed-size tile never grows.
                if(points.empty()) {
                    points.reserve(size_t(width+1)*(depth+1));
                    triangles.reserve(size_t(width)*depth*6);
                }
                int const x=minX+k;
                // OceanLayer.generateMesh emits SE, NE, NW, SW with a NW-SE diagonal.
                auto const se=index(south[k+1],x+1,z);
                auto const ne=index(north[k+1],x+1,z-1);
                auto const nw=index(north[k],x,z-1);
                auto const sw=index(south[k],x,z);
                triangles.insert(triangles.end(),{se,ne,nw,nw,sw,se});
            }
        }
        prepared=true;
        return true;
    }

    // Source-only adapter. The mask cannot distinguish solid, air and missing
    // neighbors. Keep a flat source base at those boundaries. Use the explicit
    // height reader above for mixed-level shores and strict missing-data gates.
    bool prepare(OceanMask const& mask,int minX,int minZ,int width,int depth) {
        return prepare(mask,minX,minZ,width,depth,[&](int x,int,int z) {
            return mask.hasWater(x,z)?8.f/9.f:-1.f;
        });
    }

    // Reuse topology and capacity every frame. Both detail endpoints have
    // identical 13-band geometry. Normals sample the fragment field at vertices
    // (13..48 bands), rather than approximating it with triangle slopes.
    // Invalid frame inputs preserve the previous complete frame.
    bool update(FppWaveStateV1 const& state,int anchorX,int anchorZ,float detail=1.f) {
        if(!prepared || anchorX==INT32_MAX || anchorZ==INT32_MAX || !usable(state,detail)) return false;
        for(auto& v:points) {
            auto const s=sample(state,v.x,v.z,anchorX,anchorZ,v.weight,1.f,0.f,detail);
            v.y=v.baseY+s.dy;
            v.nx=s.nx;
            v.ny=s.ny;
            v.nz=s.nz;
        }
        return true;
    }
};
} // namespace physics_pro
