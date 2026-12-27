#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <span>

#ifdef LL_PLAT_C
class ScreenContext;
#endif

namespace physics_pro::hull_mask {

struct Point { float x,y,z; };
using Matrix = std::array<float,16>;
inline constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

// BoatModel.createWaterPatch in the 26.4 client. The supplied pivot already
// includes heave and the renderer's 6/16-block vertical offset.
inline constexpr float halfWidth=8.f/16, halfLength=14.f/16, height=3.f/16;
inline constexpr std::array<std::uint8_t,36> triangles{
    0,2,1, 0,3,2, 4,5,6, 4,6,7,
    0,1,5, 0,5,4, 1,2,6, 1,6,5,
    2,3,7, 2,7,6, 3,0,4, 3,4,7
};

// Unshifted simulation bounds. Read cached fluid heights in block units,
// with 0 for non-water and nullopt for an unavailable or unloaded cell.
struct Footprint { double minX,minZ,maxX,maxZ,maxY; };
template<class Sample>
std::optional<bool> underWater(Footprint box,Sample&& waterHeight) {
    if(!(box.maxX>box.minX && box.maxZ>box.minZ)) return {};
    double const top=box.maxY+.001;
    double const x0=std::floor(box.minX),x1=std::ceil(box.maxX);
    double const y0=std::floor(box.maxY),y1=std::ceil(top);
    double const z0=std::floor(box.minZ),z1=std::ceil(box.maxZ);
    // A normal or chest boat fits in at most four cells along each
    // horizontal axis. Reject unrelated or invalid bounds before iteration.
    auto bounded=[](double lo,double hi,int limit) {
        return lo>=std::numeric_limits<int>::min() && hi<=std::numeric_limits<int>::max() &&
               hi>lo && hi-lo<=limit;
    };
    if(!bounded(x0,x1,4) || !bounded(z0,z1,4) || !bounded(y0,y1,2)) return {};
    bool known=true;
    for(int x=int(x0);x<int(x1);++x) for(int y=int(y0);y<int(y1);++y) for(int z=int(z0);z<int(z1);++z) {
        std::optional<float> const h=waterHeight(x,y,z);
        if(!h || !(*h>=0.f && *h<=1.f)) known=false;
        else if(*h>0.f && top<double(float(y)+*h)) return true;
    }
    if(!known) return {};
    return false;
}

class Patch {
    std::array<Point,8> vertices;
    explicit Patch(std::array<Point,8> points) noexcept : vertices(points) {}
    friend std::optional<Patch> makePatch(Point,float,bool,std::span<float const,16>) noexcept;
public:
    Point const& operator[](std::size_t i) const noexcept { return vertices[i]; }
};

// Column-major transform from this boat's actual draw. Require a proper
// rotation about the supplied camera-relative pivot. Bake once so submission
// runs after the caller has popped its scoped actor matrix.
inline std::optional<Patch> makePatch(Point pivot,float yawDegrees,bool submerged,
                                      std::span<float const,16> m=identity) noexcept {
    auto finite=[](Point p){ return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); };
    if(submerged || !finite(pivot) || !std::isfinite(yawDegrees)) return {};
    for(float f:m) if(!std::isfinite(f)) return {};
    if(m[3]!=0 || m[7]!=0 || m[11]!=0 || m[15]!=1) return {};
    auto dot=[](Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    auto diff=[](Point a,Point b){return Point{a.x-b.x,a.y-b.y,a.z-b.z};};
    Point const x{m[0],m[1],m[2]},y{m[4],m[5],m[6]},z{m[8],m[9],m[10]};
    Point const cross{x.y*y.z-x.z*y.y,x.z*y.x-x.x*y.z,x.x*y.y-x.y*y.x};
    auto near=[](float a,float b){return std::abs(a-b)<=1.e-4f;};
    if(!near(dot(x,x),1) || !near(dot(y,y),1) || !near(dot(z,z),1) ||
       !near(dot(x,y),0) || !near(dot(y,z),0) || !near(dot(z,x),0) || !near(dot(cross,z),1)) return {};
    auto apply=[&](Point p) {
        return Point{x.x*p.x+y.x*p.y+z.x*p.z+m[12],
                     x.y*p.x+y.y*p.y+z.y*p.z+m[13],
                     x.z*p.x+y.z*p.y+z.z*p.z+m[14]};
    };
    Point const drift=diff(apply(pivot),pivot);
    if(!(dot(drift,drift)<=1.e-6f)) return {};

    double const angle=double(yawDegrees)*std::numbers::pi/180.;
    float const c=float(std::cos(angle)),s=float(std::sin(angle));
    std::array<Point,8> points{};
    for(unsigned i=0;i<8;++i) {
        float const r=(i&2)?halfWidth:-halfWidth;
        float const f=((i&3)==1 || (i&3)==2)?halfLength:-halfLength;
        points[i]=apply({pivot.x+c*r-s*f,pivot.y+((i&4)?height:0.f),pivot.z+s*r+c*f});
        if(!finite(points[i])) return {};
    }
    // Refuse positions whose floating point precision collapses an edge.
    for(unsigned i=0;i<4;++i) {
        for(unsigned b:{0u,4u}) {
            Point const d=diff(points[b+i],points[b+((i+1)&3)]);
            float const length=2*((i&1)?halfWidth:halfLength);
            if(!(std::abs(std::sqrt(dot(d,d))-length)<=.001f)) return {};
        }
        Point const h=diff(points[i+4],points[i]);
        if(!(std::abs(std::sqrt(dot(h,h))-height)<=.001f)) return {};
    }
    return Patch(points);
}

#ifdef LL_PLAT_C
// Call on the main view's render thread only, after all opaque draws and
// before water, using patches produced in this same frame and view.
enum class Pass { Disabled, AfterOpaqueBeforeWater };
enum class Result { Disabled, Empty, WrongContext, Busy, MissingMaterial, UnsafeState, BadMesh, Submitted };
Result submit(ScreenContext&,std::span<Patch const>,Pass=Pass::Disabled);
#endif

} // namespace physics_pro::hull_mask
