#pragma once
#include "Cloth.h"
#include <string_view>

namespace physics_pro::cloth {
// First cube of each standard player part, in blocks from its pivot. Y points
// down. Arms start two pixels above the shoulder pivot and sit one outwards.
// Slim arms differ on the outer side only, which no back piece reaches.
inline Box playerBox(std::string_view part) {
    if(part=="head") return {{-.25,-.5,-.25},{.25,0.,.25}};
    if(part=="body") return {{-.25,0.,-.125},{.25,.75,.125}};
    if(part=="right_arm") return {{-.1875,-.125,-.125},{.0625,.625,.125}};
    if(part=="left_arm") return {{-.0625,-.125,-.125},{.1875,.625,.125}};
    return {{-.125,0.,-.125},{.125,.75,.125}};
}
// Imported arm pieces use the Java HumanoidModel shoulder frame. Epic
// Fight's jointed arm rotates about the centre of the upper arm instead.
// Apply this in arm-local space, including any current pose and scale.
inline Pose armAttachment(Pose pose,std::string_view part,Vec restPixels) {
    double const side=part=="right_arm"?-1.:part=="left_arm"?1.:0.;
    if(!side || !(std::abs(restPixels.x-6.*side)<.002 &&
                  std::abs(restPixels.y+1.70317)<.002 &&
                  std::abs(restPixels.z+.01514)<.002)) return pose;
    pose.origin=pose.apply(Vec{5.*side-restPixels.x,2.+restPixels.y,0.}*(1./16.));
    return pose;
}
// ModelPartConstraint drops a simulation when a pin moves further than this
// at once. Long falls and dives reach 3.92 blocks per tick and must not.
inline bool detached(Vec before,Vec now) {
    return !((now-before).sq()<=1000.);
}
} // namespace physics_pro::cloth
