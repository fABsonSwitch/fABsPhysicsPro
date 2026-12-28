#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Standalone solver for a caller-owned widget layer. This file does not
// install hooks, move Bedrock controls, bind keys or send pointer events.
namespace physics_pro::gui {
struct Point {
    double x{},y{};
    Point operator+(Point p) const {return {x+p.x,y+p.y};}
    Point operator-(Point p) const {return {x-p.x,y-p.y};}
    Point operator*(double v) const {return {x*v,y*v};}
    Point perp() const {return {-y,x};}
    double dot(Point p) const {return x*p.x+y*p.y;}
    double cross(Point p) const {return x*p.y-y*p.x;}
    double squared() const {return x*x+y*y;}
    bool finite() const {return std::isfinite(x) && std::isfinite(y);}
};
struct Widget {
    uint64_t id;
    Point origin,size;
    bool visible=true,enabled=true;
    Point center() const {return origin+size*.5;}
};
struct Pose {
    Point center;
    double angle{};
    Point axis() const {return {std::cos(angle),std::sin(angle)};}
    // Both directions use the same pivot and coordinate system.
    Point draw(Widget const& w,Point pixel) const {
        auto const u=axis(),q=pixel-w.center();
        return center+u*q.x+u.perp()*q.y;
    }
    Point local(Widget const& w,Point pixel) const {
        auto const u=axis(),q=pixel-center;
        return w.center()+Point{u.dot(q),u.perp().dot(q)};
    }
    bool contains(Widget const& w,Point pixel) const {
        auto const q=local(w,pixel)-w.origin;
        return q.x>=0 && q.x<w.size.x && q.y>=0 && q.y<w.size.y;
    }
};
struct Body {
    Widget widget;
    Pose pose;
    Point velocity;
    double spin{},inverseMass{},inverseInertia{};
    static Body atRest(Widget const& w) {
        auto const inverse=1./(w.size.x*w.size.y);
        return {w,{w.center(),0},{},0,inverse,12.*inverse/w.size.squared()};
    }
    Point velocityAt(Point offset) const {return velocity+offset.perp()*spin;}
    void impulse(Point offset,Point push) {
        velocity=velocity+push*inverseMass;
        spin+=offset.cross(push)*inverseInertia;
    }
};
namespace detail {
struct Box {
    Point center,u,v,half;
    explicit Box(Body const& b)
        :center(b.pose.center),u(b.pose.axis()),v(u.perp()),half(b.widget.size*.5) {}
    double radius(Point axis) const {
        return half.x*std::abs(u.dot(axis))+half.y*std::abs(v.dot(axis));
    }
    // Return the center of the supporting edge when parallel, or its
    // extreme vertex otherwise. The small tolerance stabilizes flat stacks.
    Point support(Point axis) const {
        auto extent=[](double side,double h){return std::abs(side)<1.e-6?0.:std::copysign(h,side);};
        return center+u*extent(u.dot(axis),half.x)+v*extent(v.dot(axis),half.y);
    }
};

struct Contact {
    Body* a;
    Body* b; // null is a stationary border
    Point n,ra,rb;
    double normal=0,tangent=0;
    double mass(Point dir) const {
        auto term=[&](Body* body,Point r) {
            auto const arm=r.cross(dir);
            return body?body->inverseMass+arm*arm*body->inverseInertia:0.;
        };
        return term(a,ra)+term(b,rb);
    }
    void solve(Point dir,double& total,double lo,double hi) {
        auto const relative=(b?b->velocityAt(rb):Point{})-a->velocityAt(ra);
        auto const next=std::clamp(total-relative.dot(dir)/mass(dir),lo,hi);
        auto const j=dir*(next-total);
        total=next;
        a->impulse(ra,j*(-1.));
        if(b) b->impulse(rb,j);
    }
    void step() {
        solve(n,normal,0,1.e16);
        solve(n.perp(),tangent,-.2*normal,.2*normal);
    }
};

inline bool pair(Box const& a,Box const& b,Point& normal,double& penetration) {
    Point const delta=b.center-a.center;
    penetration=1.e12;
    for(auto axis:{a.u,a.v,b.u,b.v}) {
        double const distance=delta.dot(axis);
        double const overlap=a.radius(axis)+b.radius(axis)-std::abs(distance);
        if(overlap<0.) return false;
        if(overlap<penetration) {
            penetration=overlap;
            normal=axis*(distance<0?-1.:1.);
        }
    }
    return true;
}
inline void separate(Body& a,Body* b,Point n,double penetration) {
    auto const distance=std::clamp(.2*(penetration-.005),0.,.2);
    double const inv=a.inverseMass+(b?b->inverseMass:0.);
    a.pose.center=a.pose.center-n*(distance*a.inverseMass/inv);
    if(b) b->pose.center=b->pose.center+n*(distance*b->inverseMass/inv);
}
} // namespace detail

enum class State { Off,Moving,Returning };
class Screen {
public:
    static constexpr size_t maxWidgets=64;
    static constexpr double gravity=98.1;
private:
    Point extent{},acceleration{0,gravity};
    std::vector<Body> bodies;
    std::vector<detail::Contact> contacts;
    State state=State::Off;
    double elapsed=0,remainder=0;
    uint32_t seed;
    bool ready=false;
    bool rotate=true;
    double random() {
        seed=1664525u*seed+1013904223u;
        return double(seed)/4294967296.;
    }
    void collide(bool collect) {
        for(size_t i=0;i<bodies.size();++i) {
            auto& a=bodies[i];
            if(!a.widget.visible) continue;
            detail::Box box(a);
            for(auto n:std::array<Point,4>{{{-1,0},{1,0},{0,-1},{0,1}}}) {
                auto const depth=box.center.dot(n)+box.radius(n)-std::max(0.,extent.dot(n));
                if(depth<0) continue;
                if(collect) contacts.push_back({&a,nullptr,n,box.support(n)-box.center,{}});
                else {
                    detail::separate(a,nullptr,n,depth);
                    box.center=a.pose.center;
                }
            }
            for(size_t k=i+1;k<bodies.size();++k) {
                auto& b=bodies[k];
                if(!b.widget.visible) continue;
                auto const maxDistance=(a.widget.size.x+a.widget.size.y+b.widget.size.x+b.widget.size.y)*.5;
                if((b.pose.center-box.center).squared()>maxDistance*maxDistance) continue;
                detail::Box other(b);
                Point n{};
                double depth{};
                if(!detail::pair(box,other,n,depth)) continue;
                if(collect) {
                    // Pick the contact in the overlap of the two support spans.
                    auto const t=n.perp();
                    auto const p=box.support(n),q=other.support(n*(-1));
                    auto const lo=std::max(box.center.dot(t)-box.radius(t),other.center.dot(t)-other.radius(t));
                    auto const hi=std::min(box.center.dot(t)+box.radius(t),other.center.dot(t)+other.radius(t));
                    auto const middle=n*((p+q).dot(n)*.5)+t*((lo+hi)*.5);
                    contacts.push_back({&a,&b,n,middle-box.center,middle-other.center});
                } else {
                    detail::separate(a,&b,n,depth);
                    box.center=a.pose.center;
                }
            }
        }
    }
    void step(double seconds) {
        for(auto& b:bodies) if(b.widget.visible) {
            b.velocity=b.velocity+acceleration*seconds;
            double const travel=seconds*std::sqrt(b.velocity.squared());
            if(travel>2.) b.velocity=b.velocity*(2./travel);
            double const limit=1.5707963267948966/seconds;
            b.spin=std::clamp(b.spin,-limit,limit);
            b.pose.center=b.pose.center+b.velocity*seconds;
            b.pose.angle+=b.spin*seconds;
        }
        contacts.clear();
        collide(true);
        if(!contacts.empty()) {
            for(int i=0;i<15;++i) for(auto& contact:contacts) contact.step();
            for(int i=0;i<15;++i) collide(false);
            contacts.clear();
        }
        // Guard extreme stacks and corners. Input and drawing share this final pose.
        for(auto& b:bodies) if(b.widget.visible) {
            auto const box=detail::Box(b);
            auto const x=box.radius({1,0}),y=box.radius({0,1});
            auto& c=b.pose.center;
            c.x=std::clamp(c.x,x,extent.x-x);
            c.y=std::clamp(c.y,y,extent.y-y);
        }
        elapsed+=seconds;
        if(elapsed+1.e-10>=3.) {
            auto const strength=gravity*(1.+3.*random());
            auto const angle=random()*6.283185307179586;
            acceleration={std::sin(angle)*strength,std::cos(angle)*strength};
            elapsed=0;
        }
    }
    void restore(double seconds) {
        remainder+=seconds;
        constexpr double slice=1./240.;
        while(remainder>slice) {
            bool moving=false;
            for(auto& b:bodies) {
                auto const target=b.widget.center();
                b.pose.center=b.pose.center+(target-b.pose.center)*.05;
                b.pose.angle*=.95;
                auto const delta=b.pose.center-target;
                if(std::abs(delta.x)<.1 && std::abs(delta.y)<.1 && std::abs(b.pose.angle)<.005)
                    b.pose={target,0};
                else moving=true;
            }
            remainder-=slice;
            if(!moving) {state=State::Off;remainder=0;break;}
        }
    }
public:
    explicit Screen(uint32_t initialSeed=123):seed(initialSeed) {}
    State mode() const {return state;}
    Point force() const {return acceleration;}
    std::span<Body const> snapshot() const {return bodies;}
    void close() {
        contacts.clear();
        bodies.clear();
        state=State::Off;
        ready=false;
        elapsed=remainder=0;
        acceleration={0,gravity};
    }
    // Replace the whole snapshot on a screen or layout change. Reject partial
    // mappings and widgets that cannot fit after rotation. No borrowed UI handles.
    bool open(Point size,std::span<Widget const> widgets,bool physicsSettings=false,bool allowRotation=true) {
        close();
        rotate=allowRotation;
        if(physicsSettings || widgets.empty() || widgets.size()>maxWidgets ||
           !size.finite() || size.x<=0 || size.y<=0 || size.x>32768 || size.y>32768) return false;
        double const narrow=std::min(size.x,size.y);
        for(size_t i=0;i<widgets.size();++i) {
            auto const& w=widgets[i];
            if(!w.id || !w.origin.finite() || !w.size.finite() || w.size.x<1 || w.size.y<1 ||
               w.origin.x<0 || w.origin.y<0 || w.origin.x+w.size.x>size.x ||
               w.origin.y+w.size.y>size.y || (rotate && w.size.squared()>=narrow*narrow)) return false;
            for(size_t k=0;k<i;++k) if(w.id==widgets[k].id) return false;
        }
        extent=size;
        bodies.reserve(widgets.size());
        for(auto const& w:widgets) bodies.push_back(Body::atRest(w));
        ready=true;
        return true;
    }
    void enable(bool on) {
        if(!ready || on==(state==State::Moving)) return;
        elapsed=remainder=0;
        acceleration={0,gravity};
        for(auto& b:bodies) {
            b=on?Body::atRest(b.widget):b;
            if(!rotate) b.inverseInertia=0.;
            b.spin=0;b.velocity={};
            if(on && b.widget.visible) {
                b.spin=10.*random()-5.;
                if(!rotate) b.spin=0.;
                b.velocity={100.*random()-50.,100.*random()-50.};
            }
        }
        state=on?State::Moving:State::Returning;
    }
    void advance(double seconds) {
        if(state==State::Off || !(seconds>0.) || !std::isfinite(seconds)) return;
        seconds=std::min(seconds,.05);
        if(state==State::Returning) {restore(seconds);return;}
        // The reference calls World.step(partialTicks * 0.05, 15, 15).
        // Bound input time and split long advances to keep contacts stable.
        auto const steps=int(std::ceil(seconds*120.));
        for(int i=0;i<steps;++i) step(seconds/steps);
    }
    std::optional<uint64_t> target(Point pixel) const {
        if(state==State::Off || !pixel.finite()) return {};
        for(auto i=bodies.rbegin();i!=bodies.rend();++i)
            if(i->widget.visible && i->widget.enabled && i->pose.contains(i->widget,pixel)) return i->widget.id;
        return {};
    }
};
}
