#version 430 compatibility
// Each event owns one work group. Integer atomics add overlapping impulses.
layout(local_size_x=8, local_size_y=8, local_size_z=1) in;
const ivec3 workGroups = ivec3(1024,1,1);
uniform sampler2D fppRippleEvents;
uniform sampler2D colortex22;
layout(rgba32f) uniform image2D fppRippleSeen;
layout(r32i) uniform iimage2D fppRippleForce;
uniform int frameCounter;
uniform vec3 cameraPosition;
const int N = @GRID@;
const float layerY = @LAYER@;
shared vec4 eventPoint;
shared vec4 eventData;
shared uint accepted;

void main() {
    int id = int(gl_WorkGroupID.x);
    if (gl_LocalInvocationIndex == 0u) {
        accepted = 0u;
        vec4 p = texelFetch(fppRippleEvents, ivec2(id,0),0);
        vec4 d = texelFetch(fppRippleEvents, ivec2(id,1),0);
        vec4 old = imageLoad(fppRippleSeen,ivec2(id,0));
        float age = float(frameCounter)+1.0-d.w;
        bool repeated = old.z == 734.0 && old.x == d.z &&
            float(frameCounter)>=old.y && float(frameCounter)-old.y<120.0;
        bool activeMarker = age>=0.0 && age<=1.0 && d.z>=128.0 && d.z<=255.0 &&
            d.x<0.0 && d.x>=-1.0 && d.y>=0.0 && d.y<=2.0 && d.y==floor(d.y);
        vec4 sea=texelFetch(colortex22,ivec2(0,0),0);
        if (activeMarker && !repeated && sea.w==127.0 && abs(p.y-layerY)<=2.0+6.5*sea.z &&
            p.w>0.0 && p.w<=16.0 && all(lessThan(abs(p.xz-cameraPosition.xz),vec2(32.0+p.w)))) {
            imageStore(fppRippleSeen,ivec2(id,0),vec4(d.z,float(frameCounter),734.0,0.0));
            imageAtomicMax(fppRippleForce,ivec2(0,N),1);
            eventPoint=p;
            eventData=d;
            accepted=1u;
        }
    }
    barrier();
    if (accepted==0u) return;
    float scale=float(N)/64.0;
    vec2 center=(eventPoint.xz-cameraPosition.xz+vec2(32.0))*scale;
    float radius=eventPoint.w*scale;
    ivec2 lo=max(ivec2(0),ivec2(floor(center-radius)));
    ivec2 hi=min(ivec2(N-1),ivec2(floor(center+radius)));
    float spread=eventData.y==1.0 ? 0.2 : (eventData.y==2.0 ? 0.38 : 0.28);
    float width=eventData.y==1.0 ? 0.25 : (eventData.y==2.0 ? 0.64 : 0.42);
    for (int y=lo.y+int(gl_LocalInvocationID.y);y<=hi.y;y+=8) {
        for (int x=lo.x+int(gl_LocalInvocationID.x);x<=hi.x;x+=8) {
            float d=length(vec2(x,y)+vec2(0.5)-center)/radius;
            if (d>1.0) continue;
            float ring=d-width;
            float pressure=exp(-d*d/spread)-0.58*exp(-ring*ring/(0.35*spread));
            if (eventData.y!=0.0) pressure*=smoothstep(0.0,1.0,1.0-d);
            if (eventData.y==2.0) pressure*=1.15;
            imageAtomicAdd(fppRippleForce,ivec2(x,y),int(round(pressure*eventData.x*65536.0)));
        }
    }
}
