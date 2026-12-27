// Reconstruct the optical surface from the closest spherical cap. A missing
// neighbor is a discontinuity rather than a sample at the camera origin.
layout(r32i) uniform readonly iimage2D fppLiquidDepth;
float fppBallDepth(ivec2 p) {
    if(any(lessThan(p,ivec2(0))) || any(greaterThanEqual(p,imageSize(fppLiquidDepth)))) return 0.0;
    float v=intBitsToFloat(imageLoad(fppLiquidDepth,p).r);
    return v>0.0 ? 1.0/v : 0.0;
}
vec3 fppBallView(ivec2 p,float z) {
    vec2 ndc=(vec2(p)+0.5)*texelSize*(2.0/RENDER_SCALE)-1.0;
    vec3 ray=(gbufferProjectionInverse*vec4(ndc,0.0,1.0)).xyz;
    return ray*(z/-ray.z);
}
vec3 fppBallTangent(ivec2 p,ivec2 axis,vec3 center,float z) {
    float a=fppBallDepth(p+axis);
    float b=fppBallDepth(p-axis);
    if(a>0.0 && (b<=0.0 || abs(a-z)<=abs(b-z))) return fppBallView(p+axis,a)-center;
    return center-fppBallView(p-axis,b>0.0 ? b : z);
}
bool fppFrontBall(ivec2 p,float terrainDepth,float otherDepth,out vec3 position,out vec3 normal) {
    float z=fppBallDepth(p);
    if(!(z>0.0 && z<terrainDepth && (otherDepth<=0.0 || z<otherDepth))) return false;
    position=fppBallView(p,z);
    vec3 x=fppBallTangent(p,ivec2(1,0),position,z);
    vec3 y=fppBallTangent(p,ivec2(0,1),position,z);
    vec3 axis=cross(x,y);
    normal=dot(axis,axis)>1e-25 ? normalize(axis) : vec3(0,0,1);
    return true;
}
