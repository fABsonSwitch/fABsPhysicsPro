#pragma once
#include "RagdollDynamics.h"
#include <string>

namespace physics_pro::ragdoll::mesh {
struct Vertex {
    Vec position{},normal{};
    float u{},v{};
};
struct Face {
    std::array<Vertex,4> vertices{};
    uint8_t count=4;
    uint32_t material{},texture{};
};
// Native sprites use the first horizontal edge and the reversed
// vertical edge. Reverse U with the geometry to preserve the texel at
// each corner even for a mirrored model or a rotated texture.
inline void orient(std::array<Vec,4>& p,Vec center,float& u,float& width) {
    auto normal=(p[1]-p[0]).cross(p[0]-p[3]);
    if(normal.dot(p[0]-center)<0.) {
        std::swap(p[0],p[1]);
        std::swap(p[2],p[3]);
        u+=width;
        width=-width;
    }
}
struct Source {
    std::string_view role;
    Vec pivot;
    std::span<Face const> faces;
    unsigned cube=0;
    Vec scale{1,1,1}; // For the rig. Positions and normals are already posed.
    Vec boxSize{};    // Optional full collider lengths, in blocks.
};
struct Triangle {
    size_t source{};
    uint32_t material{},texture{};
    std::array<Vertex,3> vertices{};
};

inline bool validVertex(Vertex const& v) {
    return narrowed(v.position).valid() && v.normal.valid() && std::isfinite(v.u) && std::isfinite(v.v);
}
// Optional pre-pose scale about the capture origin. Normals use the
// inverse-transpose. Do not call this again on transformed input.
inline std::optional<Vertex> scaled(Vertex v,Vec factor) {
    if(!validVertex(v) || !factor.valid() || !(factor.x>0 && factor.y>0 && factor.z>0)) return {};
    v.position=v.position.times(factor);
    if(v.normal.sq()>0.) {
        v.normal=Vec{v.normal.x/factor.x,v.normal.y/factor.y,v.normal.z/factor.z}.unit();
        if(v.normal.sq()<.5) return {};
    }
    if(!validVertex(v)) return {};
    return v;
}

class Mesh {
    static constexpr size_t faceCap=4096;
    struct Section {
        std::string name;
        unsigned cube{};
        Vec center{},size{};
        size_t begin{},end{};
    };
    std::vector<Section> sections;
    std::vector<Triangle> triangles;
    Rig loaded;

