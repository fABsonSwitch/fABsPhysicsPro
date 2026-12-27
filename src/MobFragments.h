#pragma once
#include "RagdollMesh.h"
#include "RagdollPolicy.h"
#include <charconv>
#include <sstream>
#include <locale>

namespace physics_pro::ragdoll::fragments {
enum class Mode : uint8_t {Blocky=1,Fractured=2,FracturedBlood=3};
struct Cuboid {
    std::span<mesh::Face const> faces; // Y+, Y-, Z-, Z+, X-, X+ in capture coordinates
    Vec size;                          // unposed lengths in blocks
};
struct Part {
    size_t cuboid{};
    float lifetime{},remaining{};
    double mass{};
    Seed seed{};
    size_t begin{},end{};
};

namespace detail {
using Vertex=mesh::Vertex;
struct Facet {
    std::array<Vertex,3> v;
    int side;
};
struct Chunk {
    std::vector<Facet> faces;
    double volume{};
};
using Pattern=std::vector<Chunk>;
constexpr Vec normals[]={{0,0,1},{1,0,0},{0,0,-1},{-1,0,0},{0,1,0},{0,-1,0}};
constexpr int nativeSide[]{3,5,2,4,0,1};
inline int sideFor(Vec normal) {
    for(int i=0;i<6;++i) if(normal.dot(normals[i])>std::cos(.01)) return i;
    return -1;
}
inline bool index(std::string_view& token,size_t bound,size_t& out,bool last) {
    auto const* end=token.data()+token.size();
    auto parsed=std::from_chars(token.data(),end,out);
    if(parsed.ec!=std::errc{} || out==0 || out>bound) return false;
    --out;
    if(last) return parsed.ptr==end;
    if(parsed.ptr==end || *parsed.ptr!='/') return false;
    token.remove_prefix(size_t(parsed.ptr-token.data())+1);
    return true;
}
// Narrow in-memory reader for the supplied little_1..3 OBJ format. Material
// references are inert. No external files, paths or texture names are opened.
inline bool parse(Pattern& out,unsigned variant,std::string_view bytes) {
    if(variant>=3 || bytes.empty() || bytes.size()>262144) return false;
    std::vector<Vec> positions,directions;
    std::vector<std::array<float,2>> uv;
    size_t count=0;
    while(!bytes.empty()) {
        size_t const cut=bytes.find('\n');
        auto line=bytes.substr(0,cut);
        bytes.remove_prefix(cut==bytes.npos?bytes.size():cut+1);
        if(line.size()>1024) return false;
        std::istringstream row{std::string(line)};
        row.imbue(std::locale::classic());
        std::string tag;
        if(!(row>>tag) || tag[0]=='#' || tag=="s" || tag=="mtllib" || tag=="usemtl") continue;
        if(tag=="o") {
            if(out.size()>=debris::mesh::little[variant]) return false;
            out.emplace_back();
            continue;
        }
        if(out.empty()) return false;
        if(tag=="v" || tag=="vn") {
            float x,y,z;
            if(!(row>>x>>y>>z)) return false;
            Vec const p{x,y,z};
            if(tag=="v") {
                if(!(std::max({std::abs(x),std::abs(y),std::abs(z)})<=.501f) || positions.size()>=4096) return false;
                positions.push_back(p);
            } else {
                if(!(std::abs(p.sq()-1.)<.005) || directions.size()>=4096) return false;
                directions.push_back(p);
            }
        } else if(tag=="vt") {
            float u,v;
            if(!(row>>u>>v) || !(u>=0 && u<=1 && v>=0 && v<=1) || uv.size()>=4096) return false;
            uv.push_back({u,v});
        } else if(tag=="f") {
            if(++count>1024) return false;
            Facet f{};
            for(auto& v:f.v) {
                std::string token;
                if(!(row>>token)) return false;
                std::string_view ref=token;
                size_t a,b,c;
                if(!index(ref,positions.size(),a,false) || !index(ref,uv.size(),b,false) ||
                   !index(ref,directions.size(),c,true)) return false;
                v={positions[a],directions[c],uv[b][0],uv[b][1]};
            }
            f.side=sideFor(f.v[0].normal);
            auto const a=f.v[0].position,b=f.v[1].position,c=f.v[2].position;
            if((b-a).cross(c-a).sq()<=1.e-24) return false;
            out.back().volume+=a.dot(b.cross(c))/6.;
            for(auto& v:f.v) v.position=v.position+Vec{.5,.5,.5};
            out.back().faces.push_back(f);
        } else return false;
        if(row>>tag) return false;
    }
    constexpr size_t faceCounts[]{272,194,238};
    if(count!=faceCounts[variant] || out.size()!=debris::mesh::little[variant]) return false;
    for(auto const& c:out) if(!(c.volume>0 && c.volume<1)) return false;
    return true;
}

inline Pattern const& fallback(unsigned variant) {
    static auto const all=[] {
        std::array<Pattern,3> patterns;
        for(unsigned i=0;i<3;++i) for(auto const& shape:debris::mesh::generate(true,i,false)) {
            Chunk chunk;
            chunk.volume=shape->volume;
            for(auto const& t:shape->faces) {
                auto const n=(t.b-t.a).cross(t.c-t.a).unit();
                int side=-1;
                for(int k=0;k<6;++k)
                    if(normals[k].dot(n)>.999999 && std::abs(normals[k].dot(t.a-Vec{.5,.5,.5})-.5)<1.e-8) side=k;
                Facet facet{{Vertex{t.a,n},Vertex{t.b,n},Vertex{t.c,n}},side};
                for(auto& v:facet.v) {
                    v.u=float(v.position.x);
                    v.v=float(v.position.y);
                }
                chunk.faces.push_back(facet);
            }
            patterns[i].push_back(std::move(chunk));
        }
        return patterns;
    }();
    return all[variant];
}
struct Frame {
    Vec center{},x{},y{},z{};
    double determinant{};
    bool setup(Cuboid const& cube) {
        Vec mid[6]{};
        if(cube.faces.size()!=6) return false;
        for(size_t i=0;i<6;++i) {
            auto const& f=cube.faces[i];
            if(f.count!=4) return false;
            for(auto const& p:f.vertices) {
                if(!mesh::validVertex(p) || p.position.sq()>4096.) return false;
                mid[i]=mid[i]+p.position*.25;
            }
        }
        center=(mid[0]+mid[1])*.5;
        x=mid[5]-mid[4];y=mid[0]-mid[1];z=mid[3]-mid[2];
        determinant=x.dot(y.cross(z));
        if(std::abs(determinant)<1.e-12) return false;
        // Reject missing/duplicate sides, malformed quads and accidentally
        // combined segments. A rotated UV sequence can start on any corner.
        for(size_t i=0;i<6;++i) {
            auto const& f=cube.faces[i].vertices;
            unsigned mask=0;
            for(auto const& v:f) {
                auto d=v.position-center;
                Vec const p=Vec{d.dot(y.cross(z)),d.dot(z.cross(x)),d.dot(x.cross(y))}*(1./determinant);
                for(int k=0;k<3;++k) if(std::abs(std::abs(p[k])-.5)>1.e-4) return false;
                unsigned key=unsigned(p.x>0)+2*unsigned(p.y>0)+4*unsigned(p.z>0);
                mask|=1u<<key;
            }
            constexpr unsigned expected[]{204,51,15,240,85,170};
            if(mask!=expected[i] || (f[0].position+f[2].position-f[1].position-f[3].position).sq()>1.e-10) return false;
        }
        return true;
    }
    Vec point(Vec p) const {return center+x*(p.x-.5)+y*(p.y-.5)+z*(p.z-.5);}
    Vec normal(Vec n) const {return ((y.cross(z)*n.x+z.cross(x)*n.y+x.cross(y)*n.z)*(1./determinant)).unit();}
};
inline Vec uvPoint(int side,double u,double v) {
    switch(side) {
    case 1:return {1,v,1-u};
    case 2:return {1-u,v,0};
    case 3:return {0,v,u};
    case 4:return {u,1,1-v};
    case 5:return {u,0,1-v};
    default:return {u,v,1};
    }
}
// Project onto the posed quad's two UV axes, preserving Bedrock flips
// and quarter-turns that a plain min/max rectangle would lose.
inline void project(Vertex& vertex,Vec pos,mesh::Face const& face) {
    auto const& v=face.vertices;
    auto const h=v[1].position-v[0].position,k=v[3].position-v[0].position,r=pos-v[0].position;
    auto const n=h.cross(k);
    double const s=std::clamp(r.cross(k).dot(n)/n.sq(),0.,1.);
    double const t=std::clamp(h.cross(r).dot(n)/n.sq(),0.,1.);
    vertex.u=float(v[0].u+(v[1].u-v[0].u)*s+(v[3].u-v[0].u)*t);
    vertex.v=float(v[0].v+(v[1].v-v[0].v)*s+(v[3].v-v[0].v)*t);
}
} // namespace detail

class Patterns {
    std::array<detail::Pattern,3> variants;
    friend class Model;
public:
    bool load(unsigned variant,std::string_view bytes) {
        detail::Pattern next;
        if(!detail::parse(next,variant,bytes)) return false;
        variants[variant]=std::move(next);
        return true;
    }
    bool loaded(unsigned variant) const {return variant<3 && !variants[variant].empty();}
};

class Model {
    struct Surface {mesh::Triangle triangle;Vec tint;};
    std::vector<Surface> surfaces;
    std::vector<Part> pieces;
    Rig disconnected;
    bool append(Cuboid const& cube,size_t index,detail::Frame const& frame,
                detail::Chunk const* chunk,bool blood,bool imported,bool tiny) {
        if(pieces.size()>=partCap) return false;
        size_t const first=surfaces.size();
        Vec const white{1,1,1};
        Vec center{};
        if(!chunk) {
            // Intact cubes use the original 24 submitted corners for the mean.
            for(auto const& f:cube.faces) for(auto const& v:f.vertices) center=center+v.position;
            center=center*(1./24.);
            for(auto const& f:cube.faces) {
                for(unsigned j=1;j<=2;++j) {
                    mesh::Triangle t{pieces.size(),f.material,f.texture,
                        {f.vertices[0],f.vertices[j],f.vertices[j+1]}};
                    auto const& v=t.vertices;
                    auto n=(v[1].position-v[0].position).cross(v[2].position-v[0].position).unit();
                    if(n.sq()<.5) continue;
                    if(n.dot(v[0].position-center)<0) n=n*(-1.);
                    for(auto& p:t.vertices) p.normal=p.normal.sq()>1.e-24?p.normal.unit():n;
                    surfaces.push_back({t,white});
                }
            }
        } else {
            for(auto const& facet:chunk->faces) {
                int const side=std::max(0,facet.side);
                auto const& face=cube.faces[detail::nativeSide[side]];
                mesh::Triangle tri{pieces.size(),face.material,face.texture,facet.v};
                for(auto& p:tri.vertices) {
                    Vec const sample=imported || facet.side<0?detail::uvPoint(side,p.u,p.v):p.position;
                    detail::project(p,frame.point(sample),face);
                    p.position=frame.point(p.position);
                    p.normal=frame.normal(p.normal);
                    center=center+p.position;
                }
                auto const& src=face.vertices;
                auto const faceCross=(src[1].position-src[0].position).cross(src[3].position-src[0].position);
                auto const& v=tri.vertices;
                auto const cross=(v[1].position-v[0].position).cross(v[2].position-v[0].position);
                if((faceCross.dot(src[0].position-frame.center)<0)!=(cross.dot(v[0].normal)<0))
                    std::swap(tri.vertices[1],tri.vertices[2]);
                surfaces.push_back({tri,blood && facet.side<0?Vec{.6,0,0}:white});
            }
            center=center*(1./double(3*chunk->faces.size()));
        }
        if(first==surfaces.size() || surfaces.size()>4096) return false;
        debris::Bounds bounds{center,center};
        for(size_t k=first;k<surfaces.size();++k) for(auto& v:surfaces[k].triangle.vertices) {
            if(!mesh::validVertex(v)) return false;
            bounds.include(v.position);
            v.position=v.position-center;
        }
        // Dynamics accepts box proxies. Preserve the integrated mass by
        // rescaling that box to the fragment's volume at density 0.1.
        double const volume=tiny?.02*.02*.02/6.:std::abs(frame.determinant)*(chunk?chunk->volume:1.);
        if(!(volume>0. && std::isfinite(volume))) return false;
        Vec const size=tiny?Vec{1,1,1}*std::cbrt(volume):bounds.size()*std::cbrt(volume/bounds.volume());
        for(int i=0;i<3;++i) if(!(size[i]>=.001 && size[i]<=64.)) return false;
        disconnected.bodies.push_back(pieces.size());
        disconnected.roots.push_back(pieces.size());
        pieces.push_back({index,0,0,.1*volume,Seed{center,size},first,surfaces.size()});
        return true;
    }
    template<class UnitFloat>
    bool build(Mode mode,std::span<Cuboid const> cubes,Settings const& settings,float speed,UnitFloat& unit,
               Patterns const* patterns) {
        if(unsigned(mode)<1 || unsigned(mode)>3 || cubes.empty() || cubes.size()>partCap || !settings.valid() ||
           !(speed>=0 && std::isfinite(speed))) return false;
        disconnected.settings=settings;
        for(size_t i=0;i<cubes.size();++i) {
            auto const& cube=cubes[i];
            auto const size=cube.size;
            if(!size.valid() || size.x<0 || size.y<0 || size.z<0) return false;
            double const volume=double(float(size.x)*float(size.y)*float(size.z));
            bool const tiny=volume<=.0001;
            if(tiny && mode!=Mode::Blocky) continue;
            detail::Frame frame;
            if(tiny) {
                if(cube.faces.size()!=6) return false;
                for(auto const& f:cube.faces) {
                    if(f.count!=4) return false;
                    for(auto const& v:f.vertices) if(!mesh::validVertex(v)) return false;
                }
            } else if(!frame.setup(cube)) return false;
            if(mode==Mode::Blocky || volume<=.04) {
                if(!append(cube,i,frame,nullptr,false,false,tiny)) return false;
                continue;
            }
            float const roll=float(unit());
            if(!(roll>=0 && roll<1)) return false;
            unsigned const variant=unsigned(roll*3.f);
            bool const imported=patterns && patterns->loaded(variant);
            auto const& pattern=imported?patterns->variants[variant]:detail::fallback(variant);
            for(auto const& chunk:pattern)
                if(!append(cube,i,frame,&chunk,mode==Mode::FracturedBlood,imported,false)) return false;
        }
        // PhysicsWorld adds each root's children before the root. The
        // updater's random force targets only the returned root body.
        for(size_t first=0;first<pieces.size();) {
            size_t end=first+1;
            while(end<pieces.size() && pieces[end].cuboid==pieces[first].cuboid) ++end;
            for(size_t k=first+1;k<=end;++k) {
                auto& piece=pieces[k==end?first:k];
                auto life=sampleLifetime(settings,float(unit()),speed);
                if(!life) return false;
                piece.lifetime=piece.remaining=*life;
            }
            for(int j=0;j<3;++j) {
                float const u=float(unit());
                if(!(u>=0.f && u<1.f)) return false;
                pieces[first].seed.velocity[j]=(u-.5f)*9.f;
            }
            first=end;
        }
        return !pieces.empty();
    }
public:
    template<class UnitFloat> bool bind(Mode mode,std::span<Cuboid const> cubes,Settings const& settings,
                                      float despawnSpeed,UnitFloat&& unit,Patterns const* patterns=nullptr) {
        Model next;
        if(!next.build(mode,cubes,settings,despawnSpeed,unit,patterns)) return false;
        *this=std::move(next);
        return true;
    }
    Rig const& rig() const {return disconnected;}
    std::span<Part const> parts() const {return pieces;}
    size_t triangleCount() const {return surfaces.size();}
    std::vector<Seed> seeds(Vec origin={}) const {
        std::vector<Seed> result;
        if(!origin.valid()) return result;
        result.reserve(pieces.size());
        for(auto const& part:pieces) {
            auto seed=part.seed;
            seed.position=seed.position+origin;
            result.push_back(seed);
        }
        return result;
    }
    void advanceTime(double seconds) {
        for(auto& part:pieces) if(part.remaining>0.) part.remaining=policy::tick(part.remaining,seconds);
    }
    bool expired() const {
        return std::none_of(pieces.begin(),pieces.end(),[](auto const& p){return p.remaining>0.f;});
    }
    template<class Emit> bool draw(Dynamics const& state,double alpha,Emit&& emit,policy::Animation animation={}) const {
        return drawAnimated(state,alpha,emit,animation,[](float t){return t;});
    }
    template<class Emit,class Curve>
    bool drawAnimated(Dynamics const& state,double alpha,Emit&& emit,policy::Animation animation,Curve curve) const {
        if(!animation.valid()) return false;
        return drawStyled(state,alpha,emit,[&](size_t,float life){
            return life>0?policy::appearance(life,animation,curve):policy::Appearance{};
        });
    }
    template<class Emit,class Style>
    bool drawStyled(Dynamics const& state,double alpha,Emit&& emit,Style style) const {
        if(pieces.empty() || !std::isfinite(alpha) ||
           state.pose(pieces.size()) || !state.pose(pieces.size()-1)) return false;
        for(size_t i=0;i<pieces.size();++i) {
            auto const& part=pieces[i];
            auto const fade=style(i,part.remaining);
            if(!fade.drawable()) continue;
            auto const pose=state.pose(i,alpha);
            if(!pose) return false;
            for(size_t k=part.begin;k<part.end;++k) {
                auto t=surfaces[k].triangle;
                for(auto& v:t.vertices) {
                    v.position=pose->position+pose->rotation.apply(v.position)*fade.scale;
                    v.normal=pose->rotation.apply(v.normal);
                }
                emit(static_cast<mesh::Triangle const&>(t),surfaces[k].tint,fade.alpha);
            }
        }
        return true;
    }
};
} // namespace physics_pro::ragdoll::fragments
