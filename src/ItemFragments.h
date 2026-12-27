#pragma once
#include "RagdollMesh.h"
#include "RagdollPolicy.h"

namespace physics_pro::item_fragments {
using Vec=debris::Vec;
namespace mesh=ragdoll::mesh;
namespace policy=ragdoll::policy;

struct Settings {
    bool eating=true,itemBreak=true;
    double range=96.,lifetime=.1,variance=3.;
    size_t budget=1024; // native admission limit, counted before replacing stock
    policy::Animation animation{};
    bool valid() const {
        return range>=0 && std::isfinite(range*range) && lifetime>=0 && std::isfinite(lifetime) &&
               variance>=0 && std::isfinite(variance) && budget<=1024 && animation.valid();
    }
};
struct Atlas {
    float u0{},v0{},u1=1.f,v1=1.f;
    uint32_t texture{};
    bool valid() const {
        return u0>=0 && u0<u1 && u1<=1 && v0>=0 && v0<v1 && v1<=1;
    }
};
struct Bite {
    Vec eye,camera;
    float pitchDegrees{},yawDegrees{};
    unsigned sourceCount{}; // vanilla LivingEntity.spawnItemParticles amount
};
enum class Hand {None,Main,Off};
struct HandPose {
    // World-space origin of the submitted item transform, before pixel offset.
    Vec origin{};
    debris::Rotation rotation{};
    Vec scale{1,1,1};
};
struct Broken {
    Hand hand=Hand::None;
    bool localPlayer=false,firstPerson=false;
    unsigned width{},height{};
    std::span<uint8_t const> alpha; // frame zero, row major
    HandPose transform{};
};
struct Fragment {
    ragdoll::Seed seed{};
    float u{},v{},lifetime{},remaining{};
    static constexpr unsigned group=16,mask=19; // Java filter metadata
};

// The original bite callback is gated by hasConsumeParticles. The completion
// call is separate from the ordinary use tick and the stack-break callback.
inline unsigned useCount(int total,int remaining,bool hasParticles=true) {
    if(!hasParticles || total<=0 || remaining<=0 || remaining>total) return 0;
    return total-remaining>int(float(total)*.21875f) && remaining%4==0?5u:0u;
}
inline unsigned completionCount(bool hasParticles=true) {return hasParticles?16u:0u;}
inline constexpr unsigned breakCount=5;

namespace detail {
struct View {
    // 26.4 Vec3.xRot then yRot uses Mth's rounded 16-bit sine-table index.
    double cx,sx,cy,sy;
    static float trig(float a,bool cosine) {
        constexpr double units=10430.378350470453;
        double const raw=std::abs(double(a))*units+(cosine?16384.:0.);
        auto const i=uint64_t(raw+.5)&65535u;
        float const v=float(std::sin(double(i)/units));
        return !cosine && a<0.f?-v:v;
    }
    explicit View(Bite const& b) {
        float const x=-b.pitchDegrees*.017453292f,y=-b.yawDegrees*.017453292f;
        cx=trig(x,true);sx=trig(x,false);cy=trig(y,true);sy=trig(y,false);
    }
    Vec rotate(Vec p) const {
        auto const z=p.z*cx-p.y*sx;
        return {p.x*cy+z*sy,p.y*cx+p.z*sx,z*cy-p.x*sy};
    }
};
template<class UnitFloat,size_t N> bool sample(UnitFloat& unit,std::array<float,N>& out) {
    for(auto& f:out) {
        f=float(unit());
        if(!(f>=0.f && f<1.f)) return false;
    }
    return true;
}
} // namespace detail

class Burst {
    static constexpr size_t page=ragdoll::partCap;
    std::vector<Fragment> particles_;
    std::vector<ragdoll::Dynamics> states;
    policy::Animation animation{};
    uint32_t texture{};

