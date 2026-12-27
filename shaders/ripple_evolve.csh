#version 430 compatibility
layout(local_size_x=16,local_size_y=16,local_size_z=1) in;
const ivec3 workGroups = ivec3(@GROUPS@,@GROUPS@,1);
const int N = @GRID@;
const int stageIndex = @STAGE@;
layout(rgba32f) uniform readonly image2D fppRippleMeta;
layout(r32i) uniform readonly iimage2D fppRippleForce;
layout(rg16f) uniform image2D fppRippleA;
layout(rg16f) uniform image2D fppRippleB;

vec2 history(ivec2 p,bool b) {
    return b ? imageLoad(fppRippleB,p).rg : imageLoad(fppRippleA,p).rg;
}
vec2 sampleOld(vec2 p,bool b,bool reset) {
    if(reset || any(lessThan(p,vec2(-0.5))) || any(greaterThan(p,vec2(float(N)-0.5)))) return vec2(0.0);
    p=clamp(p,vec2(0.0),vec2(float(N-1)));
    ivec2 a=ivec2(floor(p));
    vec2 f=fract(p);
    if(all(equal(f,vec2(0.0)))) return history(a,b);
    ivec2 c=min(a+1,ivec2(N-1));
    return mix(mix(history(a,b),history(ivec2(c.x,a.y),b),f.x),
               mix(history(ivec2(a.x,c.y),b),history(c,b),f.x),f.y);
}
void main() {
    vec4 schedule=imageLoad(fppRippleMeta,ivec2(2,0));
    if(stageIndex>=int(schedule.z)) return;
    bool stepTime=imageLoad(fppRippleMeta,ivec2(0,0)).y>0.0;
    bool reset=stageIndex==0 && schedule.w<0.0;
    bool b=((max(int(schedule.w),0)+stageIndex)%2)!=0;
    ivec2 cell=ivec2(gl_GlobalInvocationID.xy);
    vec2 p=vec2(cell)+(stageIndex==0 ? schedule.xy : vec2(0.0));
    vec2 old=sampleOld(p,b,reset);
    vec2 nextState=old;
    if(stepTime) {
        float sum=sampleOld(p+vec2(1,0),b,reset).x+sampleOld(p-vec2(1,0),b,reset).x+
                  sampleOld(p+vec2(0,1),b,reset).x+sampleOld(p-vec2(0,1),b,reset).x;
        float inputForce=stageIndex==0 ? float(imageLoad(fppRippleForce,cell).x)/65536.0 : 0.0;
        float ratio=(5.0/60.0)*float(N)/64.0;
        float h=(2.0*old.x-old.y)*0.991+(sum-4.0*old.x)*min(0.48,ratio*ratio)+inputForce*1.35;
        nextState=vec2(h,old.x);
    }
    vec2 edge=min(vec2(cell)+0.5,vec2(N)-vec2(cell)-0.5)/float(N);
    nextState*=smoothstep(0.0,0.045,min(edge.x,edge.y));
    if(b) imageStore(fppRippleA,cell,vec4(nextState,0,0));
    else imageStore(fppRippleB,cell,vec4(nextState,0,0));
}
