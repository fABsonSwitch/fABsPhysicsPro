#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace physics_pro::debris {
struct Vec {
    double x{},y{},z{};
    double& operator[](int i){return i==0?x:i==1?y:z;}
    double operator[](int i) const {return i==0?x:i==1?y:z;}
    Vec operator+(Vec b) const {return {x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b) const {return {x-b.x,y-b.y,z-b.z};}
    Vec operator*(double s) const {return {x*s,y*s,z*s};}
    Vec times(Vec b) const {return {x*b.x,y*b.y,z*b.z};}
    double dot(Vec b) const {return x*b.x+y*b.y+z*b.z;}
    Vec cross(Vec b) const {return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    double sq() const {return dot(*this);}
    Vec unit() const {return sq()>1.e-24?*this*(1/std::sqrt(sq())):Vec{};}
    bool valid() const {return std::isfinite(sq());}
};
struct Bounds {
    Vec min{},max{1,1,1};
    Vec size() const {return max-min;}
    Vec center() const {return (min+max)*.5;}
    double volume() const {auto v=size();return v.x*v.y*v.z;}
    bool valid() const {
        auto v=size();
        return min.valid() && max.valid() && v.x>0 && v.y>0 && v.z>0;
    }
    void include(Vec p) {
        for(int i=0;i<3;++i) {min[i]=std::min(p[i],min[i]);max[i]=std::max(p[i],max[i]);}
    }
};
struct Rotation {
    Vec v{};
    double w=1;
    // Blending rotated corners shears a solid during a turn. Take the
    // shorter quaternion arc once per body, then transform every face.
    Rotation between(Rotation const& end,double t) const {
        if(t<=0.) return *this;
        if(t>=1.) return end;
        double dot=v.dot(end.v)+w*end.w;
        double const sign=dot<0.?-1.:1.;
        dot*=sign;
        double a=1.-t,b=t;
        if(dot<.9995) {
            auto const angle=std::acos(dot),inv=1./std::sin(angle);
            a=std::sin(a*angle)*inv;
            b=std::sin(b*angle)*inv;
        }
        b*=sign;
        Vec const axis=v*a+end.v*b;
        double const scalar=w*a+end.w*b;
        auto const inv=1./std::sqrt(axis.sq()+scalar*scalar);
        return {axis*inv,scalar*inv};
    }
    Vec apply(Vec p) const {return p+v.cross(v.cross(p)+p*w)*2;}
    void advance(Vec angular,double dt) {
        auto d=angular*(.5*dt);
        double const r=w-d.dot(v);
        v=v+d*w+d.cross(v);
        auto inverse=1./std::sqrt(v.sq()+r*r);
        w=r*inverse;
        v=v*inverse;
    }
};
struct Random {
    uint32_t state;
    uint32_t bits() {
        uint32_t k=(state+=0x9e3779b9U);
        k^=k>>16;k*=0x7feb352dU;k^=k>>15;k*=0x846ca68bU;
        return k^(k>>16);
    }
    double unit() {return (bits()>>8)/16777216.;}
};
struct Triangle {Vec a,b,c;};
struct Piece {
    std::vector<Triangle> faces;
    // Bounds and texture coordinates use the unbroken block's unit cube.
    Bounds box{{1,1,1},{}};
    double volume{};
    void append(Vec a,Vec b,Vec c) {
        if((b-a).cross(c-a).sq()<1.e-24) return;
        box.include(a);box.include(b);box.include(c);
        faces.push_back({a,b,c});
        volume+=a.dot(b.cross(c))/6.;
    }
};
using Shape=std::shared_ptr<Piece const>;
using Pattern=std::vector<Shape>;
namespace mesh {
inline constexpr std::array<unsigned,3> little{8,7,7};
inline constexpr std::array<unsigned,13> lots{39,31,29,29,29,29,31,31,31,36,36,36,36};
using Face=std::vector<Vec>;
inline Face square(Vec p,int axis,int side,double size) {
    Vec a{},b{};
    a[(axis+1)%3]=size;b[(axis+2)%3]=size;
    if(side>0) p[axis]+=size;
    else std::swap(a,b);
    return {p,p+a,p+a+b,p+b};
}
inline void clip(std::vector<Face>& faces,Vec midpoint,Vec normal) {
    Face cap;
    for(auto& face:faces) {
        if(face.empty()) continue;
        Face clipped;
        auto a=face.back();
        double da=(a-midpoint).dot(normal);
        for(auto b:face) {
            double db=(b-midpoint).dot(normal);
            if((da>0)!=(db>0)) {
                Vec point=a+(b-a)*(da/(da-db));
                clipped.push_back(point);
                if(std::none_of(cap.begin(),cap.end(),[&](Vec v){return (v-point).sq()<1.e-20;}))
                    cap.push_back(point);
            }
            if(db<=0) clipped.push_back(b);
            a=b;da=db;
        }
        face.swap(clipped);
    }
    if(cap.size()<3) return;
    Vec center{};
    for(auto v:cap) center=center+v;
    center=center*(1./double(cap.size()));
    Vec u=(cap.front()-center).unit(),v=normal.cross(u).unit();
    auto angle=[&](Vec p){return std::atan2((p-center).dot(v),(p-center).dot(u));};
    std::sort(cap.begin(),cap.end(),[&](Vec a,Vec b){return angle(a)<angle(b);});
    faces.push_back(std::move(cap));
}
inline Shape convex(std::vector<Vec> const& sites,size_t which) {
    std::vector<Face> faces;
    for(int i=0;i<3;++i) for(int side:{-1,1}) faces.push_back(square({},i,side,1.));
    for(size_t j=0;j<sites.size();++j) if(j!=which)
        clip(faces,(sites[which]+sites[j])*.5,sites[j]-sites[which]);
    auto piece=std::make_shared<Piece>();
    for(auto const& face:faces)
        for(size_t i=2;i<face.size();++i) piece->append(face.front(),face[i-1],face[i]);
    return piece;
}
inline Shape cube() {
    static auto const shape=convex({Vec{.5,.5,.5}},0);
    return shape;
}
// Original, deterministic Voronoi partitions. Both variants share the same
// sites, so each stepped piece can use its smooth counterpart for collisions.
inline Pattern generate(bool small,unsigned variant,bool voxel) {
    auto count=small?little[variant%little.size()]:lots[variant%lots.size()];
    Random random{0xb83d6801U+variant*37+count};
    std::vector<Vec> sites;
    for(unsigned i=0;i<count;++i) {
        Vec best{};
        double bestScore=-1;
        for(int trial=0;trial<24;++trial) {
            Vec s{.075+.85*random.unit(),.075+.85*random.unit(),.075+.85*random.unit()};
            double score=1;
            for(auto previous:sites) score=std::min(score,(s-previous).sq());
            if(score>bestScore) {bestScore=score;best=s;}
        }
        sites.push_back(best);
    }
    Pattern shapes;
    if(!voxel) {
        for(unsigned i=0;i<count;++i) shapes.push_back(convex(sites,i));
        return shapes;
    }
    std::array<unsigned,512> region{};
    auto offset=[](int x,int y,int z){return x+8*y+64*z;};
    std::vector<std::shared_ptr<Piece>> pieces(count);
    for(auto& p:pieces) p=std::make_shared<Piece>();
    for(int z=0;z<8;++z) for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
        Vec p{(x+.5)/8,(y+.5)/8,(z+.5)/8};
        double best=4;
        for(unsigned i=0;i<count;++i) {
            double d=(p-sites[i]).sq();
            if(d<best) {region[offset(x,y,z)]=i;best=d;}
        }
    }
    for(int z=0;z<8;++z) for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
        auto k=offset(x,y,z);
        unsigned i=region[k];
        for(int axis=0;axis<3;++axis) for(int side:{-1,1}) {
            int const q=(axis==0?x:axis==1?y:z)+side;
            if(q>=0 && q<8 && region[k+side*(1<<(axis*3))]==i) continue;
            auto f=square({x/8.,y/8.,z/8.},axis,side,.125);
            pieces[i]->append(f[0],f[1],f[2]);
            pieces[i]->append(f[0],f[2],f[3]);
        }
    }
    for(auto const& p:pieces) shapes.push_back(p);
    return shapes;
}
}
}
