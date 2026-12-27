// Ray traced check of the boat interior water mask. The boat is built from
// the reference model's boxes and texture layout, so expected results come
// from geometry and do not use the shader's own numbers.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

#pragma warning(push)
#pragma warning(disable: 4244 4305)
namespace glsl {
struct vec2 {float x=0,y=0;vec2()=default;vec2(float s):x(s),y(s){}vec2(float a,float b):x(a),y(b){}};
struct vec3 {float x=0,y=0,z=0;vec3()=default;vec3(float s):x(s),y(s),z(s){}vec3(float a,float b,float c):x(a),y(b),z(c){}};
struct vec4 {float x=0,y=0,z=0,w=0;};
inline vec2 operator*(vec2 a,vec2 b) {return {a.x*b.x,a.y*b.y};}
inline vec3 operator*(vec3 a,float s) {return {a.x*s,a.y*s,a.z*s};}
inline vec3 operator/(vec3 a,float s) {return a*(1/s);}
inline vec3 operator-(vec3 a,vec3 b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline vec3 operator-(vec3 a) {return a*-1.f;}
inline float dot(vec3 a,vec3 b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
inline float length(vec3 a) {return std::sqrt(dot(a,a));}
inline vec3 normalize(vec3 a) {return a/length(a);}
inline vec3 cross(vec3 a,vec3 b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float abs(float v) {return std::fabs(v);}
inline float floor(float v) {return std::floor(v);}
inline float min(float a,float b) {return std::min(a,b);}
inline float max(float a,float b) {return std::max(a,b);}
#include "../shaders/hull_mask.glsl"
#include "../shaders/hull_water.glsl"
}
#pragma warning(pop)

struct V {double x=0,y=0,z=0;};
static V operator+(V a,V b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
static V operator-(V a,V b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
static V operator*(V a,double s) {return {a.x*s,a.y*s,a.z*s};}
static double dot(V a,V b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
static V cross(V a,V b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static V unit(V a) {return a*(1/std::sqrt(dot(a,a)));}
static glsl::vec3 toF(V a) {return {float(a.x),float(a.y),float(a.z)};}
static V turnX(V p,double a) {return {p.x,p.y*std::cos(a)-p.z*std::sin(a),p.y*std::sin(a)+p.z*std::cos(a)};}
static V turnY(V p,double a) {return {p.x*std::cos(a)+p.z*std::sin(a),p.y,-p.x*std::sin(a)+p.z*std::cos(a)};}

static int failures=0;
#define CHECK(x) do {if(!(x) && ++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);} while(0)
constexpr double pi=3.14159265358979323846;

// One textured face. Corner a has texture (u0,v0), eu and ev span the face.
struct Face {V a,eu,ev;double u0,v0,u1,v1;};
struct Model {std::vector<Face> faces;double rows=64;};
struct Part {V from,size,offset;double rx=0,ry=0;double u=0,v=0;};
// ModelPart.Cube: the six faces with their corners and texture rectangles.
static void add(Model& m,Part const& p) {
    V const a=p.from,b=p.from+p.size;
    std::array<V,8> c{{{a.x,a.y,a.z},{b.x,a.y,a.z},{b.x,b.y,a.z},{a.x,b.y,a.z},
                       {a.x,a.y,b.z},{b.x,a.y,b.z},{b.x,b.y,b.z},{a.x,b.y,b.z}}};
    for(auto& q:c) q=turnY(turnX(q,p.rx),p.ry)+p.offset;
    double const w=p.size.x,h=p.size.y,d=p.size.z,u=p.u,v=p.v;
    // The first corner is (u1,v0), the second (u0,v0), the third (u0,v1).
    auto face=[&](int i,int j,int k,double u0,double v0,double u1,double v1) {
        m.faces.push_back({c[j],c[i]-c[j],c[k]-c[j],u0,v0,u1,v1});
    };
    face(5,4,0,u+d,v,u+d+w,v+d);
    face(2,3,7,u+d+w,v+d,u+d+2*w,v);
    face(0,4,7,u,v+d,u+d,v+d+h);
    face(1,0,3,u+d,v+d,u+d+w,v+d+h);
    face(5,1,2,u+d+w,v+d,u+2*d+w,v+d+h);
    face(4,5,6,u+2*d+w,v+d,u+2*d+2*w,v+d+h);
}
// BoatModel.addCommonParts and createChestBoatModel, without paddles.
static Model boat(bool chest) {
    Model m;
    add(m,{{-14,-9,-3},{28,16,3},{0,3,1},pi/2,0,0,0});
    add(m,{{-13,-7,-1},{18,6,2},{-15,4,4},0,1.5*pi,0,19});
    add(m,{{-8,-7,-1},{16,6,2},{15,4,0},0,pi/2,0,27});
    add(m,{{-14,-7,-1},{28,6,2},{0,4,-9},0,pi,0,35});
    add(m,{{-14,-7,-1},{28,6,2},{0,4,9},0,0,0,43});
    if(chest) {
        m.rows=128;
        add(m,{{0,0,0},{12,8,12},{-2,-5,-6},0,-pi/2,0,76});
        add(m,{{0,0,0},{12,4,12},{-2,-9,-6},0,-pi/2,0,59});
        add(m,{{0,0,0},{2,4,1},{-1,-6,-1},0,-pi/2,0,59});
    }
    return m;
}
// Hull pose. Model Y points down; hull coordinates here are in blocks with
// the origin at the centre of the floor and Y up.
struct Pose {
    V at{};double yaw=0,pitch=0,roll=0;
    V out(V p) const {
        p={p.x,p.y*std::cos(roll)-p.z*std::sin(roll),p.y*std::sin(roll)+p.z*std::cos(roll)};
        p={p.x*std::cos(pitch)-p.y*std::sin(pitch),p.x*std::sin(pitch)+p.y*std::cos(pitch),p.z};
        return turnY(p,yaw);
    }
    V world(V p) const {return out(p)+at;}
    V hull(V p) const {
        V const x=out({1,0,0}),y=out({0,1,0}),z=out({0,0,1});p=p-at;
        return {dot(p,x),dot(p,y),dot(p,z)};
    }
};
static V model(V p) {return {p.x/16,(3-p.y)/16,p.z/16};}
static V modelWay(V p) {return {p.x/16,-p.y/16,p.z/16};}
struct Hit {double t=1e9;Face const* face=nullptr;V a,eu,ev;};
static std::optional<Hit> trace(Model const& m,Pose const& pose,V eye,V ray) {
    Hit best;
    for(auto const& f:m.faces) {
        V const a=pose.world(model(f.a)),u=pose.out(modelWay(f.eu)),v=pose.out(modelWay(f.ev));
        V const n=cross(u,v);
        double const slope=dot(n,ray);
        if(std::abs(slope)<1e-12) continue;
        double const t=dot(n,a-eye)/slope;
        if(t<1e-4 || t>=best.t) continue;
        V const p=eye+ray*t-a;
        double const s=dot(p,u)/dot(u,u),q=dot(p,v)/dot(v,v);
        if(s<0 || s>1 || q<0 || q>1) continue;
        best={t,&f,a,u,v};
    }
    if(!best.face) return {};
    return best;
}
enum class Place {inside,crest,rim,outside};
static Place place(V p) {
    double constexpr px=1/16.;
    bool const footprint=std::abs(p.x)<16*px && std::abs(p.z)<10*px;
    bool const opening=std::abs(p.x)<14*px && std::abs(p.z)<8*px;
    // Bow and stern are narrower than the sides. Their open corners are
    // neither inside the boat nor in front of it.
    if(footprint && std::abs(p.x)>=14*px && std::abs(p.z)>=(p.x<0?9:8)*px) return Place::rim;
    if(opening && p.y>=0 && p.y<=6*px) return Place::inside;
    if(footprint && p.y>6*px && p.y<=14*px) return Place::crest;
    if(footprint && p.y>=-3*px && p.y<=6*px) return Place::rim;
    return Place::outside;
}
struct Tally {
    long shown[2]{},insideTotal=0,over[2]{},overTotal=0,cut[2]{},outsideTotal=0,pixels=0,unknown=0;
    void operator+=(Tally const& o) {
        for(int i=0;i<2;++i) {shown[i]+=o.shown[i];cut[i]+=o.cut[i];over[i]+=o.over[i];}
        overTotal+=o.overTotal;
        insideTotal+=o.insideTotal;outsideTotal+=o.outsideTotal;pixels+=o.pixels;unknown+=o.unknown;
    }
};
// Every hull pixel, with water at 60 depths in front of it. The shader's
// half-float storage is included.
static float half(float v) {
    if(v==0) return 0;
    int e=0;(void)std::frexp(v,&e);float const step=std::ldexp(1.f,e-11);
    return std::round(v/step)*step;
}
static Tally view(Model const& m,Pose const& pose,V eye,double fov=60,int side=72) {
    Tally out;
    V const look=unit(pose.world({0,.2,0})-eye);
    V const right=unit(cross(look,std::abs(look.y)>.99?V{1,0,0}:V{0,1,0})),above=cross(right,look);
    double const span=std::tan(fov*pi/360);
    auto ray=[&](double x,double y) {
        return unit(look+right*((x/side*2-1)*span)+above*((1-y/side*2)*span));
    };
    double const fine=1/15.; // derivatives use screen pixels, not test pixels
    for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
        V const r=ray(x+.5,y+.5);
        auto const hit=trace(m,pose,eye,r);
        if(!hit) continue;
        ++out.pixels;
        V const n=cross(hit->eu,hit->ev);
        auto plane=[&](V d) {return d*(dot(n,hit->a-eye)/dot(n,d));};
        auto uv=[&](V p) {
            p=p+eye-hit->a;
            auto const& f=*hit->face;
            double const s=dot(p,hit->eu)/dot(hit->eu,hit->eu),q=dot(p,hit->ev)/dot(hit->ev,hit->ev);
            return glsl::vec2{float((f.u0+(f.u1-f.u0)*s)/128),float((f.v0+(f.v1-f.v0)*q)/m.rows)};
        };
        V const p=plane(r),px=plane(ray(x+.5+fine,y+.5)),py=plane(ray(x+.5,y+.5+fine));
        auto const t=uv(p),tx=uv(px),ty=uv(py);
        auto const mark=glsl::fppHullTravel(t,toF(p),{0,1,0},toF(px)-toF(p),toF(py)-toF(p),
                                            {tx.x-t.x,tx.y-t.y},{ty.x-t.x,ty.y-t.y});
        // Outside end faces at the open corners, below the rim.
        V const at=pose.hull(eye+r*hit->t);
        bool const corner=std::abs(at.x)>13.99/16 && std::abs(at.z)>7.99/16 && at.y<5.99/16;
        out.unknown+=mark.x>.25f && mark.x<.75f;
        glsl::vec4 const now{half(mark.x),half(mark.x==.5f?float(p.y):mark.y),half(float(hit->t)),1};
        glsl::vec4 const before{.5f,half(float(p.y)),half(float(hit->t)),1};
        for(int k=0;k<60;++k) {
            double const near=std::max(.05,hit->t-3);
            double const d=near+(hit->t-near)*(k+.5)/60;
            V const water=r*d,local=pose.hull(eye+water);
            auto const where=place(local);
            bool const hide[2]{glsl::fppHullHides(before,float(d),toF(water),float(water.y)),
                               glsl::fppHullHides(now,float(d),toF(water),float(water.y))};
            // Leave the rounding allowance out of the comparison.
            double const slack=std::max(.02,hit->t*.001)+hit->t/1024;
            V const past=pose.hull(eye+r*(d+slack)),front=pose.hull(eye+r*std::max(0.,d-slack));
            if(where==Place::inside && place(past)!=Place::outside && place(front)!=Place::outside) {
                ++out.insideTotal;
                for(int i=0;i<2;++i) out.shown[i]+=!hide[i];
            }
            if(!corner && where==Place::crest && place(past)!=Place::outside && place(front)!=Place::outside) {
                ++out.overTotal;
                for(int i=0;i<2;++i) out.over[i]+=!hide[i];
            }
            if(where==Place::outside && place(past)==Place::outside && place(front)==Place::outside) {
                ++out.outsideTotal;
                for(int i=0;i<2;++i) out.cut[i]+=hide[i];
            }
        }
    }
    return out;
}
static double share(long a,long b) {return b?100.*a/b:0;}

int main() {
    struct Camera {char const* name;V eye;double fov;};
    Camera const cameras[]{{"side, low",{0,.7,4},60},{"side, high",{0,2.5,4},60},{"behind, chase",{-4,2.2,0},60},
                           {"behind, low",{-4,.8,.4},60},{"overhead",{.3,5,.2},60},{"overhead, far",{1,14,1},30},
                           {"seated",{-.1,1.3,0},90},{"front corner",{3,1.6,2.5},60},{"distant side",{4,6,30},8}};
    std::puts("Share of test points: water left below the rim, water left up to 0.5 above it, waves in front cut (current, proposed)");
    for(bool chest:{false,true}) {
        auto const m=boat(chest);
        Tally all;
        for(auto const& c:cameras) {
            Tally sum;
            for(int pose=0;pose<6;++pose) {
                Pose p;
                p.at={.3,-.2,.1};
                // Level, then storm tilt in several directions and headings.
                if(pose) {p.pitch=.3*std::sin(pose*2.1);p.roll=.3*std::cos(pose*1.7);p.yaw=pose*.12;}
                sum+=view(m,p,c.eye,c.fov);
            }
            std::printf("  %-7s %-14s below %5.1f%% %5.1f%%   above %5.1f%% %5.1f%%   in front %5.1f%% %5.1f%%   %ld pixels\n",chest?"chest":"regular",
                c.name,share(sum.shown[0],sum.insideTotal),share(sum.shown[1],sum.insideTotal),share(sum.over[0],sum.overTotal),share(sum.over[1],sum.overTotal),
                share(sum.cut[0],sum.outsideTotal),share(sum.cut[1],sum.outsideTotal),sum.pixels);
            CHECK(sum.pixels>1000 && sum.insideTotal>0 && sum.outsideTotal>0);
            CHECK(sum.shown[1]==0);
            CHECK(sum.over[1]==0);
            CHECK(sum.cut[1]==0);
            CHECK(sum.unknown==0);
            all+=sum;
        }
        std::printf("  %-7s all            below %5.1f%% %5.1f%%   above %5.1f%% %5.1f%%   in front %5.1f%% %5.1f%%\n",chest?"chest":"regular",
            share(all.shown[0],all.insideTotal),share(all.shown[1],all.insideTotal),share(all.over[0],all.overTotal),share(all.over[1],all.overTotal),
            share(all.cut[0],all.outsideTotal),share(all.cut[1],all.outsideTotal));
    }
    // Every heading, both boats, from a chase camera.
    for(bool chest:{false,true}) for(int step=0;step<48;++step) {
        Pose p;
        p.yaw=step*pi/24;p.roll=.2;
        auto const t=view(boat(chest),p,{-4,2.2,0},60,36);
        CHECK(t.shown[1]==0 && t.over[1]==0 && t.cut[1]==0 && t.unknown==0);
    }
    // A model with another texture scale keeps the earlier estimate.
    auto other=boat(false);
    other.rows=40;
    auto const custom=view(other,{},{0,2.5,4});
    CHECK(custom.unknown==custom.pixels && custom.shown[0]==custom.shown[1] && custom.cut[0]==custom.cut[1]);
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
