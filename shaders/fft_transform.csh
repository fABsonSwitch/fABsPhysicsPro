#version 430 compatibility
// One workgroup transforms a whole line of one cascade. Both passes share
// the same radix-2 butterfly. Only the horizontal pass generates the spectrum.
#define FPP_ROW @ROW@
layout(local_size_x=@N@,local_size_y=1,local_size_z=1) in;
const ivec3 workGroups = ivec3(@LINES@,1,1);
const int N=@N@;
const float tau=6.283185307179586;
const vec4 lengths=vec4(5,20,100,600);
shared vec4 sxz[N];
shared vec2 sy[N];

#if FPP_ROW
uniform sampler2D colortex22;
#ifdef FPP_WIND
uniform sampler2D fppWindHeading;
uniform int frameCounter;
#endif
layout(rgba32f) uniform writeonly image2D fppFftXZ;
layout(rg32f) uniform writeonly image2D fppFftY;
float uniform01(inout uint seed) {
    seed^=seed<<13u;
    seed^=seed>>17u;
    seed^=seed<<5u;
    return float(seed)*(1.0/4294967296.0);
}
float gaussian(inout uint seed) {
    float radius=sqrt(-2.0*log(max(0.000001,uniform01(seed))));
    return radius*cos(tau*uniform01(seed));
}
void mode(ivec2 cell,int layer,out vec4 xz,out vec2 y) {
    xz=vec4(0);
    y=vec2(0);
    vec2 index=vec2(cell)-float(N/2);
    if(dot(index,index)==0.0) return;
    vec4 clockState=texelFetch(colortex22,ivec2(0),0);
    if(clockState.w!=619.0) return;
    float phaseTime=1.5*(clockState.x+clockState.y*texelFetch(colortex22,ivec2(1,0),0).z*(0.77*@SPEED@));
    float interval=tau/lengths[layer];
    vec2 k=index*interval;
    float magnitude=length(k);
    float omega=sqrt(9.81*magnitude);
    float peak=0.87*9.81/(7.3*1.45);
    float energy=(0.0081*9.81*9.81)*exp(-1.291*pow(peak/omega,4.0))/pow(omega,5.0);
    float variance=energy*interval*interval*9.81/(omega*magnitude);
    vec2 wind=vec2(@COS@,@SIN@);
#ifdef FPP_WIND
    vec4 message=texelFetch(fppWindHeading,ivec2(0),0);
    float age=float(frameCounter)-message.y;
    if(message.w==731.0 && message.x>=0.0 && message.x<360.0 && age>=0.0 && age<600.0) {
        float theta=radians(message.x);
        wind=vec2(cos(theta),sin(theta));
    }
#endif
    float cosine=dot(k,wind)/magnitude;
    float spread=vec4(0.5,0.25,0.096,0.096)[layer];
    float forward=0.63661977236*(1.0-spread)*cosine*cosine;
    vec2 weights=vec2(0.33661977236*spread);
    if(cosine>0.0) weights.x+=forward;
    if(cosine<0.0) weights.y+=forward;
    uint id=uint(cell.y*N+cell.x);
    uint seed=(id^61u)^(id>>16u);
    seed*=9u;
    seed^=seed>>4u;
    seed*=0x27d4eb2du;
    seed^=seed>>15u;
    float a=gaussian(seed)*sqrt(variance*weights.x);
    float b=gaussian(seed)*sqrt(variance*weights.y);
    float p=tau*uniform01(seed);
    float q=tau*uniform01(seed);
    float w=omega*phaseTime;
    vec2 h0=a*vec2(cos(p),-sin(p));
    vec2 h1=b*vec2(cos(q),-sin(q));
    vec2 h=(h0+h1)*cos(w)+(h1.yx-h0.yx)*vec2(-1.0,1.0)*sin(w);
    vec2 direction=k/(magnitude+0.00001);
    xz=-h.yxyx*direction.xxyy;
    y=vec2(h.x,-h.y);
}
#else
layout(rgba32f) uniform readonly image2D fppFftXZ;
layout(rg32f) uniform readonly image2D fppFftY;
layout(rgba16f) uniform writeonly image2D fppFftPosition;
#endif

void main() {
    int lane=int(gl_LocalInvocationID.x),line=int(gl_WorkGroupID.x);
    int layer=line/N, row=line%N;
    int rev=int(bitfieldReverse(uint(lane))>>@SHIFT@u);
    vec4 inputXZ;
    vec2 inputY;
#if FPP_ROW
    mode(ivec2(lane,row),layer,inputXZ,inputY);
#else
    ivec2 inputCell=ivec2(row,layer*N+lane);
    inputXZ=imageLoad(fppFftXZ,inputCell);
    inputY=imageLoad(fppFftY,inputCell).xy;
#endif
    sxz[rev]=inputXZ;
    sy[rev]=inputY;
    barrier();
    for(int span=1;span<N;span*=2) {
        if(lane<N/2) {
            int offset=lane%span;
            int left=2*(lane-offset)+offset;
            int right=left+span;
            float angle=-0.5*tau*float(offset)/float(span);
            float c=cos(angle),s=sin(angle);
            vec4 a=sxz[left],b=sxz[right];
            vec2 u=sy[left],v=sy[right];
            b=b*c+b.yxwz*vec4(-s,s,-s,s);
            v=v*c+v.yx*vec2(-s,s);
            sxz[left]=a+b; sxz[right]=a-b;
            sy[left]=u+v; sy[right]=u-v;
        }
        barrier();
    }
#if FPP_ROW
    imageStore(fppFftXZ,ivec2(lane,line),sxz[lane]);
    imageStore(fppFftY,ivec2(lane,line),vec4(sy[lane],0,0));
#else
    float scale=vec4(0.5,0.5,0.6,0.9)[layer];
    float signBit=((row+lane)&1)==0 ? 1.0 : -1.0;
    vec4 displacement=vec4(signBit*vec3(sxz[lane].x,sy[lane].x*scale,sxz[lane].z),1.0);
    ivec2 at=ivec2(row+1,layer*(N+2)+lane+1);
    int dx=row==0 ? N : (row==N-1 ? -N : 0);
    int dz=lane==0 ? N : (lane==N-1 ? -N : 0);
    imageStore(fppFftPosition,at,displacement);
    if(dx!=0) imageStore(fppFftPosition,at+ivec2(dx,0),displacement);
    if(dz!=0) imageStore(fppFftPosition,at+ivec2(0,dz),displacement);
    if(dx*dz!=0) imageStore(fppFftPosition,at+ivec2(dx,dz),displacement);
#endif
}