    bool append(size_t source,Face const& face,std::vector<Vec>& points) {
        if(face.count!=3 && face.count!=4) return false;
        for(unsigned j=0;j<face.count;++j) if(!validVertex(face.vertices[j])) return false;
        // Preserve corner order and UV seams. Count the four input vertices
        // once for the Java mean, even though the first diagonal is shared.
        bool used[4]{};
        for(unsigned j=1;j+1<face.count;++j) {
            Triangle t{source,face.material,face.texture,
                       {face.vertices[0],face.vertices[j],face.vertices[j+1]}};
            auto& v=t.vertices;
            Vec const cross=(v[1].position-v[0].position).cross(v[2].position-v[0].position);
            if(!cross.valid()) return false;
            if(cross.sq()<=1.e-24) continue;
            for(auto& corner:v) corner.normal=(corner.normal.sq()>1.e-24?corner.normal:cross).unit();
            triangles.push_back(t);
            used[0]=used[j]=used[j+1]=true;
        }
        for(unsigned j=0;j<face.count;++j) if(used[j]) points.push_back(face.vertices[j].position);
        return true;
    }
    bool build(std::span<Source const> sources,Settings settings,std::optional<Layout> layout,
               std::span<Connection const> edges) {
        if(sources.empty() || sources.size()>partCap || !settings.valid()) return false;
        size_t count=0;
        for(auto const& s:sources) {
            if(s.faces.empty() || s.faces.size()>faceCap-count || s.role.size()>128) return false;
            count+=s.faces.size();
        }
        triangles.reserve(count*2);
        sections.reserve(sources.size());
        std::vector<Vec> points;
        std::vector<Part> parts;
        std::vector<Bone> bones;
        parts.reserve(sources.size());
        bones.reserve(sources.size());
        for(auto const& s:sources) {
            auto const begin=triangles.size();
            points.clear();
            for(auto const& f:s.faces) if(!append(sections.size(),f,points)) return false;
            auto const pose=capture(s.pivot,points,s.scale);
            if(!pose || !s.boxSize.valid()) return false;
            Vec size=s.boxSize;
            if(size.sq()==0.) {
                debris::Bounds box{points.front(),points.front()};
                for(auto p:points) box.include(p);
                size=box.size();
            } else if(!(size.x>0 && size.y>0 && size.z>0)) return false;
            for(size_t i=begin;i<triangles.size();++i)
                for(auto& v:triangles[i].vertices) v.position=v.position-pose->offset;
            sections.push_back({std::string(s.role),s.cube,pose->offset,size,begin,triangles.size()});
            parts.push_back(*pose);
            bones.push_back({s.role,*pose,s.cube});
        }
        auto result=layout?loadNamed(*layout,bones,settings):load(parts,edges,settings);
        if(!result) return false;
        for(auto i:result->bodies) for(int axis=0;axis<3;++axis) {
            double const side=sections[i].size[axis];
            if(!(side>=.001 && side<=64.)) return false;
        }
        // Dynamics composes fixed shifts in the common pose frame. Rebase
        // once to cancel the float rounding of these shifts at bind pose.
        for(auto const& a:result->attachments) {
            auto& section=sections[a.child];
            auto const center=sections[a.parent].center+a.shift;
            for(size_t i=section.begin;i<section.end;++i)
                for(auto& v:triangles[i].vertices) v.position=v.position+(section.center-center);
            section.center=center;
        }
        loaded=std::move(*result);
        return true;
    }
public:
    bool bind(Layout layout,std::span<Source const> sources,Settings settings={}) {
        Mesh next;
        if(!next.build(sources,settings,layout,{})) return false;
        *this=std::move(next);
        return true;
    }
    bool bind(std::span<Connection const> edges,std::span<Source const> sources,Settings settings={}) {
        Mesh next;
        if(!next.build(sources,settings,std::nullopt,edges)) return false;
        *this=std::move(next);
        return true;
    }
    Rig const& rig() const {return loaded;}
    size_t triangleCount() const {return triangles.size();}
    size_t sourceCount() const {return sections.size();}
    std::string_view role(size_t i) const {return i<sections.size()?std::string_view(sections[i].name):std::string_view{};}
    unsigned cube(size_t i) const {return i<sections.size()?sections[i].cube:0;}
    std::vector<Seed> seeds(Vec worldOrigin={}) const {
        std::vector<Seed> result;
        if(!worldOrigin.valid()) return result;
        result.reserve(sections.size());
        for(auto const& section:sections) result.push_back({worldOrigin+section.center,section.size});
        return result;
    }
    // Consume synchronously with the matching Dynamics instance. No renderer
    // resources are owned here. Each callback receives a temporary triangle.
    template<class Emit> bool draw(Dynamics const& state,double alpha,Emit&& emit,double scale=1.) const {
        if(!(scale>0. && scale<=2.)) return false;
        return drawScaled(state,alpha,emit,[&](size_t){return scale;});
    }
    template<class Emit,class Scale> bool drawScaled(Dynamics const& state,double alpha,Emit&& emit,Scale byPart) const {
        if(sections.empty() || !std::isfinite(alpha) || state.pose(sections.size()) ||
           !state.pose(sections.size()-1)) return false;
        for(size_t source=0;source<sections.size();++source) {
            double const scale=byPart(source);
            if(scale==0.) continue;
            if(!(scale>0. && scale<=2.)) return false;
            auto const pose=state.pose(source,alpha,scale);
            if(!pose) return false;
            auto const& section=sections[source];
            for(size_t i=section.begin;i<section.end;++i) {
                auto t=triangles[i];
                for(auto& vertex:t.vertices) {
                    vertex.position=pose->position+pose->rotation.apply(vertex.position*scale);
                    vertex.normal=pose->rotation.apply(vertex.normal);
                }
                emit(static_cast<Triangle const&>(t));
            }
        }
        return true;
    }
};
} // namespace physics_pro::ragdoll::mesh
