#pragma once
#include "Cloth.h"
#include "Wind.h"

namespace physics_pro::cloth::banner {
enum class Mount : uint8_t {Standing,South,West,North,East};
struct Placement {
    int32_t x{},y{},z{};
    Mount mount=Mount::Standing;
    unsigned rotation{}; // Standing banner rotation property, [0,15].
    Vec block() const {return {double(x),double(y),double(z)};}
    bool valid() const {
        return unsigned(mount)<=4 && (mount!=Mount::Standing || rotation<16) && block().sq()<1.e16;
    }
};
inline bool active(Placement const& at,Vec player,double range=48.,bool enabled=true) {
    if(!at.valid() || !player.valid() || !(range>=0 && std::isfinite(range)) || !enabled) return false;
    return (Vec{std::floor(player.x),std::floor(player.y),std::floor(player.z)}-at.block()).sq()<range*range;
}
inline Pose support(Placement const& at) {
    bool const standing=at.mount==Mount::Standing;
    double const turns=standing?double(at.rotation)/16.:(double(unsigned(at.mount))-1.)/4.;
    auto const angle=-turns*std::numbers::pi;
    Rotation const yaw{{0,std::sin(angle),0},std::cos(angle)};
    Vec origin=at.block()+Vec{.5,standing?.5:double(-.16666667f),.5};
    if(!standing) origin=origin+yaw.apply({0,-.3125,-.4375});
    // The Java scale is (+2/3,-2/3,-2/3), represented as positive scale
    // followed by a half-turn around X.
    return {origin,ragdoll::dynamics::product(yaw,{{1,0,0},0}),{.6666667,.6666667,.6666667}};
}
inline Pose beamPose(Placement const& at) {
    auto pose=support(at);
    pose.origin=at.block()+Vec{.5,0.,.5};
    return pose;
}
inline Pose attachment(Placement const& at) {
    Pose pose=support(at);
    auto const mixed=std::bit_cast<int32_t>(uint32_t(at.x)*7+uint32_t(at.y)*9+uint32_t(at.z)*13);
    float const phase=float((mixed%100+100)%100+1)/100.f;
    constexpr double units=10430.378350470453;
    auto const index=uint32_t(double(6.2831855f*phase)*units+16384.5)&65535u;
    float const cosine=float(std::sin(index/units));
    double const tilt=(-.0125f+.01f*cosine)*std::numbers::pi_v<float>;
    pose.origin=pose.apply({0,-2,0});
    pose.rotation=ragdoll::dynamics::product(pose.rotation,{{std::sin(.5*tilt),0,0},std::cos(.5*tilt)});
    return pose;
}

inline std::shared_ptr<Pattern const> makePattern() {
    auto pattern=std::make_shared<Pattern>();
    std::array<Node,153> nodes{};
    std::array<Face,128> faces{};
    std::array<Line,536> links{};
    auto point=[](unsigned x,unsigned y){return y*9+x;};
    auto corner=[&](unsigned x,unsigned y){
        return Corner{point(x,y),.015625f+.3125f*(float(x)/8.f),.015625f+.625f*(float(y)/16.f)};
    };
    size_t f=0,k=0;
    constexpr double pitch=.15000000001500002;
    for(unsigned x=0;x<9;++x) for(unsigned y=0;y<17;++y) {
        auto const a=point(x,y);
        nodes[a]={{(double(x)-4.)*pitch,y*pitch,-.08928571428571429},y?1.f:0.f,1.f};
        if(x<8) links[k++]={a,point(x+1,y)};
        if(y<16) links[k++]={a,point(x,y+1)};
        if(x<8 && y<16) {
            faces[f++].corners={corner(x,y+1),corner(x+1,y+1),corner(x+1,y),corner(x,y)};
            links[k++]={a,point(x+1,y+1)};
            links[k++]={point(x+1,y),point(x,y+1)};
        }
    }
    if(!pattern->define(nodes,faces,links,false)) return {};
    return pattern;
}

struct Layer {
    uint32_t texture{};
    Vec tint{1,1,1}; // normalized dye color in the caller's palette
    float u0{},v0{},u1=1,v1=1;
    bool valid() const {
        if(!(0.f<=u0 && u0<u1 && u1<=1.f && 0.f<=v0 && v0<v1 && v1<=1.f)) return false;
        for(int i=0;i<3;++i) if(!(tint[i]>=0 && tint[i]<=1)) return false;
        return true;
    }
};
struct Environment {
    Vec gravity{0,-9.81f,0},windDirection{};
    float windStrength{};
    int64_t gameTime{};
    double seconds=.05;
    std::span<Box const> world{};
    std::optional<Vec> nearestPlayer;
    // Java uses hat, body, right arm, left arm, right leg and left leg.
    std::span<Collider const> parts{};
};
inline Vec gust(WindNoise const& noise,Vec origin,int64_t ticks,float strength) {
    if(!(strength>1.e-4f)) return {};
    auto const x=origin.x*.5,z=origin.z*.5,y=origin.y/1024.;
    double const phase=double(ticks)/100.;
    auto const power=16.*noise.noise(x,z,-11.5+y+double(ticks)/7.);
    return Vec{noise.noise(x,z,.5+y+phase),noise.noise(x,z,89641.5+y+phase),
               noise.noise(x,z,1641.5+y+phase)}*power;
}

class Banner {
    Placement at{};
    Pose pole{},anchor{};
    Pole standing;
    Simulation sim;
    Box bounds{};
    void measure() {
        auto const first=*sim.position(0);
        bounds={first,first};
        for(unsigned i=1;i<153;++i) bounds.include(*sim.position(i));
    }
public:
    bool initialize(Placement where) {
        if(!where.valid()) return false;
        static auto const pattern=makePattern();
        auto const pose=attachment(where);
        if(!sim.initialize(pattern,pose)) return false;
        at=where;anchor=pose;pole=support(where);
        if(at.mount==Mount::Standing) standing.place(beamPose(where));
        measure();
        return true;
    }
    Counts stats() const {return sim.stats();}
    bool clearRectangle(Vec center,Vec x,Vec y) const {
        return at.mount!=Mount::Standing || standing.clearRectangle(center,x,y);
    }
    std::optional<Vec> position(size_t i,double partial=1.) const {return sim.position(i,partial);}
    bool step(Environment const& weather,WindNoise const& noise) {
        if(!sim.active() || weather.parts.size()>6) return false;
        auto const first=*position(0);
        std::array<Collider,8> colliders{};
        size_t count=0;
        if(weather.nearestPlayer && (*weather.nearestPlayer-first).sq()<100.) {
            Vec d{};
            for(int i=0;i<3;++i) {
                double const v=(*weather.nearestPlayer)[i];
                d[i]=v-std::clamp(v,bounds.min[i],bounds.max[i]);
            }
            if(d.sq()<=16.) for(auto const& part:weather.parts) {
                colliders[count]=part;
                colliders[count++].padding=.175f;
            }
        }
        auto supportBox=[&](Vec low,Vec high) {
            colliders[count++]={pole,pole,{low*(1./16.),high*(1./16.)}};
        };
        if(at.mount!=Mount::Standing) supportBox({-10,-20.5,9.5},{10,-18.5,11.5});
        Frame frame{anchor,{colliders.data(),count},weather.world};
        frame.banner=true;
        if(at.mount==Mount::Standing) frame.standingPole=&standing;
        frame.seconds=weather.seconds;
        frame.gravity=weather.gravity;
        frame.windDirection=weather.windDirection;
        frame.windStrength=weather.windStrength;
        frame.gust=gust(noise,first,weather.gameTime,weather.windStrength);
        if(!sim.step(frame)) return false;
        measure();
        return true;
    }
    template<class Emit> bool draw(double partial,std::span<Layer const> layers,Emit&& emit,bool smooth=false) const {
        auto const count=std::min(layers.size(),size_t(17));
        if(!count || !(partial>=0. && partial<=1.) || !sim.active()) return false;
        std::array<Vec,153> points;
        std::span<Vec const> positions;
        if(at.mount==Mount::Standing && partial>0. && partial<1.) {
            // Between two valid ticks a fold can sweep across the pole.
            // Project a single shared grid before emitting either side.
            for(unsigned i=0;i<points.size();++i) points[i]=*sim.position(i,partial);
            standing.separate([&](unsigned i)->Vec& {return points[i];});
            positions=points;
        }
        for(size_t i=0;i<count;++i) if(!layers[i].valid()) return false;
        for(size_t i=0;i<count;++i) {
            auto const& l=layers[i];
            auto remap=[&](mesh::Triangle t,Vec,float alpha){
                t.material=uint32_t(i);
                for(auto& v:t.vertices) {
                    v.u=l.u0+v.u*(l.u1-l.u0);
                    v.v=l.v0+v.v*(l.v1-l.v0);
                }
                emit(t,l.tint,alpha);
            };
            if(!sim.draw(partial,remap,smooth,l.texture,nullptr,positions)) return false;
        }
        return true;
    }
};
} // namespace physics_pro::cloth::banner
