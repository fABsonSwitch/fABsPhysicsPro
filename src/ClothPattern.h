#pragma once
#include "RagdollMesh.h"
#include <bit>
#include <istream>
#include <numbers>

namespace physics_pro::cloth {
using Vec=debris::Vec;
using Rotation=debris::Rotation;
using Box=debris::Bounds;
namespace mesh=ragdoll::mesh;

struct Pose {
    Vec origin{};
    Rotation rotation{};
    Vec scale{1,1,1};
    bool valid() const {
        if(!(origin.sq()<1.e16 && std::abs(rotation.v.sq()+rotation.w*rotation.w-1.)<1.e-6)) return false;
        for(int k=0;k<3;++k) if(!(scale[k]>.0001 && scale[k]<=32.)) return false;
        return true;
    }
    Vec apply(Vec point) const {return origin+rotation.apply(scale.times(point));}
    Vec local(Vec point) const {
        auto p=ragdoll::dynamics::inverse(rotation).apply(point-origin);
        return {p.x/scale.x,p.y/scale.y,p.z/scale.z};
    }
};
inline Pose playerBody(Vec feet,double yawDegrees) {
    constexpr double scale=.9375;
    // Standing, unscaled player. Model Y points down and +Z faces the back.
    double const angle=yawDegrees*(std::numbers::pi/360.);
    return {feet+Vec{0,1.501f*scale,0},{{std::cos(angle),0,std::sin(angle)},0},{scale,scale,scale}};
}
// The renderer pitches the entire model around the feet after animation.
// Its angle is in degrees even during the first fraction of a glide.
inline Rotation glidePitch(double bodyYawRadians,double rendererDegrees) {
    double const half=-rendererDegrees*std::numbers::pi/360.;
    double const k=std::sin(half);
    return {{std::cos(bodyYawRadians)*k,0.,std::sin(bodyYawRadians)*k},std::cos(half)};
}
inline Pose rotateAttachment(Pose pose,Vec feet,Rotation turn) {
    pose.origin=feet+turn.apply(pose.origin-feet);
    pose.rotation=ragdoll::dynamics::product(turn,pose.rotation);
    return pose;
}
inline Pose interpolate(Pose const& a,Pose const& b,double t) {
    auto const& l=a.rotation;
    auto r=b.rotation;
    double cosHalf=l.w*r.w+l.v.dot(r.v);
    if(cosHalf<0.) {r={r.v*(-1.),-r.w};cosHalf=-cosHalf;}
    Rotation q;
    if(cosHalf>.999999) q=ragdoll::dynamics::blend(l,r,t);
    else {
        auto angle=std::acos(cosHalf);
        auto inv=1./std::sin(angle);
        auto u=std::sin((1.-t)*angle)*inv,w=std::sin(t*angle)*inv;
        q={l.v*u+r.v*w,l.w*u+r.w*w};
    }
    return {a.origin+(b.origin-a.origin)*t,q,a.scale+(b.scale-a.scale)*t};
}
struct Node {
    Vec position{};
    float red=1.f,green=1.f;
    bool locked() const {return red<.99f;}
    double restriction() const {return green<.99f?double(green):0.;}
};
struct Corner {uint32_t point{};float u{},v{};};
struct Face {std::array<Corner,4> corners{};uint8_t count=4;};
struct Line {uint32_t a{},b{};};

namespace detail {
// Schedule once per shared pattern. Each link must follow every earlier
// link touching either endpoint. Independent links can overlap their square
// roots without changing any point's sequence of reads and writes.
inline void orderLinks(std::vector<Line>& lines,size_t points) {
    std::vector<unsigned> depth(points),offsets(lines.size()+1),levels;
    levels.reserve(lines.size());
    for(auto link:lines) {
        auto level=std::max(depth[link.a],depth[link.b]);
        depth[link.a]=depth[link.b]=level+1;
        ++offsets[level+1];
        levels.push_back(level);
    }
    for(size_t i=1;i<offsets.size();++i)offsets[i]+=offsets[i-1];
    std::vector<Line> ordered(lines.size());
    for(size_t i=0;i<lines.size();++i)
        ordered[offsets[levels[i]]++]=lines[i];
    lines.swap(ordered);
}
}

class Pattern {
    friend class Simulation;
    struct Data {
        std::vector<Node> nodes;
        std::vector<Face> faces;
        std::vector<Line> lines;
        size_t vertices{};
    };
    std::shared_ptr<Data const> data;
    template<class T> static bool readOne(std::istream& in,T& out) {
        static_assert(std::endian::native==std::endian::little && sizeof(float)==4);
        return bool(in.read(reinterpret_cast<char*>(&out),sizeof(out)));
    }
public:
    std::span<Node const> nodes() const {return data?std::span<Node const>(data->nodes):std::span<Node const>{};}
    std::span<Face const> faces() const {return data?std::span<Face const>(data->faces):std::span<Face const>{};}
    size_t drawVertices() const {return data?data->vertices:0;}
    size_t sticks() const {return data?data->lines.size():0;}
    // Build explicit lines first. Every point retains its source order,
    // including repeated edges and diagonals.
    bool define(std::span<Node const> points,std::span<Face const> polygons,std::span<Line const> extra={},
                bool addFaceLinks=true) {
        if(points.size()<2 || points.size()>1536 || polygons.size()>1536 || extra.size()>4096) return false;
        auto next=std::make_shared<Data>();
        for(auto const& p:points)
            if(!(p.position.sq()<4096. && p.red>=0 && p.red<=1 && p.green>=0 && p.green<=1)) return false;
        next->nodes.assign(points.begin(),points.end());
        next->faces.assign(polygons.begin(),polygons.end());
        next->lines.reserve(extra.size()+polygons.size()*6);
        auto add=[&](uint32_t a,uint32_t b){
            if(a>=points.size() || b>=points.size() || (points[a].position-points[b].position).sq()<1.e-18) return false;
            next->lines.push_back({a,b});
            return true;
        };
        for(auto line:extra) if(!add(line.a,line.b)) return false;
        for(auto const& f:polygons) {
            if(f.count!=3 && f.count!=4) return false;
            next->vertices+=f.count==4?6:3;
            auto const& c=f.corners;
            for(unsigned i=0;i<f.count;++i) {
                if(!(std::abs(c[i].u)<=64.f && std::abs(c[i].v)<=64.f)) return false;
                if(c[i].point>=points.size()) return false;
                if(addFaceLinks && !add(c[i].point,c[(i+1)%f.count].point)) return false;
            }
            if(addFaceLinks && f.count==4 && (!add(c[0].point,c[2].point) || !add(c[1].point,c[3].point))) return false;
        }
        if(next->lines.empty()) return false;
        detail::orderLinks(next->lines,points.size());
        data=std::move(next);
        return true;
    }
    bool read(std::istream& in) {
        std::array<char,8> magic;
        if(!readOne(in,magic) || std::string_view(magic.data(),8)!="FPPCLT01") return false;
        std::vector<Node> points(187);
        std::vector<Face> polygons(160);
        for(auto& p:points) {
            std::array<float,5> a;
            if(!readOne(in,a)) return false;
            p={{a[0],a[1],a[2]},a[3],a[4]};
        }
        if(std::count_if(points.begin(),points.end(),[](auto p){return p.locked();})!=11) return false;
        for(auto& f:polygons) for(auto& c:f.corners)
            if(!readOne(in,c.point) || !readOne(in,c.u) || !readOne(in,c.v)) return false;
        if(in.peek()!=std::char_traits<char>::eof() || in.bad()) return false;
        return define(points,polygons);
    }
};
} // namespace physics_pro::cloth
