// Directional liquid response. A brute-force, double precision reference
// written from the v190b pbf_*.comp order predicts every droplet one step
// ahead. Later sections measure what each setting does along all six outlets.
#include "LiquidSolver.h"
#include "client/LiquidClient.h"
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>

using namespace physics_pro::liquid;
using World=std::function<Voxel(BlockKey)>;

static int failures=0;
#define CHECK(x) do {if(!(x)) {if(++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
static constexpr char const* names[]{"east","west","up","down","south","north"};
static constexpr int axes[6][3]{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
static auto ignore=[](Contact,physics_pro::Vector){};

namespace java {
struct D3 {
    double v[3]{};
    double& operator[](int i) {return v[i];}
    double operator[](int i) const {return v[i];}
};
static D3 operator+(D3 a,D3 b) {return {{a[0]+b[0],a[1]+b[1],a[2]+b[2]}};}
static D3 operator-(D3 a,D3 b) {return {{a[0]-b[0],a[1]-b[1],a[2]-b[2]}};}
static D3 operator*(D3 a,double s) {return {{a[0]*s,a[1]*s,a[2]*s}};}
static double dot(D3 a,D3 b) {return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static D3 cap(D3 a,double most) {double const n=std::sqrt(dot(a,a));return n>most?a*(most/n):a;}
using Cell=std::array<int,3>;
static Cell floorCell(D3 p,double size=1) {
    return {int(std::floor(p[0]/size)),int(std::floor(p[1]/size)),int(std::floor(p[2]/size))};
}

struct Settings {double size,viscosity,friction,shrink;D3 gravity;};
struct Drop {D3 at,before,speed;double life;};
struct Block {D3 lo,hi;};

struct Scene {
    World const& world;
    BlockKey origin;
    bool solid(Cell c) const {return world({c[0]+origin.x,c[1]+origin.y,c[2]+origin.z})==Voxel::Solid;}
    Block block(Cell c,bool expand) const {
        Block b;
        for(int i=0;i<3;++i) {b.lo[i]=c[i];b.hi[i]=c[i]+1;}
        if(expand) for(int i=0;i<3;++i) for(int side:{-1,1}) {
            auto n=c;
            n[i]+=side;
            if(solid(n)) (side<0?b.lo:b.hi)[i]+=side;
        }
        return b;
    }
};
static D3 closest(D3 p,Block const& b) {
    for(int i=0;i<3;++i) p[i]=std::min(std::max(p[i],b.lo[i]),b.hi[i]);
    return p;
}
static std::pair<int,double> nearestFace(D3 p,Block const& b) {
    double best=1e30;
    std::pair<int,double> face;
    for(int i=0;i<3;++i) for(int side:{-1,1}) {
        double const d=side<0?p[i]-b.lo[i]:b.hi[i]-p[i];
        if(d<best) {best=d;face={i,double(side)};}
    }
    return face;
}
// resolveLocalBox and sweptLocalBoxHit, pbf_integrate.comp 88-197
static D3 push(D3 p,D3 guide,Block const& b,double r) {
    auto const near=closest(p,b),gap=p-near;
    double const d2=dot(gap,gap);
    if(d2>=r*r) {
        auto const way=p-guide;
        double in=0,out=1;
        int hit=-1;
        for(int i=0;i<3;++i) {
            double const lo=b.lo[i]-r,hi=b.hi[i]+r;
            if(std::abs(way[i])<1e-8) {
                if(guide[i]<lo || guide[i]>hi) return p;
                continue;
            }
            double a=(lo-guide[i])/way[i],c=(hi-guide[i])/way[i];
            if(a>c) std::swap(a,c);
            if(a>in) {in=a;hit=i;}
            out=std::min(out,c);
            if(in>out) return p;
        }
        if(hit<0) return p;
        double const n=way[hit]>0?-1:1;
        double const contact=guide[hit]+way[hit]*std::max(in-1e-4,0.);
        if((p[hit]-contact)*n<0) p[hit]=contact;
        p[hit]+=n*1e-4;
        return p;
    }
    if(d2>1e-12) return near+gap*(r/std::sqrt(d2));
    for(int i=0;i<3;++i) {
        if(guide[i]<=b.lo[i]-r) {p[i]=b.lo[i]-r;return p;}
        if(guide[i]>=b.hi[i]+r) {p[i]=b.hi[i]+r;return p;}
    }
    auto const [axis,side]=nearestFace(p,b);
    p[axis]=side<0?b.lo[axis]-r:b.hi[axis]+r;
    return p;
}
// Zero for the plain reference. Otherwise every contact result is moved by
// about one float rounding step, as storing it in single precision would.
static uint32_t rounding=0;
static D3 stored(D3 p) {
    if(rounding) for(int i=0;i<3;++i) p[i]+=(unitFloat(mixBits(++rounding))-.5)*1e-6;
    return p;
}
static D3 collide(Scene const& s,D3 p,D3 guide,double r,bool expand) {
    D3 lo,hi;
    for(int i=0;i<3;++i) {lo[i]=std::min(p[i],guide[i])-r;hi[i]=std::max(p[i],guide[i])+r;}
    auto const a=floorCell(lo);
    auto b=floorCell(hi);
    for(int i=0;i<3;++i) b[i]=std::min(b[i],a[i]+2);
    for(int z=a[2];z<=b[2];++z) for(int y=a[1];y<=b[1];++y) for(int x=a[0];x<=b[0];++x)
        if(s.solid({x,y,z})) p=stored(push(p,guide,s.block({x,y,z},expand),r));
    return p;
}

static void step(std::vector<Drop>& drops,Settings const& c,Scene const& scene) {
    constexpr double dt=.025,pi=std::numbers::pi;
    double const size=std::clamp(c.size,.025,.25),shrink=std::max(c.shrink,.05);
    auto radius=[&](Drop const& d) {return .72*size*std::clamp(d.life/shrink,0.,1.);};
    for(auto& d:drops) {
        d.life-=dt;
        d.before=d.at;
        if(d.life<=0) continue;
        d.speed=d.speed+c.gravity*dt;
        d.at=collide(scene,d.at+d.speed*dt,d.before,radius(d),true);
    }
    std::erase_if(drops,[](Drop const& d){return d.life<=0;});
    double const h=size*2.689655,mass=1000*std::pow(size*1.4137931,3),scale=std::pow(size/.145,2);
    auto poly=[&](double r2) {return r2<h*h?315/(64*pi*std::pow(h,9))*std::pow(h*h-r2,3):0;};
    auto slope=[&](D3 r,double r2) {
        if(r2<=1e-12 || r2>=h*h) return D3{};
        double const len=std::sqrt(r2);
        return r*(-45/(pi*std::pow(h,6))*(h-len)*(h-len)/len);
    };
    // The grid is built once, so the second pass keeps the first membership.
    std::vector<Cell> member;
    for(auto const& d:drops) member.push_back(floorCell(d.at,h));
    for(int pass=0;pass<2;++pass) {
        std::vector<std::vector<int>> near(drops.size());
        std::vector<double> lambda(drops.size());
        for(size_t i=0;i<drops.size();++i) {
            auto const p=drops[i].at;
            auto const home=floorCell(p,h);
            double density=mass*poly(0),squares=0;
            D3 sum;
            for(size_t j=0;j<drops.size();++j) {
                if(i==j) continue;
                bool visible=true;
                Block area;
                for(int k=0;k<3;++k) {
                    visible=visible && std::abs(member[j][k]-home[k])<=1;
                    area.lo[k]=member[j][k]*h;area.hi[k]=area.lo[k]+h;
                }
                if(!visible) continue;
                auto const edge=p-closest(p,area),r=p-drops[j].at;
                double const r2=dot(r,r);
                if(dot(edge,edge)>=h*h || r2>=h*h) continue;
                near[i].push_back(int(j));
                density+=mass*poly(r2);
                auto const g=slope(r,r2)*(mass/1000);
                squares+=dot(g,g);
                sum=sum+g;
            }
            CHECK(near[i].size()<192);
            lambda[i]=std::clamp((1-density/1000)/(squares+dot(sum,sum)+120/scale),-.1*scale,.1*scale);
        }
        std::vector<D3> move(drops.size());
        for(size_t i=0;i<drops.size();++i) {
            for(int j:near[i]) {
                auto const r=drops[i].at-drops[j].at;
                double const r2=dot(r,r),ratio=poly(r2)/poly(.09*h*h);
                move[i]=move[i]+slope(r,r2)*(lambda[i]+lambda[j]-.0025*scale*std::pow(ratio,4));
            }
            move[i]=cap(move[i]*(mass/1000),.12*h);
        }
        for(size_t i=0;i<drops.size();++i)
            drops[i].at=collide(scene,drops[i].at+move[i],drops[i].at,radius(drops[i]),false);
    }
    double const blend=std::clamp(c.viscosity,0.,.35);
    double const damping=std::clamp(.9985-std::max(c.viscosity,0.)*.012,.9,.9999);
    double const tangent=std::clamp(.6-std::clamp(c.friction,0.,1.),0.,1.);
    for(auto& d:drops) {
        double const reach=radius(d)+1.2413794*size;
        std::vector<D3> normals;
        D3 const band{{reach,reach,reach}};
        auto const a=floorCell(d.at-band);
        auto b=floorCell(d.at+band);
        for(int i=0;i<3;++i) b[i]=std::min(b[i],a[i]+1);
        for(int z=a[2];z<=b[2];++z) for(int y=a[1];y<=b[1];++y) for(int x=a[0];x<=b[0];++x) {
            if(!scene.solid({x,y,z})) continue;
            auto const box=scene.block({x,y,z},true);
            auto n=d.at-closest(d.at,box);
            double const d2=dot(n,n);
            if(d2>reach*reach) continue;
            if(d2>1e-12) n=n*(1/std::sqrt(d2));
            else {auto const [axis,side]=nearestFace(d.at,box);n={};n[axis]=side;}
            if(normals.size()<8 && std::none_of(normals.begin(),normals.end(),[&](D3 q){return dot(q,n)>.999;}))
                normals.push_back(n);
        }
        auto change=cap((d.at-d.before)*(1/dt)-d.speed,2.4);
        for(auto const& n:normals) {
            auto const part=n*dot(change,n);
            change=part+(change-part)*tangent;
        }
        d.speed=(d.speed+change*(1-blend))*damping;
        for(auto const& n:normals) {
            double const s=dot(d.speed,n);
            d.speed=d.speed+n*(std::clamp(s,0.,2.)-s);
        }
        d.speed=cap(d.speed,24);
    }
}
}

// Single precision reference in the operation order of pbf_integrate.comp and
// pbf_apply.comp. Every contact is resolved relative to the middle of its box,
// and the voxel grid may lie anywhere in the simulation's own frame. Both
// decide on which side of a cell boundary a resting droplet is rounded.
namespace glsl {
struct Drop {V at,before,speed;float life;};
struct Hit {float time;int axis;float side;};
static float inverseRoot(float x) {return 1.f/std::sqrt(x);}

static std::optional<Hit> swept(V start,V end,V lo,V hi,float r) {
    V const way=end-start;
    float in=0,out=1;
    Hit hit{0,-1,0};
    for(int i=0;i<3;++i) {
        float const least=lo[i]-r,most=hi[i]+r;
        if(std::abs(way[i])<1e-8f) {
            if(start[i]<least || start[i]>most) return {};
            continue;
        }
        float const inverse=1.f/way[i];
        float first=(least-start[i])*inverse,second=(most-start[i])*inverse;
        if(first>second) std::swap(first,second);
        if(first>in) {in=first;hit={first,i,way[i]>0?-1.f:1.f};}
        out=std::min(out,second);
        if(in>out) return {};
    }
    if(hit.axis<0) return {};
    return hit;
}
static V local(V p,V guide,V half,float r) {
    V const lo=half*-1.f,hi=half;
    V near=p;
    for(int i=0;i<3;++i) near[i]=std::min(std::max(p[i],lo[i]),hi[i]);
    V const gap=p-near;
    float const d2=gap.dot(gap);
    if(d2>=r*r) {
        auto const hit=swept(guide,p,lo,hi,r);
        if(!hit) return p;
        V n;n[hit->axis]=hit->side;
        V const contact=guide+(p-guide)*std::max(hit->time-1e-4f,0.f);
        V rest=p-contact;
        float const into=rest.dot(n);
        if(into<0) rest=rest-n*into;
        return contact+rest+n*1e-4f;
    }
    if(d2>1e-12f) return near+gap*(r*inverseRoot(d2));
    for(int i=0;i<3;++i) {
        if(guide[i]<=lo[i]-r) {p[i]=lo[i]-r;return p;}
        if(guide[i]>=hi[i]+r) {p[i]=hi[i]+r;return p;}
    }
    int axis=0;float side=-1,best=p.x-lo.x;
    for(int i=0;i<3;++i) for(float s:{-1.f,1.f}) {
        float const d=s<0?p[i]-lo[i]:hi[i]-p[i];
        if(d<best) {best=d;axis=i;side=s;}
    }
    p[axis]=side<0?lo[axis]-r:hi[axis]+r;
    return p;
}
static V sphereBox(V p,V guide,V lo,V hi,float r) {
    V const middle=(lo+hi)*.5f;
    return middle+local(p-middle,guide-middle,(hi-lo)*.5f,r);
}
// `grid` is uVoxelOrigin, the place of cell 0 in the frame of the positions.
template<class Solid>
V voxels(V p,V guide,float r,bool expand,V grid,Solid const& solid) {
    int low[3],high[3];
    for(int i=0;i<3;++i) {
        low[i]=int(std::floor(std::min(p[i],guide[i])-r-grid[i]));
        high[i]=std::min(low[i]+2,int(std::floor(std::max(p[i],guide[i])+r-grid[i])));
    }
    for(int z=low[2];z<=high[2];++z) for(int y=low[1];y<=high[1];++y) for(int x=low[0];x<=high[0];++x) {
        BlockKey const k{x,y,z};
        if(!solid(k)) continue;
        V lo=grid+V{float(x),float(y),float(z)},hi=lo+V{1,1,1};
        if(expand) for(int i=0;i<3;++i) {
            if(solid(plus(k,offsets[2*i]))) lo[i]-=1;
            if(solid(plus(k,offsets[2*i+1]))) hi[i]+=1;
        }
        p=sphereBox(p,guide,lo,hi,r);
    }
    return p;
}
template<class Solid>
void step(std::vector<Drop>& drops,Config const& c,V grid,Solid const& solid) {
    constexpr float dt=.025f;
    constexpr double pi=std::numbers::pi;
    float const size=c.radius,h=size*2.689655f,h2=h*h,d3=size*1.4137931f,mass=1000.f*d3*d3*d3;
    float const scale=(size/.145f)*(size/.145f);
    float const polyK=float(315/(64*pi*std::pow(double(h),9))),spikyK=float(-45/(pi*std::pow(double(h),6)));
    auto radius=[&](Drop const& d) {return .72f*size*std::clamp(d.life/c.shrink,0.f,1.f);};
    auto poly=[&](float r2) {float const x=h2-r2;return r2>=h2?0.f:polyK*x*x*x;};
    auto slope=[&](V r,float r2) {
        if(r2<=1e-12f || r2>=h2) return V{};
        float const x=h-std::sqrt(r2);
        return r*(spikyK*x*x*inverseRoot(r2));
    };
    float const inverseQ=1.f/poly(.3f*h*(.3f*h));
    for(auto& d:drops) {
        d.life-=dt;
        if(d.life<=0) continue;
        d.before=d.at;
        d.speed=d.speed+c.gravity*dt;
        d.at=voxels(d.at+d.speed*dt,d.before,radius(d),true,grid,solid);
    }
    std::erase_if(drops,[](Drop const& d){return d.life<=0;});
    auto home=[&](V p) {return cell({p.x/h,p.y/h,p.z/h});};
    std::vector<BlockKey> member;
    for(auto const& d:drops) member.push_back(home(d.at));
    std::vector<std::vector<int>> near(drops.size());
    std::vector<float> lambda(drops.size());
    std::vector<V> move(drops.size());
    for(int pass=0;pass<2;++pass) {
        for(size_t i=0;i<drops.size();++i) {
            auto const p=drops[i].at;
            auto const mine=home(p);
            near[i].clear();
            float density=mass*poly(0),squares=0;
            V sum;
            for(size_t j=0;j<drops.size();++j) {
                auto const& m=member[j];
                if(i==j || std::abs(m.x-mine.x)>1 || std::abs(m.y-mine.y)>1 || std::abs(m.z-mine.z)>1) continue;
                V const r=p-drops[j].at;
                float const r2=r.dot(r);
                if(r2>=h2) continue;
                near[i].push_back(int(j));
                density+=mass*poly(r2);
                V const g=slope(r,r2)*(mass/1000.f);
                squares+=g.dot(g);
                sum=sum+g;
            }
            squares+=sum.dot(sum);
            lambda[i]=std::clamp((1.f-density/1000.f)/(squares+120.f/scale),-.1f*scale,.1f*scale);
        }
        for(size_t i=0;i<drops.size();++i) {
            V all;
            for(int j:near[i]) {
                V const r=drops[i].at-drops[size_t(j)].at;
                float const r2=r.dot(r),ratio=poly(r2)*inverseQ,twice=ratio*ratio;
                all=all+slope(r,r2)*(lambda[i]+lambda[size_t(j)]-.0025f*scale*twice*twice);
            }
            move[i]=(all*(mass/1000.f)).limited(.12f*h);
        }
        for(size_t i=0;i<drops.size();++i)
            drops[i].at=voxels(drops[i].at+move[i],drops[i].at,radius(drops[i]),false,grid,solid);
    }
    float const blend=std::clamp(c.viscosity,0.f,.35f),damping=std::clamp(.9985f-c.viscosity*.012f,.9f,.9999f);
    float const tangent=std::clamp(.6f-c.friction,0.f,1.f);
    for(auto& d:drops) {
        float const reach=radius(d)+1.2413794f*size;
        std::vector<V> normals;
        int low[3],high[3];
        for(int i=0;i<3;++i) {
            low[i]=int(std::floor(d.at[i]-reach-grid[i]));
            high[i]=std::min(low[i]+1,int(std::floor(d.at[i]+reach-grid[i])));
        }
        for(int z=low[2];z<=high[2];++z) for(int y=low[1];y<=high[1];++y) for(int x=low[0];x<=high[0];++x) {
            BlockKey const k{x,y,z};
            if(!solid(k)) continue;
            V lo=grid+V{float(x),float(y),float(z)},hi=lo+V{1,1,1},n,at=d.at;
            for(int i=0;i<3;++i) {
                if(solid(plus(k,offsets[2*i]))) lo[i]-=1;
                if(solid(plus(k,offsets[2*i+1]))) hi[i]+=1;
                at[i]=std::min(std::max(at[i],lo[i]),hi[i]);
            }
            n=d.at-at;
            float const d2=n.dot(n);
            if(d2>reach*reach) continue;
            if(d2>1e-12f) n=n*inverseRoot(d2);
            else {
                float best=1e20f;
                for(int i=0;i<3;++i) for(float s:{-1.f,1.f}) {
                    float const e=s<0?d.at[i]-lo[i]:hi[i]-d.at[i];
                    if(e<best) {best=e;n={};n[i]=s;}
                }
            }
            if(normals.size()<8 && std::none_of(normals.begin(),normals.end(),[&](V q){return q.dot(n)>.999f;}))
                normals.push_back(n);
        }
        V change=((d.at-d.before)*(1.f/dt)-d.speed).limited(2.4f);
        for(V n:normals) {V const part=n*change.dot(n);change=part+(change-part)*tangent;}
        V speed=(d.speed+change*(1.f-blend))*damping;
        for(V n:normals) {float const s=speed.dot(n);speed=speed+n*(std::clamp(s,0.f,2.f)-s);}
        d.speed=speed.limited(24.f);
    }
}
}

static java::D3 wide(V v) {return {{v.x,v.y,v.z}};}
static V along(int outlet,float amount) {
    auto const& a=axes[outlet];
    return {a[0]*amount,a[1]*amount,a[2]*amount};
}
static int forward(int outlet,BlockKey k) {return k.x*axes[outlet][0]+k.y*axes[outlet][1]+k.z*axes[outlet][2];}
static int sideways(int outlet,BlockKey k) {return outlet<2?k.y:k.x;}

static bool apart(java::Drop const& a,java::Drop const& b) {
    auto const m=a.at-b.at,v=a.speed-b.speed;
    return java::dot(m,m)>2.5e-4*2.5e-4 || java::dot(v,v)>5e-3*5e-3;
}
// Contacts end exactly on a surface, so the last float bit can pick another
// branch there. A difference is only a tie when the reference itself changes
// its answer for the same droplet once contacts carry float sized rounding.
// Some do so in only 2% of the trials, so a few dozen can miss them. The port
// must also agree with the single precision reference, see parity().
static bool tie(std::vector<java::Drop> const& start,java::Settings const& c,java::Scene const& scene,
                java::Drop const& want,size_t index) {
    for(unsigned trial=1;trial<=512;++trial) {
        auto moved=start;
        java::rounding=trial*1000003u;
        for(auto& d:moved) d.at=java::stored(d.at);
        java::step(moved,c,scene);
        java::rounding=0;
        if(index<moved.size() && apart(moved[index],want)) return true;
    }
    return false;
}
static void parity() {
    size_t compared=0,off=0,touching=0,ties=0;
    double worstMove=0,worstSpeed=0;
    struct Setup {float size,viscosity,friction,shrink;};
    for(int outlet=0;outlet<6;++outlet) {
        // The spawn cell is the scenes' own origin, away from the world's.
        BlockKey const base{2,-7,5};
        BlockKey const source{base.x+axes[outlet][0],base.y+axes[outlet][1],base.z+axes[outlet][2]};
        World const scenes[]{
            [](BlockKey){return Voxel::Empty;},
            [=](BlockKey k){return forward(outlet,k)>=2?Voxel::Solid:Voxel::Empty;},
            [=](BlockKey k){return forward(outlet,k)>=2 || sideways(outlet,k)>=1?Voxel::Solid:Voxel::Empty;},
            [=](BlockKey k){return forward(outlet,k)==2 && sideways(outlet,k)==0 && k.z*(outlet<4)==0?Voxel::Solid:Voxel::Empty;},
        };
        int which=0;
        for(auto const& scene:scenes) {
            ++which;
            World const world=[&](BlockKey k){return scene({k.x-base.x,k.y-base.y,k.z-base.z});};
            for(Setup const s:{Setup{.075f,.08f,.3f,1},{.02f,0,0,0},{.075f,1,.6f,3},{.16f,.35f,1,.4f}}) {
                Config c;
                c.radius=s.size;c.viscosity=s.viscosity;c.friction=s.friction;c.shrink=s.shrink;
                c.lifetime=.45f;c.variance=.5f;
                // Pull the stream onwards and a little to the side.
                c.gravity=along(outlet,9.81f)+along((outlet+2)%6,2.5f);
                Solver port(c);
                java::Settings const settings{s.size,s.viscosity,s.friction,s.shrink,wide(c.gravity)};
                for(int tick=0;tick<16;++tick) {
                    port.enqueue(batch(source,Outlet(outlet),1,!tick).value());
                    std::vector<java::Drop> want;
                    for(auto const& p:port.data()) want.push_back({wide(p.position),wide(p.previous),wide(p.velocity),p.life});
                    auto const start=want;
                    java::step(want,settings,{world,port.origin()});
                    port.advance(world,ignore);
                    auto const got=port.data();
                    CHECK(got.size()==want.size());
                    std::vector<glsl::Drop> single;
                    auto confirmed=[&](size_t i) {
                        if(single.empty()) {
                            auto narrow=[](java::D3 const& v){return V{float(v[0]),float(v[1]),float(v[2])};};
                            for(auto const& d:start) single.push_back({narrow(d.at),narrow(d.before),narrow(d.speed),float(d.life)});
                            auto const o=port.origin();
                            glsl::step(single,port.settings(),{},[&](BlockKey k){return world(plus(k,o))==Voxel::Solid;});
                        }
                        return i<single.size() && !apart({wide(got[i].position),{},wide(got[i].velocity),0},
                                                        {wide(single[i].at),{},wide(single[i].speed),0});
                    };
                    for(size_t i=0;i<std::min(got.size(),want.size());++i) {
                        auto const m=wide(got[i].position)-want[i].at,v=wide(got[i].velocity)-want[i].speed;
                        double const move=std::sqrt(java::dot(m,m)),speed=std::sqrt(java::dot(v,v));
                        if(which>1 && forward(outlet,cell(got[i].position))==1) ++touching;
                        ++compared;
                        if(apart({wide(got[i].position),{},wide(got[i].velocity),0},want[i])) {
                            if(ties<1000 && off<50 && confirmed(i) && tie(start,settings,{world,port.origin()},want[i],i)) {++ties;continue;}
                            ++off;
                        }
                        worstMove=std::max(worstMove,move);worstSpeed=std::max(worstSpeed,speed);
                    }
                }
            }
        }
    }
    std::printf("v190b parity: %zu droplet steps, %zu mismatches, %zu rounding ties the float reference confirms, worst other %.2g blocks and %.2g blocks/s\n",
                compared,off,ties,worstMove,worstSpeed);
    CHECK(compared>50000 && touching>5000);
    CHECK(off==0 && ties*200<compared);
}

// pbf_emit.comp 49-65, for every outlet.
static void launches() {
    for(int outlet=0;outlet<6;++outlet) for(float life:{6.f,.1f}) {
        Config c;
        c.lifetime=life;c.variance=life>1?3.f:0.f;
        Solver s(c);
        s.enqueue({{4,-9,2},Outlet(outlet),2000});
        double square=0,slow=9,fast=0,shortest=99,longest=0;
        java::D3 mean;
        for(auto const& p:s.data()) {
            auto const w=s.world(p.position);
            java::D3 const at{{w.x-4.5,w.y+8.5,w.z-2.5}},v=wide(p.velocity);
            java::D3 const d{{double(axes[outlet][0]),double(axes[outlet][1]),double(axes[outlet][2])}};
            double const ahead=java::dot(at,d),speed=java::dot(v,d);
            auto const side=at-d*ahead,drift=v-d*speed-side*.12;
            CHECK(std::abs(ahead-(.5+1.1*.72*.075))<1e-5);
            CHECK(java::dot(side,side)<=.4*.4+1e-6 && java::dot(drift,drift)<1e-10);
            square+=java::dot(side,side);mean=mean+side;
            slow=std::min(slow,speed);fast=std::max(fast,speed);
            shortest=std::min(shortest,double(p.life));longest=std::max(longest,double(p.life));
        }
        CHECK(s.data().size()==2000);
        CHECK(std::abs(square/2000-.08)<.005 && java::dot(mean,mean)<std::pow(2000*.02,2));
        CHECK(slow>=3.2*.92-1e-5 && slow<2.96 && fast<=3.2*1.08+1e-5 && fast>3.44);
        // The shortest allowed life is the shrink time and two steps.
        if(life>1) CHECK(shortest>=6 && shortest<6.02 && longest<=9 && longest>8.98);
        else CHECK(std::abs(shortest-1.05)<1e-5 && std::abs(longest-1.05)<1e-5);
    }
}

// The same stream turned six ways must behave the same.
static void directions() {
    std::printf("\noutlet   reach  drift  spread  plane spread  plane speed\n");
    double low[5],high[5];
    std::fill_n(low,5,1e9);std::fill_n(high,5,-1e9);
    for(int outlet=0;outlet<6;++outlet) {
        double row[5]{};
        for(bool wall:{false,true}) {
            Config c;
            c.gravity=wall?along(outlet,9.81f):V{};
            Solver s(c);
            World const world=[=](BlockKey k){return wall && forward(outlet,k)>=2?Voxel::Solid:Voxel::Empty;};
            for(int i=0;i<40;++i) {
                s.enqueue({{},Outlet(outlet),52});
                s.advance(world,ignore);
            }
            double ahead=0,side=0,speed=0;
            V mean{};
            for(auto const& p:s.data()) {
                auto const q=p.position-V{.5f,.5f,.5f};
                float const f=q.dot(along(outlet,1));
                auto const t=q-along(outlet,f);
                ahead=std::max(ahead,double(f));
                side+=t.square();
                mean=mean+t;
                speed+=std::sqrt((p.velocity-along(outlet,p.velocity.dot(along(outlet,1)))).square());
            }
            double const n=double(s.data().size());
            CHECK(n==40*52);
            if(!wall) {row[0]=ahead;row[1]=std::sqrt(mean.square())/n;row[2]=std::sqrt(side/n);}
            else {row[3]=std::sqrt(side/n);row[4]=speed/n;}
        }
        std::printf("%-6s  %6.3f  %5.3f  %6.3f  %12.3f  %11.3f\n",names[outlet],row[0],row[1],row[2],row[3],row[4]);
        for(int i=0;i<5;++i) {low[i]=std::min(low[i],row[i]);high[i]=std::max(high[i],row[i]);}
    }
    for(int i:{0,2,3,4}) CHECK(high[i]-low[i]<.05*high[i]);
    CHECK(high[1]<.05);
}

// One droplet: exact settings response along each axis.
static void single() {
    for(int outlet=0;outlet<6;++outlet) {
        World const air=[](BlockKey){return Voxel::Empty;};
        World const wall=[=](BlockKey k){return forward(outlet,k)>=2?Voxel::Solid:Voxel::Empty;};
        for(float viscosity:{0.f,.08f,.35f,1.f}) {
            Config c;
            c.gravity={};c.viscosity=viscosity;
            Solver s(c);
            s.enqueue({{},Outlet(outlet),1});
            auto const start=s.data()[0].velocity;
            for(int i=0;i<40;++i) s.advance(air,ignore);
            double const want=std::pow(.9985-.012*viscosity,40);
            auto const end=s.data()[0].velocity;
            CHECK((end-start*float(want)).square()<1e-6);
        }
        // Resting distance follows size, then shrink time.
        for(float size:{.02f,.025f,.075f,.25f}) {
            Config c;
            c.radius=size;c.gravity=along(outlet,9.81f);c.lifetime=3;c.variance=0;c.shrink=1;
            Solver s(c);
            s.enqueue({{},Outlet(outlet),1});
            for(int i=0;i<119;++i) {
                s.advance(wall,ignore);
                if(s.data().empty()) break;
                auto const p=s.world(s.data()[0].position);
                double const face=axes[outlet][0]+axes[outlet][1]+axes[outlet][2]>0?2:-1;
                double const gap=std::abs((axes[outlet][0]?p.x:axes[outlet][1]?p.y:p.z)-face);
                double const life=s.data()[0].life;
                double const want=.72*std::max(size,.025f)*std::min(1.,life);
                if(i>=60) CHECK(gap>=want-1e-4 && gap<want+.02);
                s.positions([&](Instance q){CHECK(std::abs(q.radius-1.62*std::max(size,.025f)*std::min(1.,life))<1e-5);});
            }
            CHECK(s.data().size()==1);
            s.advance(wall,ignore);s.advance(wall,ignore);
            CHECK(s.data().empty());
        }
        // A lone droplet has no pressure correction for friction to act on.
        V slide[2];
        for(int i=0;i<2;++i) {
            Config c;
            c.gravity=along(outlet,9.81f)+along((outlet+2)%6,3);c.friction=float(i);
            Solver s(c);
            s.enqueue({{},Outlet(outlet),1});
            for(int k=0;k<80;++k) s.advance(wall,ignore);
            slide[i]=s.data()[0].position;
        }
        CHECK((slide[0]-slide[1]).square()<1e-8 && std::abs(slide[0].dot(along((outlet+2)%6,1)))>3);
    }
    std::puts("\nSingle droplet damping, resting distance, shrink, expiry and slide checked on six axes");
}

// The same droplet, guide and box must give the same bits as the shader's
// operation order. A last-bit difference on a face selects other cells next.
static void contacts() {
    uint32_t seed=1;
    auto r01=[&]{return unitFloat(seed++);};
    size_t moved=0,off=0,cells=0;
    for(int t=0;t<400000;++t) {
        Box b;
        for(int i=0;i<3;++i) {
            b.lo[i]=std::floor(r01()*32-16);b.hi[i]=b.lo[i]+1;
            if(t%5==0) {b.lo[i]+=.0625f*std::floor(r01()*8);b.hi[i]-=.0625f*std::floor(r01()*8);} // slabs, posts
            else {if(r01()<.3f) b.lo[i]-=1;if(r01()<.3f) b.hi[i]+=1;}
        }
        float const r=t%2?.054f:.02f+.1f*r01();
        V guide,p;
        for(int i=0;i<3;++i) {
            guide[i]=b.lo[i]-.3f+(b.hi[i]-b.lo[i]+.6f)*r01();
            p[i]=guide[i]+(r01()-.5f)*.3f;
        }
        if(t%3==0) { // resting on a face
            int const a=int(r01()*3)%3;
            guide[a]=r01()<.5f?b.lo[a]-r:b.hi[a]+r;
            p[a]=guide[a]+(r01()-.5f)*.05f;
        }
        V const want=glsl::sphereBox(p,guide,b.lo,b.hi,r),got=collision::correct(p,guide,b,r);
        moved+=std::memcmp(&want,&p,sizeof p)!=0;
        off+=std::memcmp(&want,&got,sizeof p)!=0;
        bool other=false;
        for(int i=0;i<3;++i) for(float s:{-r,r}) other=other || std::floor(got[i]+s)!=std::floor(want[i]+s);
        cells+=other;
    }
    std::printf("\nSame-input contacts: %zu resolved, %zu differ from the shader order, %zu select other cells\n",moved,off,cells);
    CHECK(moved>100000 && off==0 && cells==0);
}

// Free pours beside each wall. Two streams that differ by one rounding step
// soon part, so single jumps cannot be compared, only their rate over many
// pours. The source is the grid origin, as in the game.
static void walls() {
    constexpr int runs=16;
    constexpr char const* label[]{"floor only","wall east","wall west","wall south","wall north"};
    std::printf("\n%d pours beside a wall     port jumps each   float reference   standard error\n",runs);
    for(int wall=0;wall<5;++wall) {
        auto solid=[=](BlockKey k) {
            int const side=wall<3?k.x:k.z;
            return k.y<=-2 || (wall && (wall%2?side>=1:side<=-1));
        };
        World const world=[=](BlockKey k){return solid(k)?Voxel::Solid:Voxel::Empty;};
        double sum[2]{},squares[2]{};
        size_t compared=0,off=0;
        for(int run=0;run<runs;++run) {
            Config c;
            c.capacity=20000;
            Solver port(c);
            port.enqueue({{},Outlet::Down,1});
            // Distant droplets only advance the random sequence.
            port.enqueue({{wall==2?40:-40,3,wall==4?40:-40},Outlet::Up,uint32_t(1+run*3)});
            std::vector<glsl::Drop> reference;
            int jumps[2]{};
            for(int i=0;i<60;++i) {
                auto const old=i?port.data().size():0;
                port.enqueue({{},Outlet::Down,13});
                for(auto const& p:port.data().subspan(old)) reference.push_back({p.position,p.previous,p.velocity,p.life});
                for(auto const& p:port.data()) {
                    float const r=.72f*c.radius;
                    V const next=p.position+(p.velocity+c.gravity*.025f)*.025f;
                    V moving=next,pushed=next;
                    collision::process<collision::Stage::Integrate>(moving,p.position,r,{},world);
                    collision::process<collision::Stage::Apply>(pushed,p.position,r,{},world);
                    V const a=glsl::voxels(next,p.position,r,true,{},solid),b=glsl::voxels(next,p.position,r,false,{},solid);
                    compared+=std::memcmp(&a,&next,sizeof a)!=0;
                    off+=std::memcmp(&a,&moving,sizeof a)!=0 || std::memcmp(&b,&pushed,sizeof b)!=0;
                }
                port.advance(world,ignore);
                glsl::step(reference,c,{},solid);
                for(auto const& p:port.data()) jumps[0]+=(p.position-p.previous).square()>=.36f;
                for(auto const& p:reference) jumps[1]+=(p.at-p.before).square()>=.36f;
            }
            for(int k=0;k<2;++k) {sum[k]+=jumps[k];squares[k]+=double(jumps[k])*jumps[k];}
        }
        double mean[2],error=0;
        for(int k=0;k<2;++k) {
            mean[k]=sum[k]/runs;
            error+=std::max(0.,squares[k]/runs-mean[k]*mean[k])/(runs-1);
        }
        error=std::sqrt(error);
        std::printf("%-26s %15.2f  %16.2f  %15.2f   %zu contacts, %zu differ\n",label[wall],mean[0],mean[1],error,compared,off);
        CHECK(compared>50000 && off==0);
        CHECK(std::abs(mean[0]-mean[1])<=4*error);
        // Only faces on the low side round into the neighbouring cell.
        CHECK(wall%2?mean[0]>0 && mean[1]>0:mean[0]==0 && mean[1]==0);
    }
}

// expandSolidVoxelBox grows an inner corner's diagonal block over the open
// cell beside it (pbf_integrate.comp 241-260). A droplet touching both
// surfaces is then inside that box and leaves it a whole block away. No
// droplet can travel .6 blocks in a step, so anything above that is a jump.
static void corners() {
    struct Count {int jumps{},up{},off{};};
    auto note=[](Count& c,java::D3 way,int wall) {
        if(java::dot(way,way)<.36) return;
        ++c.jumps;
        c.up+=way[1]>.5;
        if(wall) c.off+=way[wall<3?0:2]*(wall%2?1:-1)<-.5;
    };
    std::printf("\nPour beside a wall, 1.5 s     steps  port jumps (up, off the wall)  double jumps (up, off the wall)\n");
    for(int wall=0;wall<5;++wall) {
        World const world=[=](BlockKey k) {
            int const side=wall<3?k.x:k.z;
            return k.y<=-2 || (wall && (wall%2?side>=1:side<=-1))?Voxel::Solid:Voxel::Empty;
        };
        Config c;
        c.capacity=20000;
        Solver port(c);
        java::Settings const settings{c.radius,c.viscosity,c.friction,c.shrink,wide(c.gravity)};
        std::vector<java::Drop> reference;
        Count a,b;
        size_t steps=0;
        for(int i=0;i<60;++i) {
            auto const old=port.data().size();
            port.enqueue({{},Outlet::Down,13});
            for(auto const& p:port.data().subspan(old))
                reference.push_back({wide(p.position),wide(p.previous),wide(p.velocity),p.life});
            port.advance(world,ignore);
            java::step(reference,settings,{world,port.origin()});
            for(auto const& p:port.data()) note(a,wide(p.position)-wide(p.previous),wall);
            for(auto const& p:reference) note(b,p.at-p.before,wall);
            steps+=port.data().size();
        }
        constexpr char const* label[]{"floor only","wall east","wall west","wall south","wall north"};
        std::printf("%-26s %6zu  %10d (%d, %d)  %20d (%d, %d)\n",label[wall],steps,a.jumps,a.up,a.off,b.jumps,b.up,b.off);
        // The double precision stream cannot show which faces round outwards.
        // walls() compares the port with a single precision reference instead.
        CHECK(wall?b.jumps>0:b.jumps==0);
        CHECK(wall%2?a.jumps>0:a.jumps==0);
    }
}

struct Spread {double rms,speed;};
static Spread pour(float viscosity,float friction,float size) {
    Config c;
    c.viscosity=viscosity;c.friction=friction;c.radius=size;
    Solver s(c);
    World const world=[](BlockKey k){return k.y<=-2?Voxel::Solid:Voxel::Empty;};
    for(int i=0;i<56;++i) {
        s.enqueue({{},Outlet::Down,52});
        s.advance(world,ignore);
    }
    Spread out{};
    for(auto const& p:s.data()) {
        out.rms+=std::pow(p.position.x-.5,2)+std::pow(p.position.z-.5,2);
        out.speed+=std::hypot(p.velocity.x,p.velocity.z);
    }
    out.rms=std::sqrt(out.rms/double(s.data().size()));
    out.speed/=double(s.data().size());
    return out;
}
static void settings() {
    std::printf("\nPour on a floor, 1.4 s    RMS spread  mean speed\n");
    auto show=[](char const* name,float value,Spread s) {std::printf("%-12s %5.3f       %8.3f  %9.3f\n",name,value,s.rms,s.speed);return s;};
    std::vector<Spread> v,f,r;
    for(float x:{0.f,.08f,.35f,1.f}) v.push_back(show("viscosity",x,pour(x,.3f,.075f)));
    for(float x:{0.f,.3f,.6f,1.f}) f.push_back(show("friction",x,pour(.08f,x,.075f)));
    for(float x:{.02f,.025f,.075f,.15f}) r.push_back(show("size",x,pour(.08f,.3f,x)));
    CHECK(v[0].rms>v[3].rms && f[0].rms>f[2].rms && r[3].rms>r[2].rms && r[2].rms>r[1].rms);
    // v190b clamps: friction has no effect above 0.6, size none below 0.025.
    CHECK(f[2].rms==f[3].rms && f[2].speed==f[3].speed);
    CHECK(r[0].rms==r[1].rms && r[0].speed==r[1].speed);
}

// One default source, with the native budget and with room for every droplet.
static void budget() {
    std::printf("\nOne source on a floor for 10 s\n  amount  capacity  live  oldest s  expired  recycled  smallest radius  RMS spread  shared ids\n");
    physics_pro::liquid::Settings const defaults;
    auto const base=clientConfig(defaults);
    CHECK(base.capacity==3072 && base.amount==4 && base.lifetime==6 && base.variance==3 && base.shrink==1);
    struct Case {int amount;uint32_t capacity;};
    std::map<std::pair<int,uint32_t>,double> oldest;
    for(Case const test:{Case{4,3072},{4,4096},{1,3072},{1,20000},{4,20000}}) {
        auto settings=defaults;
        settings.liquidComputeAmount=test.amount;
        settings.cpuParticleBudget=test.capacity;
        CHECK(settings.valid());
        auto c=clientConfig(settings);
        CHECK(c.capacity==test.capacity);
        Solver s(c);
        World const world=[](BlockKey k){return k.y<=-2?Voxel::Solid:Voxel::Empty;};
        // A droplet's previous position is exactly where the last step left it.
        // Identities cannot be used: v190b adds slot and sequence, so they repeat.
        std::map<std::array<float,3>,int> born;
        size_t shared=0;
        uint32_t expired=0,recycled=0;
        double age=0,smallest=1;
        for(int i=0;i<400;++i) {
            s.enqueue(batch({0,-1,0},Outlet::Down,test.amount,!i).value());
            auto const t=s.advance(world,ignore);
            expired+=t.expired;recycled+=t.retired;
            std::map<std::array<float,3>,int> now;
            std::unordered_map<uint32_t,int> ids;
            for(auto const& p:s.data()) {
                auto const old=born.find({p.previous.x,p.previous.y,p.previous.z});
                int const first=old==born.end()?i:old->second;
                now[{p.position.x,p.position.y,p.position.z}]=first;
                ++ids[p.identity];
                age=std::max(age,(i-first+1)*.025);
                smallest=std::min(smallest,double(std::min(1.f,p.life/c.shrink)));
            }
            shared=s.data().size()-ids.size();
            born.swap(now);
        }
        double spread=0;
        for(auto const& p:s.data()) spread+=std::pow(p.position.x-.5,2)+std::pow(p.position.z-.5,2);
        spread=std::sqrt(spread/double(s.data().size()));
        std::printf("  %6d  %8u  %5zu  %7.3f  %7u  %8u  %14.0f%%  %10.2f  %10zu\n",test.amount,test.capacity,s.data().size(),
                    age,expired,recycled,smallest*100,spread,shared);
        oldest[{test.amount,test.capacity}]=age;
        bool const room=test.capacity==20000;
        CHECK(room==(recycled==0));
        if(room) CHECK(expired>0 && age>8.5 && smallest<.05);
        if(test.amount==4 && !room) CHECK(expired==0 && smallest==1);
    }
    // The budget, not the lifetime setting, decides how long droplets last.
    double const ring=oldest[{4,3072}],large=oldest[{4,4096}],lean=oldest[{1,3072}];
    CHECK(std::abs(ring-1.5)<.03 && std::abs(large-2)<.03 && std::abs(lean-5.9)<.06);
}

int main() {
    launches();
    parity();
    directions();
    single();
    corners();
    contacts();
    walls();
    settings();
    budget();
    if(failures) {std::printf("%d liquid response checks failed\n",failures);return 1;}
    std::puts("\nLiquid response passed");
}
