#pragma once
#include "RopeEndpoints.h"
#include "Cloth.h"

namespace physics_pro::rope {
enum class Kind : uint8_t {Leash,Fishing};
struct Settings {
    bool leashPhysics=true,fishingRodPhysics=true;
    double leashLength=3.,fishingLineLength=12.;
    bool enabled(Kind kind) const {
        return kind==Kind::Leash?leashPhysics:kind==Kind::Fishing && fishingRodPhysics;
    }
    double length(Kind kind) const {return kind==Kind::Leash?leashLength:fishingLineLength;}
};
struct Environment {
    Vec gravity{0,-9.81f,0},windDirection{};
    float windStrength{};
    double seconds=.05;
    std::span<Box const> world{};
};
namespace detail {
inline Vec tint(Kind kind,size_t point) {
    if(kind==Kind::Fishing) return {};
    constexpr Vec shades[]={{89,71,53},{127,102,76}};
    return shades[point%2]*(1./255.);
}
using Ring=std::array<Vec,5>;
inline Ring ring(Vec center,Vec tangent,Vec& side,double radius) {
    // Reverse circle traversal from RenderConstraint.renderFromFrenetFrame.
    // Retain a defined cross-section for a perfectly vertical line.
    static auto const pentagon=[] {
        std::array<Vec,5> points{};
        for(size_t i=0;i<5;++i) {
            auto angle=2.*std::numbers::pi*double(4-i)/5.;
            points[i]={std::cos(angle),std::sin(angle),0};
        }
        return points;
    }();
    auto const across=tangent.cross({0,1,0});
    if(across.sq()>1.e-20) side=across.unit();
    else {
        side=(side-tangent*side.dot(tangent)).unit();
        if(!side.sq()) side={1,0,0};
    }
    auto const up=side.cross(tangent).unit();
    Ring result;
    for(size_t i=0;i<5;++i)
        result[i]=center+(up*pentagon[i].x+side*pentagon[i].y)*radius;
    return result;
}
} // namespace detail

class Line {
    static constexpr size_t capacity=48;
    struct Point {Vec current{},previous{},delta{};};
    std::array<Point,capacity> points{};
    Vec origin{};
    size_t count=0;
    Kind type=Kind::Leash;
    double rest{};
    unsigned hits{};
public:
    size_t size() const {return count;}
    size_t triangles() const {return count*10;} // capacity, coincident rings can emit fewer
    double radius() const {return type==Kind::Leash?.035:.02;}
    double segmentLength() const {return rest;}
    unsigned contacts() const {return hits;}
    void clear() {count=0;hits=0;rest=0.;}
    bool initialize(Kind kind,Endpoints ends,Settings const& settings={}) {
        auto const length=settings.length(kind);
        if(!settings.enabled(kind) || !ends.valid() || !(length>=.1 && length<=30.)) return false;
        count=kind==Kind::Leash?20u:48u;
        hits=0;
        type=kind;
        rest=length/double(count);
        for(size_t i=0;i<count;++i) {
            // Java starts one fraction before the first pin. Do not silently
            // substitute i/(N-1) for the settling frame.
            double const t=float(int(i)-1)/float(count);
            auto const p=ends.start+(ends.end-ends.start)*t;
            if(!i) origin=p;
            points[i]={p-origin,p-origin,{}};
        }
        return true;
    }
    std::optional<Vec> position(size_t i,double partial=1.) const {
        if(i>=count || !(partial>=0. && partial<=1.)) return {};
        auto const& p=points[i];
        return origin+p.previous+(p.current-p.previous)*partial;
    }
    // WorldConstraint scans a one-block halo only for spans up to 15
    // blocks on each axis. A missing window means skip terrain this tick.
    std::optional<Box> queryBounds() const {
        if(!count) return {};
        Box b{origin+points[0].current,origin+points[0].current};
        for(size_t i=1;i<count;++i) b.include(origin+points[i].current);
        for(int k=0;k<3;++k) {
            auto const lo=std::floor(b.min[k]),hi=std::floor(b.max[k]);
            if(hi-lo>15.) return {};
            b.min[k]=lo-1.;b.max[k]=hi+2.;
        }
        return b;
    }
    bool step(Endpoints ends,Environment const& env={}) {
        if(!count || !ends.valid() || !(env.seconds>=0. && env.seconds<=.25 &&
           env.windDirection.sq()<=1.e4 && env.gravity.sq()<=1.e6 && std::abs(env.windStrength)<=100.f)) return false;
        bool const collide=!env.world.empty() && queryBounds().has_value();
        if(collide && (env.world.size()>8192 ||
            !std::all_of(env.world.begin(),env.world.end(),[](auto b){return b.valid();}))) return false;
        hits=0;
        constexpr int passes=20;
        auto const wind=Vec{env.windDirection.x,0,env.windDirection.z}*(42.*env.windStrength);
        auto const force=(env.gravity+wind)*(env.seconds*env.seconds);
        for(size_t i=0;i<count;++i) {
            auto& p=points[i];
            p.delta=((p.current-p.previous)*.855+force)*(1./passes);
            p.previous=p.current;
        }
        points[0].current=ends.start-origin;
        points[count-1].current=ends.end-origin;
        double const half=.5*rest;
        for(int it=0;it<passes;++it) {
            for(size_t i=1;i+1<count;++i) points[i].current=points[i].current+points[i].delta;
            for(size_t i=0;i+1<count;++i) {
                auto& a=points[i].current;
                auto& b=points[i+1].current;
                auto const center=(a+b)*.5,delta=a-b;
                auto const correction=delta.sq()>0.?delta*(half/std::sqrt(delta.sq())):Vec{0,0,half};
                if(i) a=center+correction;
                if(i+2<count) b=center-correction;
            }
        }
        for(size_t i=1;i+1<count;++i) {
            auto& p=points[i].current;
            if(!p.valid()) {clear();return false;}
            if(!collide) continue;
            auto const world=p+origin;
            for(auto const& box:env.world) {
                if(world.x<box.min.x-.051 || world.x>box.max.x+.051 ||
                   world.y<box.min.y-.051 || world.y>box.max.y+.051 ||
                   world.z<box.min.z-.051 || world.z>box.max.z+.051) continue;
                auto local=Box{box.min-origin,box.max-origin};
                // Java casts the expanded faces to float in offset space.
                // Pre-adjust for the shared collision helper's .05 padding.
                for(int k=0;k<3;++k) {
                    local.min[k]=float(local.min[k]-.05)+.05;
                    local.max[k]=float(local.max[k]+.05)-.05;
                }
                if(cloth::detail::collideBlock(p,local,type==Kind::Leash?.25:0.)) {++hits;break;}
            }
        }
        return true;
    }
    template<class Emit> bool draw(double partial,Endpoints ends,Emit&& emit,uint32_t whiteTexture=0) const {
        if(!count || !ends.valid() || !(partial>=0. && partial<=1.)) return false;
        std::array<Vec,capacity> path;
        path[0]=ends.start;
        path[count-1]=ends.end;
        for(size_t i=1;i+1<count;++i) path[i]=*position(i,partial);
        auto triangle=[&](Vec a,Vec b,Vec c,size_t point){
            if((b-a).cross(c-a).sq()<=1.e-24) return;
            auto vertex=[](Vec p){return ragdoll::mesh::Vertex{p,{0,1,0},.01f,.99f};};
            emit(ragdoll::mesh::Triangle{point,0,whiteTexture,{vertex(a),vertex(b),vertex(c)}},
                 detail::tint(type,point),1.f);
        };
        Vec tangent{},side{1,0,0};
        for(size_t i=0;i+1<count && !tangent.sq();++i) tangent=(path[i+1]-path[i]).unit();
        if(!tangent.sq()) return false;
        auto first=detail::ring(path[0],tangent,side,radius()),previous=first;
        for(size_t i=1;i<count;++i) {
            if(i+1<count) {
                auto next=(path[i+1]-path[i]).unit();
                if(next.sq()) tangent=next;
            }
            auto current=detail::ring(path[i],tangent,side,radius());
            for(size_t k=0;k<5;++k) {
                auto const j=(k+1)%5;
                triangle(previous[k],current[k],previous[j],i-1);
                triangle(previous[j],current[k],current[j],i-1);
            }
            previous=current;
        }
        for(size_t k=0;k<5;++k) {
            auto const j=(k+1)%5;
            triangle(first[k],first[j],path[0],0);
            triangle(previous[k],path[count-1],previous[j],count-1);
        }
        return true;
    }
};
} // namespace physics_pro::rope
