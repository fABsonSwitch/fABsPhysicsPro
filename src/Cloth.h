#pragma once
#include "ClothPattern.h"
#include "BannerPole.h"

namespace physics_pro::cloth {
// The particle renderer culls back faces. Select the visible side of each
// folded triangle without doubling the sprite count or the vertex budget.
template<class Emit>
inline void visibleSide(mesh::Triangle const& face,Vec eye,Emit&& emit) {
    auto const& v=face.vertices;
    Vec a=v[0].position;
    bool back=(v[1].position-a).cross(v[2].position-a).dot(eye-a)<0.;
    double sign=back?-1.:1.;
    emit(v[0],sign);
    emit(v[back?2:1],sign);
    emit(v[back?1:2],sign);
}

// Default cape eligibility only. An assigned Back/Elytra layer has its own
// texture and visibility rules and is never synthesized by this helper.
enum class Route {Stock,AssignedBack,AssignedElytra,StaticCape,DynamicCape};
struct Visibility {
    bool enabled=true,invisible=false,showCape=true,skinCape=false;
    bool hasElytra=false,assignedBack=false,assignedElytra=false,forceArmor=false;
    double range=48.;
};
inline Route route(Visibility const& s,Vec camera,Vec entity) {
    if(!s.enabled || s.invisible || !camera.valid() || !entity.valid() ||
       !(s.range>=0. && std::isfinite(s.range))) return Route::Stock;
    if(s.hasElytra) return !s.forceArmor && s.assignedElytra?Route::AssignedElytra:Route::Stock;
    if(!s.showCape) return Route::Stock;
    if(s.assignedBack) return Route::AssignedBack;
    if(!s.skinCape) return Route::Stock;
    auto block=[](Vec v){return Vec{std::floor(v.x),std::floor(v.y),std::floor(v.z)};};
    return (block(camera)-block(entity)).sq()>s.range*s.range?Route::StaticCape:Route::DynamicCape;
}
struct Collider {
    Pose previous,current;
    Box localBox;
    float padding=.075f;
};
struct Frame {
    Pose anchor;
    std::span<Collider const> parts{};
    std::span<Box const> world{};
    Vec gravity{0,-9.81f,0},windDirection{},buoyancy{0,2,0},waveForce{};
    double seconds=.05;
    float windStrength{};
    bool localPlayer=false,underwater=false,changeInstantly=false;
    // Optional ocean/vehicle adjustment applied only to the gravity vector.
    Rotation gravityRotation{};
    bool banner=false;
    Vec gust{};
    banner::Pole const* standingPole=nullptr;
    bool valid() const {
        if(!anchor.valid() || !(seconds>=0. && seconds<=.25) || parts.size()>64 || world.size()>256 ||
           !(gravity.sq()<=1.e6 && buoyancy.sq()<=1.e6 && waveForce.sq()<=1.e6 &&
             windDirection.sq()<=1.e4 && std::abs(windStrength)<=100.f &&
             std::abs(gravityRotation.v.sq()+gravityRotation.w*gravityRotation.w-1.)<1.e-6)) return false;
        for(auto const& p:parts)
            if(!p.previous.valid() || !p.current.valid() || !p.localBox.valid() ||
               !(p.padding>=0.f && p.padding<=1.f)) return false;
        if(!(gust.sq()<=1.e6)) return false;
        return std::all_of(world.begin(),world.end(),[](auto b){return b.valid() && b.size().sq()<1.e8;});
    }
};
struct Counts {unsigned iterations{},bodyContacts{},worldContacts{};};

namespace detail {
inline Box expand(Box b,double pad) {
    Vec const extra{pad,pad,pad};
    return {b.min-extra,b.max+extra};
}
inline bool inside(Vec p,Box const& b) {
    return p.x>b.min.x && p.y>b.min.y && p.z>b.min.z &&
           p.x<b.max.x && p.y<b.max.y && p.z<b.max.z;
}
// Cull points in world space before applying a part's inverse transform.
// This also rejects most remote arm/leg/head colliders in a standing pose.
inline Box enclosing(Pose const& pose,Box const& local) {
    Vec const center=pose.apply(local.center());
    Vec const half=local.size().times(pose.scale)*.5;
    Vec extent{1.e-7,1.e-7,1.e-7};
    for(int k=0;k<3;++k)
        extent=extent+ragdoll::dynamics::absolute(pose.rotation.apply(ragdoll::dynamics::xyz[k]))*half[k];
    return {center-extent,center+extent};
}
inline bool collidePart(Vec& local,Box const& expanded) {
    if(!inside(local,expanded)) return false;
    double nearest=1.e100;
    int side=0;
    for(int k=0;k<3;++k) {
        double d=std::min(local[k]-expanded.min[k],expanded.max[k]-local[k]);
        if(d<nearest) {nearest=d;side=k;}
    }
    local[side]=local[side]<expanded.center()[side]?expanded.min[side]:expanded.max[side];
    return true;
}
inline bool collideBlock(Vec& p,Box const& block,double preferUp=.7f) {
    auto const b=expand(block,.05);
    if(!inside(p,b)) return false;
    double best=1.e100;
    int side=0;
    for(int k=0;k<6;++k) {
        double d=(k%2)?b.max[k/2]-p[k/2]:p[k/2]-b.min[k/2];
        if(k==3) d*=preferUp;
        if(d<best) {best=d;side=k;}
    }
    p[side/2]=(side%2)?b.max[side/2]:b.min[side/2];
    return true;
}
inline Vec normal(Vec value) {
    return value.sq()>1.e-24?value.unit():Vec{0,1,0};
}
} // namespace detail

// Far-away cloth follows the supplied pose rigidly, with flat normals.
template<class Emit>
bool drawStatic(Pattern const& pattern,Pose const& pose,Emit&& emit,uint32_t texture=0) {
    auto const faces=pattern.faces();
    auto const nodes=pattern.nodes();
    if(!pose.valid() || faces.empty()) return false;
    for(size_t i=0;i<faces.size();++i) {
        auto const& f=faces[i];
        std::array<mesh::Vertex,4> v{};
        for(unsigned j=0;j<f.count;++j) {
            auto const& c=f.corners[j];
            v[j]={pose.apply(nodes[c.point].position),{},c.u,c.v};
        }
        auto const normal=detail::normal((v[1].position-v[0].position).cross(v[2].position-v[0].position));
        for(auto& vertex:v) vertex.normal=normal;
        emit(mesh::Triangle{i,0,texture,{v[0],v[1],v[2]}},Vec{1,1,1},1.f);
        if(f.count==4) emit(mesh::Triangle{i,0,texture,{v[0],v[2],v[3]}},Vec{1,1,1},1.f);
    }
    return true;
}

class Simulation {
    struct Point {
        Vec position{},previous{},force{},target{},normal{};
    };
    struct Link {uint32_t a,b;double half;};
    std::shared_ptr<Pattern::Data const> data;
    std::vector<Point> state;
    std::vector<Link> links;
    std::vector<Vec> normals;
    Pose anchor{};
    Counts counts{};
    bool live=false;
    void computeNormals() {
        for(auto& p:state) p.normal={};
        for(size_t i=0;i<data->faces.size();++i) {
            auto const& f=data->faces[i];
            auto vertex=[&](unsigned j){return state[f.corners[j].point].position;};
            auto const a=vertex(0);
            auto const n=detail::normal((vertex(1)-a).cross(vertex(2)-a));
            normals[i]=n;
            for(unsigned j=0;j<f.count;++j) {
                auto& p=state[f.corners[j].point];
                p.normal=p.normal+n;
            }
        }
        for(auto& p:state) p.normal=detail::normal(p.normal);
    }
    void solve() {
        for(auto link:links) {
            auto& a=state[link.a].position;
            auto& b=state[link.b].position;
            auto const mid=(a+b)*.5;
            auto const axis=a-b;
            auto const offset=axis.sq()>0.?axis*(link.half/std::sqrt(axis.sq())):Vec{0,0,link.half};
            if(!data->nodes[link.a].locked()) a=mid+offset;
            if(!data->nodes[link.b].locked()) b=mid-offset;
        }
    }
public:
    bool initialize(std::shared_ptr<Pattern const> const& pattern,Pose pose) {
        if(!pattern || !pattern->data || !pose.valid()) return false;
        Simulation next;
        next.data=pattern->data;
        next.anchor=pose;
        next.normals.resize(next.data->faces.size());
        next.state.reserve(next.data->nodes.size());
        for(auto const& n:next.data->nodes) {
            auto p=pose.apply(n.position);
            next.state.push_back({p,p,{},p,{}});
        }
        next.links.reserve(next.data->lines.size());
        for(auto edge:next.data->lines) {
            auto delta=next.state[edge.a].position-next.state[edge.b].position;
            auto half=.5*std::sqrt(delta.sq());
            if(!(half>0.)) return false;
            if(!next.data->nodes[edge.a].locked() || !next.data->nodes[edge.b].locked())
                next.links.push_back({edge.a,edge.b,half});
        }
        next.computeNormals();
        next.live=true;
        *this=std::move(next);
        return true;
    }
    bool active() const {return live;}
    Counts stats() const {return counts;}
    std::optional<Vec> position(size_t i,double partial=1.) const {
        if(!live || i>=state.size() || !(partial>=0. && partial<=1.)) return {};
        return state[i].previous+(state[i].position-state[i].previous)*partial;
    }
    // One call per Java client physics tick. Cap both collider lists outside
    // the solver, before publishing a complete frame.
    bool step(Frame const& frame) {
        if(!live || !frame.valid() || (frame.standingPole && (!frame.banner || state.size()!=153))) return false;
        counts={};
        if(frame.seconds==0.) return true;
        auto const iterations=frame.banner?25u:frame.localPlayer?90u:45u;
        auto const acceleration=frame.underwater?
            frame.buoyancy+Vec{frame.waveForce.x*10.,0,frame.waveForce.z*10.}:frame.gravity;
        auto const wind=Vec{frame.windDirection.x,0,frame.windDirection.z}*(42.*frame.windStrength);
        auto const force=(frame.gravityRotation.apply(acceleration)+wind+frame.gust)*(frame.seconds*frame.seconds);
        double const friction=frame.banner?.93:frame.underwater?double(.7f):.855;
        auto const& nodes=data->nodes;
        for(size_t i=0;i<state.size();++i) {
            auto& p=state[i];
            auto const& node=nodes[i];
            auto const velocity=(p.position-p.previous)*friction;
            p.previous=p.position;
            if(node.locked()) continue;
            auto move=velocity+force;
            if(auto weight=node.restriction();weight>0.) move=move+(p.target-(p.position+move))*weight;
            p.force=move*(1./iterations);
        }
        for(unsigned it=0;it<iterations;++it) {
            auto const t=double(it+1)/iterations;
            auto const fixed=interpolate(anchor,frame.anchor,t);
            for(size_t i=0;i<state.size();++i) {
                auto& p=state[i];
                auto const& node=nodes[i];
                if(node.locked()) {
                    auto next=fixed.apply(node.position);
                    if((next-p.position).sq()>1000.) {live=false;return false;}
                    p.position=next;
                    if(frame.changeInstantly) p.previous=next;
                } else {
                    if(node.restriction()>0.) p.target=fixed.apply(node.position);
                    p.position=p.position+p.force;
                }
            }
            solve();
            for(auto const& collider:frame.parts) {
                auto const transform=interpolate(collider.previous,collider.current,t);
                auto const box=detail::expand(collider.localBox,collider.padding);
                auto const outer=detail::enclosing(transform,box);
                for(size_t i=0;i<state.size();++i) {
                    auto& p=state[i];
                    if(nodes[i].locked() || !detail::inside(p.position,outer)) continue;
                    auto local=transform.local(p.position);
                    if(detail::collidePart(local,box)) {
                        p.position=transform.apply(local);
                        if(frame.changeInstantly) p.previous=p.position;
                        ++counts.bodyContacts;
                    }
                }
            }
            if(frame.standingPole) {
                for(size_t i=9;i<state.size();++i)
                    counts.bodyContacts+=frame.standingPole->project(state[i].position);
            }
            ++counts.iterations;
        }
        for(size_t i=0;i<state.size();++i) {
            auto& p=state[i];
            if(nodes[i].locked()) continue;
            for(auto const& block:frame.world) if(detail::collideBlock(p.position,block,frame.banner?1.:.7f)) {
                ++counts.worldContacts;
                break;
            }
            if(!p.position.valid()) {live=false;return false;}
        }
        if(frame.standingPole) counts.bodyContacts+=frame.standingPole->separate(
            [&](unsigned i)->Vec& {return state[i].position;});
        anchor=frame.anchor;
        computeNormals();
        return true;
    }
    // Supply a render-time attachment pose to lock local-player pins to
    // the current animated body rather than interpolating a second time.
    template<class Emit>
    bool draw(double partial,Emit&& emit,bool smooth=false,uint32_t texture=0,Pose const* renderAnchor=nullptr,
              std::span<Vec const> positions={}) const {
        if(!positions.empty() && positions.size()!=state.size()) return false;
        if(!live || !(partial>=0. && partial<=1.) || (renderAnchor && !renderAnchor->valid())) return false;
        for(size_t i=0;i<data->faces.size();++i) {
            auto const& f=data->faces[i];
            std::array<mesh::Vertex,4> vertices{};
            for(unsigned j=0;j<f.count;++j) {
                auto const& c=f.corners[j];
                auto const& node=data->nodes[c.point];
                auto const& p=state[c.point];
                Vec xyz=!positions.empty()?positions[c.point]:
                    renderAnchor && node.locked()?renderAnchor->apply(node.position):
                    p.previous+(p.position-p.previous)*partial;
                vertices[j]={xyz,smooth?p.normal:normals[i],c.u,c.v};
            }
            auto tri=[&](unsigned b,unsigned c){
                emit(mesh::Triangle{i,0,texture,{vertices[0],vertices[b],vertices[c]}},Vec{1,1,1},1.f);
            };
            tri(1,2);
            if(f.count==4) tri(2,3);
        }
        return true;
    }
};
} // namespace physics_pro::cloth
