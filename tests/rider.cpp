#ifdef NDEBUG
#undef NDEBUG
#endif
#include "RiderPose.h"
#include <cassert>
#include <cstdio>

namespace {
using physics_pro::rider::Point;
using physics_pro::rider::transform;
constexpr double pi=std::numbers::pi;
Point add(Point u,Point v) {return {u.x+v.x,u.y+v.y,u.z+v.z};}
Point sub(Point u,Point v) {return {u.x-v.x,u.y-v.y,u.z-v.z};}
double length(Point v) {return std::hypot(v.x,v.y,v.z);}
bool near(Point u,Point v,double eps=2.e-5) {return length(sub(u,v))<=eps;}

// Independent hull frame: move the point into boat space, apply rotations
// around local X and Z, rotate back, then translate the pivot and heave.
Point hull(Point p,Point pivot,FppBoatPoseV1 const& pose,double yaw) {
    double const h=-(yaw-pi)*pi/180.;
    auto turn=[](Point v,double a) {
        return Point{v.x*std::cos(a)+v.z*std::sin(a),v.y,v.z*std::cos(a)-v.x*std::sin(a)};
    };
    Point const v=turn(sub(p,pivot),-h);
    Point const q{v.x,v.y*std::cos(pose.pitch)-v.z*std::sin(pose.pitch),
                  v.y*std::sin(pose.pitch)+v.z*std::cos(pose.pitch)};
    Point const r{q.x*std::cos(pose.roll)+q.y*std::sin(pose.roll),
                  q.y*std::cos(pose.roll)-q.x*std::sin(pose.roll),q.z};
    return add(add(pivot,turn(r,h)),{0.,pose.y_offset,0.});
}

void signsAndCamera() {
    constexpr float straight=std::numbers::pi_v<float>;
    Point const pivot{0.,.375,0.};
    FppBoatPoseV1 pose{.25,pi/2.,0.,0.,0,0};
    auto a=transform(pose,{},{},{},straight,straight);
    assert(a && near(a->apply({1.,.375,0.}),{0.,-.375,0.}));
    pose.pitch=pi/2.;
    pose.roll=0.;
    auto b=transform(pose,{},{},{},straight,straight);
    assert(b && near(b->apply({0.,.375,1.}),{0.,-.375,0.}));
    pose.roll=pi/2.;
    auto both=transform(pose,{},{},{},straight,straight);
    assert(both && near(both->apply({0.,.375,1.}),{-1.,.625,0.}));
    assert(near(both->apply(pivot),{0.,.625,0.}) && both->cameraLift==.25);
    pose.y_offset=1./3.;
    auto heave=transform(pose,{},{},{},0.f,0.f,false);
    assert(heave && heave->cameraLift==pose.y_offset);
    assert(near(heave->apply({1.,2.,3.}),{1.,2.+1./3.,3.}));
    pose.pitch=0.;
    pose.roll=0.;
    auto flat=transform(pose,{9.,1.,0.},{2.,4.,1.},{5.,4.,2.},180.f,-180.f);
    assert(flat && heave->matrix==flat->matrix);
}

void seats() {
    FppBoatPoseV1 pose{-.475,.42,-.28,-.12,1,0};
    Point const boatWorld{29999930.125,62.875,-29999801.25};
    Point const boatDraw{-8.25,-1.75,7.125};
    Point const pivot=add(boatDraw,{0.,.375,0.});
    Point const seatA{-.3125,.5,.625}, seatB{.3125,.5,-.625};
    Point const a=add(boatDraw,seatA), b=add(boatDraw,seatB);
    int count=0;
    for(float yaw:{-179.f,-91.f,0.f,45.f,179.f,359.f}) {
        for(float body:{-181.f,-179.f,-37.f,0.f,92.f,179.f,360.f}) {
            auto const ta=transform(pose,a,add(boatWorld,seatA),boatWorld,body,yaw);
            auto const tb=transform(pose,b,add(boatWorld,seatB),boatWorld,-body,yaw);
            assert(ta && tb);
            assert(near(ta->apply(a),hull(a,pivot,pose,yaw)));
            assert(near(tb->apply(b),hull(b,pivot,pose,yaw)));
            assert(near(ta->apply(pivot),add(pivot,{0.,pose.y_offset,0.})));
            assert(near(ta->apply(a),tb->apply(a)));
            assert(std::abs(length(sub(ta->apply(a),tb->apply(b)))-length(sub(a,b)))<2.e-5);
            // The vertical camera offset is independent of either seat.
            assert(ta->cameraLift==tb->cameraLift && ta->cameraLift==pose.y_offset);
            Point const head=add(a,{.15,1.55,-.2});
            assert(near(ta->apply(head),hull(head,pivot,pose,yaw)));
            assert(ta->matrix[3]==0.f && ta->matrix[7]==0.f && ta->matrix[11]==0.f && ta->matrix[15]==1.f);
            ++count;
        }
    }
    assert(count==42);
}

void invalid() {
    FppBoatPoseV1 pose{.125,.125,-.25,0.,0,0};
    assert(!transform(pose,{NAN,0.,0.},{},{},0.f,0.f));
    assert(!transform(pose,{}, {},{0.,INFINITY,0.},0.f,0.f));
    assert(!transform(pose,{},{},{},NAN,0.f));
    assert(!transform(pose,{},{},{},0.f,INFINITY));
    pose.reserved=1;
    assert(!transform(pose,{},{},{},0.f,0.f));
    pose.reserved=0;
    pose.roll=NAN;
    assert(!transform(pose,{},{},{},0.f,0.f));
    pose.y_offset=INFINITY;
    assert(!transform(pose,{},{},{},0.f,0.f,false));
}
}

int main() {
    using physics_pro::rider::seatDraw;
    assert(seatDraw({3.322815,-2.336037,0},{3.322815,-2.331028,0}));
    assert(seatDraw({-3.323,2.424789,0},{-3.323,2.424942,0}));
    assert(!seatDraw({0,0,0},{0,0.4,0.4}));
    assert(!seatDraw({0,0,0},{0,NAN,0}));
    signsAndCamera();
    seats();
    invalid();
    std::puts("PASS rider: axis signs, pivot, heave-only camera, 42 two-seat yaw pairs, finite guards");
}
