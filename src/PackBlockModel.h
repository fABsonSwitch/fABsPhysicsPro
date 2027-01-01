#pragma once
#include "VegetationMesh.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <glm/glm.hpp>
#include <optional>
#include <span>
#include <vector>

// Finds the faces of one custom block in a finished terrain section. The
// terrain builder reports the boxes it emitted for that block. Only a face
// whose corners and winding match a side of those boxes is taken, so the
// moving model is the mapped geometry itself and never a neighbour's face.
namespace physics_pro::vegetation::pack {
// A broken block is no longer in the terrain when debris is drawn. Copy
// only atlas coordinates from the source mesh, never any renderer objects.
inline bool skinFromFaces(vegetation::Mesh const& mesh,debris::draw::Skin& skin) {
    std::array<double,6> area{};
    double largest=0;
    debris::draw::Tile fallback{};
    for(auto const& q:mesh.quads) {
        // Mirrored UVs reverse the sprite normal without changing the
        // physical face. Orient it away from the model centre.
        auto const face=debris::draw::face(q.normal.dot(q.center-mesh.center)<0?q.normal*(-1.):q.normal);
        auto const a=q.halfHeight*q.halfWidth;
        debris::draw::Tile tile{q.lo,q.hi,0};
        if(!tile.valid() || !(a>area[face]))continue;
        area[face]=a;
        skin.tiles[face]=tile;
        if(a>largest){largest=a;fallback=tile;}
    }
    if(!largest)return false;
    for(unsigned i=0;i<6;++i) if(!area[i])skin.tiles[i]=fallback;
    return true;
}
struct Box {
    glm::mat4 matrix{1.f}; // unit cube to section
    unsigned faces{};      // number of visible faces
};
struct Mesh {
    std::span<glm::vec3 const> positions;
    std::span<glm::vec2 const> uvs;
    std::span<uint32_t const> colors;  // empty for white
    std::span<uint32_t const> indices; // empty for a plain quad list
};
using Quad=std::array<uint32_t,4>; // the first three keep the winding
inline std::optional<std::vector<Quad>> quads(Mesh const& mesh) {
    auto const n=mesh.positions.size();
    if(!n || n>0xffffffffu || mesh.uvs.size()!=n || (!mesh.colors.empty() && mesh.colors.size()!=n)) return {};
    std::vector<Quad> out;
    if(mesh.indices.empty()) {
        if(n%4) return {};
        out.reserve(n/4);
        for(uint32_t i=0;i<n;i+=4) out.push_back({i,i+1,i+2,i+3});
        return out;
    }
    if(mesh.indices.size()%6) return {};
    out.reserve(mesh.indices.size()/6);
    for(size_t i=0;i<mesh.indices.size();i+=6) {
        auto const six=mesh.indices.subspan(i,6);
        if(std::any_of(six.begin(),six.end(),[&](uint32_t v){return v>=n;})) return {};
        Quad q{six[0],six[1],six[2],six[0]};
        unsigned fresh=0;
        for(auto v:six.subspan(3)) if(v!=q[0] && v!=q[1] && v!=q[2]) {q[3]=v;++fresh;}
        if(fresh!=1 || q[0]==q[1] || q[1]==q[2] || q[0]==q[2]) return {};
        out.push_back(q);
    }
    return out;
}
inline constexpr float tolerance=1.f/1024.f;
// base is the low corner of the unit cube, winding the sign of a front face.
inline std::optional<std::vector<Quad>> match(Mesh const& mesh,std::span<Quad const> all,std::span<Box const> boxes,
                                             float base,float winding) {
    std::vector<Quad> out;
    for(auto const& box:boxes) {
        auto const& m=box.matrix;
        glm::vec3 const axis[3]{glm::vec3(m[0]),glm::vec3(m[1]),glm::vec3(m[2])};
        glm::vec3 const low=glm::vec3(m[3])+(axis[0]+axis[1]+axis[2])*base;
        float const mirror=glm::dot(axis[0],glm::cross(axis[1],axis[2]))<0.f?-1.f:1.f;
        unsigned found=0,flat=0;
        for(int side=0;side<6;++side) {
            int const a=side/2,b=(a+1)%3,c=(a+2)%3;
            glm::vec3 const origin=low+(side%2?axis[a]:glm::vec3(0.f));
            glm::vec3 const outward=glm::cross(axis[b],axis[c])*(side%2?mirror:-mirror);
            if(glm::length(outward)<1.e-6f) {++flat;continue;}
            glm::vec3 const corner[4]{origin,origin+axis[b],origin+axis[c],origin+axis[b]+axis[c]};
            Quad const* hit=nullptr;
            for(auto const& q:all) {
                unsigned used=0;
                for(auto index:q) for(unsigned k=0;k<4;++k) {
                    auto const d=glm::abs(mesh.positions[index]-corner[k]);
                    if(!(used&(1u<<k)) && d.x<=tolerance && d.y<=tolerance && d.z<=tolerance) {used|=1u<<k;break;}
                }
                if(used!=15) continue;
                auto const& p=mesh.positions;
                auto const normal=glm::cross(p[q[1]]-p[q[0]],p[q[2]]-p[q[0]]);
                if(glm::dot(normal,outward)*winding<=0.f) continue;
                if(hit) return {}; // two boxes share this side
                hit=&q;
            }
            if(hit) {out.push_back(*hit);++found;}
        }
        // A plane can list faces on its edges that have no area.
        if(found>box.faces || found+flat<box.faces) return {};
    }
    if(out.empty() || out.size()>maxFaces) return {};
    std::sort(out.begin(),out.end());
    if(std::adjacent_find(out.begin(),out.end())!=out.end()) return {};
    return out;
}
// Declines the whole block unless every emitted face is found exactly once.
inline std::optional<vegetation::Mesh> model(Mesh const& mesh,std::span<Box const> boxes,Cell local) {
    if(boxes.empty() || boxes.size()>maxFaces) return {};
    auto all=quads(mesh);
    if(!all) return {};
    // Most of a section is elsewhere. Keep only faces near this block.
    std::erase_if(*all,[&](Quad const& q){
        return std::any_of(q.begin(),q.end(),[&](uint32_t i){
            auto const& p=mesh.positions[i];
            return !(p.x>=float(local.x)-1.01f && p.x<=float(local.x)+2.01f && p.y>=float(local.y)-1.01f &&
                     p.y<=float(local.y)+2.01f && p.z>=float(local.z)-1.01f && p.z<=float(local.z)+2.01f);
        });
    });
    std::optional<std::vector<Quad>> chosen;
    for(float base:{0.f,-.5f}) for(float winding:{1.f,-1.f}) {
        auto next=match(mesh,*all,boxes,base,winding);
        if(!next) continue;
        if(chosen && *chosen!=*next) return {};
        chosen=std::move(next);
    }
    if(!chosen) return {};
    std::vector<Vertex> vertices;
    vertices.reserve(chosen->size()*4);
    for(auto const& q:*chosen) for(auto i:q) {
        auto const& p=mesh.positions[i];
        auto const& uv=mesh.uvs[i];
        vertices.push_back({{double(p.x)-local.x,double(p.y)-local.y,double(p.z)-local.z},{uv.x,uv.y},
                            mesh.colors.empty()?0xffffffffu:mesh.colors[i]});
    }
    return capture(vertices);
}

// Which pipeline steps to watch. They are recognised by the data they return.
class Probe {
public:
    enum Role : unsigned {Blocks=1,Streams=2};
    static constexpr size_t slots=4;
    static constexpr unsigned patience=400;
    enum class State {Seek,Found,Watch,Ready,Off};
private:
    std::array<uintptr_t,slots> targets{};
    std::array<unsigned,slots> roles{};
    size_t count{};
    unsigned seen{};
    State now=State::Seek;
public:
    State state() const {return now;}
    size_t size() const {return count;}
    uintptr_t target(size_t i) const {return targets[i];}
    unsigned role(size_t i) const {return roles[i];}
    void offer(std::span<uintptr_t const> list) {
        if(now!=State::Seek) return;
        std::array<uintptr_t,slots> next{};
        size_t n=0;
        for(auto a:list) {
            if(!a || std::find(next.begin(),next.begin()+n,a)!=next.begin()+n) continue;
            if(n==slots) {now=State::Off;return;}
            next[n++]=a;
        }
        if(n<2) return; // incomplete, look at the next section
        targets=next;count=n;now=State::Found;
    }
    void installed(bool ok) {if(now==State::Found) now=ok?State::Watch:State::Off;}
    void result(size_t i,unsigned found) {
        if(now!=State::Watch || i>=count) return;
        roles[i]|=found;
        unsigned all=0;
        for(auto r:roles) all|=r;
        if(all==(Blocks|Streams)) now=State::Ready;
        else if(++seen>patience) now=State::Off;
    }
    void off() {now=State::Off;}
};
} // namespace physics_pro::vegetation::pack
