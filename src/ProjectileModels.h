#pragma once
#include "RagdollMesh.h"
#include "RagdollPolicy.h"
#include <bit>
#include <istream>
#include <numbers>

namespace physics_pro::projectiles {
using Vec=debris::Vec;
using Rotation=debris::Rotation;
namespace mesh=ragdoll::mesh;
namespace policy=ragdoll::policy;
enum class Kind : uint8_t {Snowball,Egg,Enderpearl};
enum class Model : uint8_t {Voxel,Round,Classic};
enum class Impact : uint8_t {Shatter,Bounce,Disappear};

struct Settings {
    Model model=Model::Voxel;
    Impact impact=Impact::Bounce;
    bool shade=false;
    double lifetime=3.,variance=3.;
    policy::Animation animation{};
    bool valid() const {
        return unsigned(model)<=2 && unsigned(impact)<=2 && lifetime>=0. && variance>=0. &&
               std::isfinite(lifetime+variance) && animation.valid();
    }
};
inline constexpr bool triangulated(Settings const& settings) {return settings.model==Model::Round;}
struct Shot {
    Kind kind;
    int32_t id,ticks; // stable client id and age in game ticks
    Vec previous,position;
    bool valid() const {return unsigned(kind)<3 && ticks>=0 && previous.sq()<=1.e16 && position.sq()<=1.e16;}
};

namespace detail {
class Random {
    static constexpr uint64_t multiplier=0x5deece66dULL,mask=(1ULL<<48)-1;
    uint64_t state;
    uint64_t bits(unsigned n) {
        state=(state*multiplier+11)&mask;
        return state>>(48-n);
    }
public:
    explicit Random(int32_t id):state((uint64_t(int64_t(id))^multiplier)&mask){}
    float nextFloat(){return float(bits(24))/16777216.f;}
    double nextDouble(){
        auto const high=bits(26);
        return double((high<<27)+bits(27))/9007199254740992.;
    }
};
inline Rotation orientation(Shot const& shot,double partial,bool removal) {
    Random rng(shot.id);
    Rotation q;
    for(int i=0;i<3;++i) {
        // The two v190b paths intentionally consume different Java draws.
        double const angle=removal?
            rng.nextDouble()*std::numbers::pi+(i==2?.5*double(float(shot.ticks)):0.):
            double(rng.nextFloat()*std::numbers::pi_v<float>+(i==2?.5f*(float(shot.ticks)+float(partial)):0.f));
        q=ragdoll::dynamics::product(q,{ragdoll::dynamics::xyz[i]*std::sin(angle*.5),std::cos(angle*.5)});
    }
    return q;
}
struct Face {
    std::array<mesh::Vertex,3> vertices{};
    Vec rgb{};
};
struct Part {
    std::vector<Face> faces;
    Vec offset{},size{};
};
struct Asset {
    Part whole;
    std::vector<Part> pieces;
};
using Texture=std::array<uint32_t,256>;
inline Vec sample(Texture const& rgb,double u,double v) {
    auto pixel=[](double coordinate){return size_t(std::clamp(int(coordinate*16.),0,15));};
    auto color=rgb[pixel(u)+16*pixel(v)];
    return Vec{double(color>>16),double((color>>8)&255),double(color&255)}*(1./255.);
}
template<class T> bool readValue(std::istream& stream,T& out) {
    static_assert(std::endian::native==std::endian::little && sizeof(float)==4);
    return bool(stream.read(reinterpret_cast<char*>(&out),sizeof(out)));
}
inline bool readPart(std::istream& stream,Part& part,Texture const& texture,bool voxel,uint32_t& available) {
    uint32_t n{};
    if(!readValue(stream,n) || !n || n>available || (voxel && n%2)) return false;
    available-=n;
    part.faces.resize(n);
    debris::Bounds box{{1,1,1},{-1,-1,-1}};
    std::array<float,3> offset{};
    for(auto& face:part.faces) {
        double u=0.,v=0.;
        for(auto& vertex:face.vertices) {
            std::array<float,8> values;
            if(!readValue(stream,values)) return false;
            vertex={{values[0],values[1],values[2]},{values[3],values[4],values[5]},values[6],values[7]};
            if(!(vertex.position.sq()<1. && std::abs(vertex.normal.sq()-1.)<.01 &&
                 std::abs(vertex.u)<2.f && std::abs(vertex.v)<2.f)) return false;
            box.include(vertex.position);
            for(unsigned k=0;k<3;++k) offset[k]+=values[k];
            u+=vertex.u;v+=vertex.v;
        }
        face.rgb=sample(texture,u/3.,v/3.);
    }
    // Mesh.calculateMeshOffsets averages unrolled vertices, including the
    // shared diagonal twice. This differs from averaging the OBJ positions.
    float const inv=1.f/float(3*n);
    part.offset={offset[0]*inv,offset[1]*inv,offset[2]*inv};
    part.size=box.size();
    if(!box.valid()) return false;
    for(auto& face:part.faces) for(auto& vertex:face.vertices)
        vertex.position=vertex.position-part.offset;
    if(voxel) for(size_t i=0;i<n;i+=2) {
        auto& a=part.faces[i];
        auto& b=part.faces[i+1];
        auto const& p=a.vertices;
        auto const& q=b.vertices;
        if((p[0].position-q[0].position).sq()>1.e-12 || (p[2].position-q[1].position).sq()>1.e-12 ||
           (p[0].position+p[2].position-p[1].position-q[2].position).sq()>1.e-9) return false;
        a.rgb=b.rgb=sample(texture,(p[0].u+p[2].u)*.5,(p[0].v+p[2].v)*.5);
        // The native sprite path derives its outward normal from AB x DA.
        if((p[1].position-p[0].position).cross(p[0].position-q[2].position).dot(p[0].normal)<0.) {
            std::swap(a.vertices[1],b.vertices[2]);
        }
    }
    return true;
}
template<class Emit>
void drawPart(Part const& part,size_t index,Kind kind,ragdoll::Pose pose,bool shade,
              policy::Appearance fade,Emit& emit) {
    if(!fade.drawable()) return;
    for(auto const& face:part.faces) {
        mesh::Triangle triangle{index,0,uint32_t(kind),face.vertices};
        for(auto& vertex:triangle.vertices) {
            vertex.position=pose.position+pose.rotation.apply(vertex.position*fade.scale);
            vertex.normal=shade?pose.rotation.apply(vertex.normal):Vec{0,1,0};
        }
        emit(triangle,face.rgb,fade.alpha);
    }
}
} // namespace detail

class Library {
    std::array<std::shared_ptr<detail::Asset const>,6> assets{};
    friend class Remnant;
    std::shared_ptr<detail::Asset const> select(Shot const& shot,Settings const& cfg) const {
        if(!shot.valid() || !cfg.valid() || cfg.model==Model::Classic) return {};
        return assets[2*size_t(shot.kind)+size_t(cfg.model)];
    }
public:
    // Transactional import. Live remnants retain the previous assets on reload.
    bool read(std::istream& stream) {
        Library next;
        std::array<char,8> magic;
        if(!detail::readValue(stream,magic) || std::string_view(magic.data(),8)!="FPPPRJ01") return false;
        constexpr uint32_t counts[]={169,32,65,70,99,23};
        uint32_t available=10308; // total triangles in both v190b loaders
        detail::Texture rgb;
        for(size_t i=0;i<assets.size();++i) {
            bool const voxel=i%2==0;
            if(voxel && (!detail::readValue(stream,rgb) ||
                std::any_of(rgb.begin(),rgb.end(),[](auto v){return v>0xffffff;}))) return false;
            auto row=std::make_shared<detail::Asset>();
            uint32_t size{};
            if(!detail::readValue(stream,size) || size!=1 ||
               !detail::readPart(stream,row->whole,rgb,voxel,available) ||
               !detail::readValue(stream,size) || size!=counts[i]) return false;
            row->pieces.resize(size);
            for(auto& piece:row->pieces)
                if(!detail::readPart(stream,piece,rgb,voxel,available)) return false;
            next.assets[i]=std::move(row);
        }
        if(available || stream.peek()!=std::char_traits<char>::eof() || stream.bad()) return false;
        *this=std::move(next);
        return true;
    }
    template<class Emit> bool flight(Shot const& shot,Settings const& cfg,double partial,Emit&& emit) const {
        auto asset=select(shot,cfg);
        if(!asset || !(partial>=0. && partial<=1.)) return false;
        auto const position=shot.previous+(shot.position-shot.previous)*partial;
        detail::drawPart(asset->whole,0,shot.kind,{position,detail::orientation(shot,partial,false)},
                         cfg.shade,{1,1},emit);
        return true;
    }
};
} // namespace physics_pro::projectiles
