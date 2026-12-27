#version 430 compatibility
layout(local_size_x=1,local_size_y=1,local_size_z=1) in;
const ivec3 workGroups = ivec3(1,1,1);
layout(rgba32f) uniform image2D fppRippleMeta;
layout(r32i) uniform readonly iimage2D fppRippleForce;
uniform int frameCounter;
uniform float frameTime;
uniform vec3 cameraPosition;
const int N = @GRID@;
void main() {
    vec4 prev=imageLoad(fppRippleMeta,ivec2(0,0));
    vec4 oldCamera=imageLoad(fppRippleMeta,ivec2(1,0));
    bool live=oldCamera.w==736.0 && oldCamera.z+1.0==float(frameCounter) && prev.z>0.0;
    bool inject=imageLoad(fppRippleForce,ivec2(0,N)).r!=0;
    float time=live ? prev.w+clamp(frameTime,0.0,5.0/60.0) : 0.0;
    int steps=min(5,int(floor(time*60.0)));
    time=max(0.0,time-float(steps)/60.0);
    int remaining=inject ? 480 : (live ? int(prev.z) : 0);
    vec2 shift=live ? cameraPosition.xz-oldCamera.xy : vec2(0.0);
    if (inject) steps=max(1,steps);
    int updates=(remaining==0) ? 0 : max(steps,int(dot(shift,shift)>1e-6));
    int first=live ? int(prev.x) : 0;
    int latest=(first+updates)%2;
    imageStore(fppRippleMeta,ivec2(0,0),vec4(latest,steps,max(0,remaining-steps),time));
    imageStore(fppRippleMeta,ivec2(1,0),vec4(cameraPosition.xz,float(frameCounter),736.0));
    imageStore(fppRippleMeta,ivec2(2,0),vec4(shift*float(N)/64.0,float(updates),live?float(first):-1.0));
}
