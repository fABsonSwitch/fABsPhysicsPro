#pragma once
#include "BoatPoseApi.h"
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace physics_pro::rider {
struct Point {double x{},y{},z{};};

// Seat interpolation can lag the mount by part of one tick. Reject
// unrelated origins outside the local passenger's half-block envelope.
inline bool seatDraw(Point draw,Point anchor) {
    auto const x=draw.x-anchor.x,y=draw.y-anchor.y,z=draw.z-anchor.z;
    return x*x+y*y+z*z<=0.25;
}

struct Transform {
    // Column-major, acting on unshifted camera-relative column vectors.
    // The matrix already includes heave. Pass the original position to draw.
    std::array<float,16> matrix{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    double cameraLift{}; // camera uses vertical displacement only
    Point apply(Point p) const {
        return {matrix[0]*p.x+matrix[4]*p.y+matrix[8]*p.z+matrix[12],
                matrix[1]*p.x+matrix[5]*p.y+matrix[9]*p.z+matrix[13],
                matrix[2]*p.x+matrix[6]*p.y+matrix[10]*p.z+matrix[14]};
    }
};

namespace detail {
inline bool fits(double x) {return std::abs(x)<=std::numeric_limits<float>::max();}
inline bool fits(Point p) {return fits(p.x) && fits(p.y) && fits(p.z);}
struct Rotation {
    Point axis;
    double sine,cosine;
    Rotation(Point n,double radians):axis(n),sine(std::sin(radians)),cosine(std::cos(radians)) {}
    Point operator()(Point p) const {
        auto const [x,y,z]=axis;
        double const k=(1.-cosine)*(x*p.x+y*p.y+z*p.z);
        return {cosine*p.x+sine*(y*p.z-z*p.y)+k*x,
                cosine*p.y+sine*(z*p.x-x*p.z)+k*y,
                cosine*p.z+sine*(x*p.y-y*p.x)+k*z};
    }
};
} // namespace detail

// Pass the mount's pose and the two interpolated positions at the same
// partial tick. Use body yaw for a living rider, view yaw otherwise. Both
// yaw inputs are in degrees. Only direct boat riders receive the tilt.
// Set tilt=false for inherited heave alone or the special VR player pass.
inline std::optional<Transform> transform(
    FppBoatPoseV1 const& pose,Point drawRelative,Point riderWorld,Point boatWorld,
    float bodyYaw,float boatYaw,bool tilt=true
) {
    if(pose.reserved || !detail::fits(pose.y_offset) || !detail::fits(drawRelative)) return {};
    Transform out;
    out.cameraLift=pose.y_offset;
    out.matrix[13]=float(pose.y_offset);
    if(!tilt || (pose.pitch==0. && pose.roll==0.)) return out;
    if(!detail::fits(riderWorld) || !detail::fits(boatWorld) ||
       !detail::fits(pose.pitch) || !detail::fits(pose.roll) ||
       !detail::fits(bodyYaw) || !detail::fits(boatYaw)) return {};

    // OceanWorld.extractEntityOffset computes differences in double before
    // narrowing them to float. This keeps distinct seats stable far from spawn.
    Point const diff{boatWorld.x-riderWorld.x,0.375+(boatWorld.y-riderWorld.y),boatWorld.z-riderWorld.z};
    if(!detail::fits(diff)) return {};
    Point const pivot{drawRelative.x+float(diff.x),drawRelative.y+float(diff.y),drawRelative.z+float(diff.z)};
    if(!detail::fits(pivot)) return {};
    Point const anchor{float(pivot.x),float(pivot.y),float(pivot.z)};

    // Keep the v190b float PI subtraction in the yaw's degree domain.
    constexpr double radians=std::numbers::pi/180.;
    double const heading=float(-double(bodyYaw-std::numbers::pi_v<float>)*radians);
    float const yawDiff=boatYaw-bodyYaw;
    if(!std::isfinite(yawDiff)) return {};
    double const fx=std::sin(heading),fz=std::cos(heading);
    detail::Rotation const local{{0.,1.,0.},yawDiff*radians};
    detail::Rotation const pitch{{fz,0.,-fx},pose.pitch};
    detail::Rotation const roll{{fx,0.,fz},-pose.roll};
    detail::Rotation const world{{0.,1.,0.},-yawDiff*radians};
    // Java post-multiplies its pose stack. Points see the rightmost yaw first.
    auto rotate=[&](Point p){return world(roll(pitch(local(p))));};
    auto column=[&](int i,Point v) {
        out.matrix[i]=float(v.x);
        out.matrix[i+1]=float(v.y);
        out.matrix[i+2]=float(v.z);
    };
    column(0,rotate({1.,0.,0.}));
    column(4,rotate({0.,1.,0.}));
    column(8,rotate({0.,0.,1.}));
    auto const moved=rotate(anchor);
    Point const translation{anchor.x-moved.x,anchor.y-moved.y+float(pose.y_offset),anchor.z-moved.z};
    if(!detail::fits(translation)) return {};
    column(12,translation);
    return out;
}
} // namespace physics_pro::rider
