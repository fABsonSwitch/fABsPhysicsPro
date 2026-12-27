#version 430 compatibility
// Validate independent inbox slots in parallel, then resolve accepted slots in original order.
layout(local_size_x=128,local_size_y=1,local_size_z=1) in;
const ivec3 workGroups = ivec3(1,1,1);
layout(rgba32f) uniform image2D fppRippleSeen;
layout(rgba32f) uniform image2D fppRippleMeta;
uniform sampler2D fppRippleEvents;
uniform vec3 cameraPosition;
uniform float frameTime;
uniform int frameCounter;
const int N=@GRID@;
const float absent=-1024.0;
float distanceToSurface(float y) {return abs(cameraPosition.y-(y+0.8888888));}
shared uint fppPackets[32];
shared float fppHeights[1024];
void main() {
    int lane=int(gl_LocalInvocationIndex);
    if(lane<32) fppPackets[lane]=0u;
    barrier();
    float stamp=float(frameCounter)+1.0;
    for(int slot=lane;slot<1024;slot+=128) {
        ivec2 addr=ivec2(slot,0);
        vec4 p=texelFetch(fppRippleEvents,addr,0);
        vec4 seen=imageLoad(fppRippleSeen,addr);
        imageStore(fppRippleSeen,addr,vec4(seen.xyz,0.0));
        float serial=floor(p.z/4.0);
        if(!(p.w>0.0 && p.w<=stamp && stamp-p.w<=1.0 && serial>=128.0 && serial<=255.0 &&
             mod(p.z,4.0)<=2.0 && p.x>0.0 && p.x<16.0 && p.y<0.0 && p.y>=-1.0)) continue;
        if(seen.z==734.0 && seen.x==serial && stamp>=seen.y && stamp-seen.y<120.0) continue;
        vec4 x=texelFetch(fppRippleEvents,ivec2(slot,1),0);
        vec4 z=texelFetch(fppRippleEvents,ivec2(slot,2),0);
        if(x.w!=p.w || z.w!=p.w || x.z!=serial || z.z!=serial) continue;
        float y=x.y+32.0*z.y-64.0;
        vec2 local=mod(vec2(x.x,z.x)-mod(cameraPosition.xz,128.0)+64.0,128.0)-64.0;
        if(!(y>=-64.0 && y<=319.0 && all(lessThan(abs(local),vec2(32.0+p.x))))) continue;
        imageStore(fppRippleSeen,addr,vec4(serial,stamp,734.0,1.0));
        fppHeights[slot]=y;
        atomicOr(fppPackets[slot>>5],1u<<(slot&31));
    }
    barrier();
    if(lane!=0) return;
    vec3 layers=vec3(absent);
    vec3 initial=vec3(absent);
    bvec3 injected=bvec3(false);

    for(int i=0;i<3;++i) {
        vec4 prev=imageLoad(fppRippleMeta,ivec2(0,i));
        vec4 cam=imageLoad(fppRippleMeta,ivec2(1,i));
        float y=imageLoad(fppRippleMeta,ivec2(3,i)).x;
        if(cam.w==736.0 && cam.z+2.0==stamp && prev.z>0.0 && y>=-64.0 && y<=319.0) {
            initial[i]=y;
            layers[i]=y;
        }
    }
    for(int word=0;word<32;++word) {
        uint bits=fppPackets[word];
        while(bits!=0u) {
            int slot=32*word+findLSB(bits);
            bits&=bits-1u;
            float y=fppHeights[slot];
            int same=-1,empty=-1,farIndex=0;
            for(int j=0;j<3;++j) {
                if(layers[j]==y) same=j;
                if(empty<0 && layers[j]==absent) empty=j;
                if(distanceToSurface(layers[j])>distanceToSurface(layers[farIndex])) farIndex=j;
            }
            int useSlot=same>=0 ? same : empty;
            if(useSlot<0 && distanceToSurface(y)<distanceToSurface(layers[farIndex])) useSlot=farIndex;
            if(useSlot>=0) {layers[useSlot]=y;injected[useSlot]=true;}
        }
    }
    for(int i=0;i<3;++i) {
        bool live=layers[i]!=absent && layers[i]==initial[i];
        vec4 old=imageLoad(fppRippleMeta,ivec2(0,i));
        vec4 prev=imageLoad(fppRippleMeta,ivec2(1,i));
        float time=live ? old.w+clamp(frameTime,0.0,5.0/60.0) : 0.0;
        int steps=min(5,int(floor(time*60.0)));
        time=max(0.0,time-float(steps)/60.0);
        int remaining=injected[i] ? 480 : (live ? int(old.z) : 0);
        if(injected[i]) steps=max(1,steps);
        vec2 shift=live ? cameraPosition.xz-prev.xy : vec2(0.0);
        int count=remaining==0 ? 0 : max(steps,int(dot(shift,shift)>1.e-6));
        int first=live ? int(old.x) : 0;
        imageStore(fppRippleMeta,ivec2(0,i),vec4((first+count)%2,steps,max(0,remaining-steps),time));
        imageStore(fppRippleMeta,ivec2(1,i),vec4(cameraPosition.xz,float(frameCounter),736.0));
        imageStore(fppRippleMeta,ivec2(2,i),vec4(shift*(float(N)/64.0),float(count),live?float(first):-1.0));
        imageStore(fppRippleMeta,ivec2(3,i),vec4(layers[i],0,0,0));
    }
}