    bool append(Fragment fragment,Atlas const& atlas,Settings const& cfg,float duration,float u,float v) {
        fragment.u=atlas.u0+(atlas.u1-atlas.u0)*u;
        fragment.v=atlas.v0+(atlas.v1-atlas.v0)*v;
        fragment.lifetime=fragment.remaining=float(std::max(double(cfg.animation.speed),
            cfg.lifetime+double(duration)*cfg.variance));
        if(!std::isfinite(fragment.remaining) || particles_.size()>=cfg.budget) return false;
        particles_.push_back(fragment);
        return true;
    }
    template<class UnitFloat> bool finish(Atlas const& atlas,Settings const& cfg,UnitFloat& unit,bool broken) {
        if(particles_.empty()) return false;
        texture=atlas.texture;
        animation=cfg.animation;
        states.reserve((particles_.size()+page-1)/page);
        for(size_t offset=0;offset<particles_.size();offset+=page) {
            auto const count=std::min(page,particles_.size()-offset);
            std::vector<ragdoll::Seed> seeds;
            ragdoll::Rig rig;
            seeds.reserve(count);
            rig.bodies.reserve(count);
            for(size_t j=0;j<count;++j) {
                auto& seed=particles_[offset+j].seed;
                std::array<float,3> u;
                if(broken) {
                    if(!detail::sample(unit,u)) return false;
                    seed.velocity={(u[0]-.5f)*2.f,(u[1]-.5f)*2.f*1.6f,(u[2]-.5f)*2.f};
                }
                if(!detail::sample(unit,u)) return false;
                seed.angular={u[0]*4.f,u[1]*4.f,u[2]*4.f};
                rig.bodies.push_back(j);
                seeds.push_back(seed);
            }
            rig.roots=rig.bodies;
            if(!states.emplace_back().initialize(rig,seeds)) return false;
        }
        return true;
    }
public:
    template<class UnitFloat> bool eat(Bite const& b,Atlas const& atlas,UnitFloat&& unit,Settings cfg={}) {
        if(!cfg.valid() || !cfg.eating || !atlas.valid() || !b.sourceCount || b.sourceCount>cfg.budget/2 ||
           !b.eye.valid() || !b.camera.valid() || (b.eye-b.camera).sq()>=cfg.range*cfg.range ||
           !(std::abs(b.pitchDegrees)<=1.e6f && std::abs(b.yawDegrees)<=1.e6f)) return false;
        Burst next;
        next.particles_.reserve(2*b.sourceCount);
        detail::View view(b);
        for(unsigned i=0;i<b.sourceCount*2;++i) {
            std::array<float,8> u;
            if(!detail::sample(unit,u)) return false;
            auto velocity=view.rotate({(u[0]-.5)*.1,u[1]*.1+.1,0.})*15.;
            auto point=view.rotate({(u[3]-.5)*.3,-double(u[2])*.6-.3,.6});
            float const size=u[4]*.06f+.04f;
            Fragment p;
            p.seed={b.eye+point,{size,size,size},{float(velocity.x),float(velocity.y)*1.3f+1.f,float(velocity.z)}};
            if(!next.append(p,atlas,cfg,u[5],u[6]*3.f/4.f,u[7]*3.f/4.f)) return false;
        }
        if(!next.finish(atlas,cfg,unit,false)) return false;
        *this=std::move(next);
        return true;
    }
    template<class UnitFloat> bool shatter(Broken const& b,Atlas const& atlas,UnitFloat&& unit,Settings cfg={}) {
        if(!cfg.valid() || !cfg.itemBreak || !atlas.valid() || !b.firstPerson || !b.localPlayer ||
           (b.hand!=Hand::Main && b.hand!=Hand::Off) || !b.width || !b.height || b.width>32 || b.height>32 ||
           b.alpha.size()!=b.width*b.height) return false;
        auto const& t=b.transform;
        auto const q=t.rotation;
        if(!t.origin.valid() || !t.scale.valid() || !(std::abs(q.v.sq()+q.w*q.w-1.)<1.e-5)) return false;
        auto const count=size_t(std::count_if(b.alpha.begin(),b.alpha.end(),[](auto a){return a!=0;}));
        if(!count || count>cfg.budget) return false;
        Burst next;
        next.particles_.reserve(count);
        float const dx=1.f/float(b.width),dy=1.f/float(b.height);
        float const edge=dx*.6666666f,depth=(.041666664f/edge)*edge;
        Vec const size{std::abs(t.scale.x)*edge,std::abs(t.scale.y)*edge,std::abs(t.scale.z)*depth};
        for(unsigned x=0;x<b.width;++x) for(unsigned y=0;y<b.height;++y) {
            if(!b.alpha[y*b.width+x]) continue;
            float const u=float(x)/float(b.width)+dx*.5f,v=float(y)/float(b.height)+dy*.5f;
            Fragment p;
            p.seed.position=t.origin+q.apply(t.scale.times({u,1.f-v,.5}));
            p.seed.size=size;
            p.seed.rotation=q;
            float const duration=float(unit());
            if(!(duration>=0 && duration<1) || !next.append(p,atlas,cfg,duration,u,v)) return false;
        }
        if(!next.finish(atlas,cfg,unit,true)) return false;
        *this=std::move(next);
        return true;
    }
    std::span<Fragment const> particles() const {return particles_;}
    bool expired() const {
        return std::none_of(particles_.begin(),particles_.end(),[](auto const& p){return p.remaining>0.f;});
    }
    template<class Scene>
    ragdoll::StepStats advance(double seconds,Scene& scene,debris::Dimension const& dim={}) {
        ragdoll::StepStats result;
        if(expired()) return result;
        for(auto& state:states) {
            auto const r=state.advance(seconds,scene,dim,true);
            result.contacts+=r.contacts;
            result.invalid+=r.invalid;result.unavailable+=r.unavailable;result.overflow+=r.overflow;
            if(r.invalid || r.unavailable || r.overflow) {
                // A later page can fail after a previous page advanced. Retire
                // the whole effect rather than display a partly updated burst.
                states.clear();particles_.clear();
                return result;
            }
            result.steps=r.steps;
        }
        for(unsigned step=0;step<result.steps;++step)
            for(auto& p:particles_) if(p.remaining>0.f) p.remaining=policy::tick(p.remaining,ragdoll::dynamics::dt);
        return result;
    }
    // Each face samples one atlas location. Supply identical UVs for all
    // corners of the native quad (ABC, ACD), including after rotation.
    template<class Emit> bool draw(double alpha,Emit&& emit) const {
        if(!std::isfinite(alpha)) return false;
        for(size_t i=0;i<particles_.size();++i) {
            auto const& p=particles_[i];
            if(p.remaining<=0.f) continue;
            auto const pose=states[i/page].pose(i%page,alpha);
            if(!pose) return false;
            auto const fade=policy::appearance(p.remaining,animation);
            if(fade.scale<=1.e-7f || fade.alpha<=0.f) continue;
            auto const half=p.seed.size*(.5*fade.scale);
            Vec axis[3];
            for(int k=0;k<3;++k) axis[k]=pose->rotation.apply(ragdoll::dynamics::xyz[k]);
            for(int k=0;k<3;++k) for(double sign:{-1.,1.}) {
                int const h=(k+1)%3,v=(k+2)%3;
                auto const n=axis[k]*sign,mid=pose->position+n*half[k];
                auto const right=axis[h]*half[h],up=axis[v]*(sign*half[v]);
                auto vertex=[&](Vec xyz){return mesh::Vertex{xyz,n,p.u,p.v};};
                auto const a=vertex(mid-right+up),b=vertex(mid+right+up);
                auto const c=vertex(mid+right-up),d=vertex(mid-right-up);
                emit(mesh::Triangle{i,0,texture,{a,b,c}},Vec{1,1,1},fade.alpha);
                emit(mesh::Triangle{i,0,texture,{a,c,d}},Vec{1,1,1},fade.alpha);
            }
        }
        return true;
    }
};
} // namespace physics_pro::item_fragments
