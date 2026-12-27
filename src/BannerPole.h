#pragma once
#include "ClothPattern.h"

namespace physics_pro::cloth::banner {
// Dimensions in banner model pixels. Standing beams use a block-base
// origin, distinct from the cloth attachment's half-block translation.
inline constexpr Box post{{-1,-42,-1},{1,0,1}};
inline constexpr Box rail{{-10,-44,-1},{10,-42,1}};

class Pole {
    Vec origin,right,front;
    double width{},height{},top{},reach{},padding{};
    struct Local {double x,y,z;};
    Local local(Vec p) const {
        auto d=p-origin;
        return {d.dot(right),d.y,d.dot(front)};
    }
    bool overlaps(double left,double bottom,double rightmost,double highest) const {
        if(bottom>top || highest<0.) return false;
        if(left<=width && rightmost>=-width && bottom<=height) return true;
        return highest>=height && left<=reach && rightmost>=-reach;
    }
public:
    // The flag is attached to the front of the rail. A nearest-face
    // projection can switch sides when another collider squeezes a fold.
    void place(Pose const& beam) {
        origin=beam.origin;
        right=beam.rotation.apply({1,0,0});
        front=beam.rotation.apply({0,0,-1});
        width=beam.scale.x*post.max.x/16.;
        height=-beam.scale.y*post.min.y/16.;
        top=-beam.scale.y*rail.min.y/16.;
        reach=beam.scale.x*rail.max.x/16.;
        padding=double(.075f)*beam.scale.z;
    }
    bool project(Vec& p) const {
        auto const v=local(p);
        if(v.y< -padding || v.y>top+padding || v.z>=width+padding) return false;
        double const radius=v.y>=height-padding?reach:width;
        if(std::abs(v.x)>radius+padding) return false;
        p=p+front*(width+padding-v.z);
        return true;
    }

    // An edge can cross the wood even if both endpoints missed the point
    // test. Keep a common separating plane for all four corners. Moving
    // along the front normal preserves the lateral and vertical intervals
    // of every neighbouring cell, so a single pass suffices.
    template<class Access> unsigned separate(Access point) const {
        std::array<Local,153> grid;
        for(unsigned i=0;i<grid.size();++i) grid[i]=local(point(i));
        unsigned contacts=0;
        auto const clearance=width+.009;
        for(unsigned row=0;row<16;++row) for(unsigned col=0;col<8;++col) {
            unsigned const i=row*9+col;
            auto const& a=grid[i];auto const& b=grid[i+1];
            auto const& c=grid[i+9];auto const& d=grid[i+10];
            if(std::min({a.z,b.z,c.z,d.z})>=clearance) continue;
            if(!overlaps(std::min({a.x,b.x,c.x,d.x}),std::min({a.y,b.y,c.y,d.y}),
                         std::max({a.x,b.x,c.x,d.x}),std::max({a.y,b.y,c.y,d.y}))) continue;
            for(auto j:{i,i+1,i+9,i+10}) {
                if(j<9 || grid[j].z>=clearance) continue;
                point(j)=point(j)+front*(clearance-grid[j].z);
                grid[j].z=clearance;
                ++contacts;
            }
        }
        return contacts;
    }
    // The renderer may approximate a nearly flat cell by a fitted rectangle.
    // Keep the original triangles when that approximation would enter wood.
    bool clearRectangle(Vec center,Vec x,Vec y) const {
        auto const v=local(center);
        double const dz=std::abs(x.dot(front))+std::abs(y.dot(front));
        if(v.z-dz>=width+.001) return true;
        double const dx=std::abs(x.dot(right))+std::abs(y.dot(right)),dy=std::abs(x.y)+std::abs(y.y);
        return !overlaps(v.x-dx,v.y-dy,v.x+dx,v.y+dy);
    }
};
}
