#version 430 compatibility
layout(local_size_x=16,local_size_y=16) in;
const vec2 workGroupsRender = vec2(1.0,1.0);
uniform mat4 gbufferProjection;
layout(r32i) uniform readonly iimage2D @SOURCE@;
layout(r32i) uniform writeonly iimage2D @TARGET@;
const ivec2 axis=ivec2(@AXIS@);
const float particleSize=@RADIUS@;
shared uint live;
// 16 scanlines, each with 64 samples of padding on either end.
// Keep adjacent X invocations in adjacent banks in both orientations.
shared float tile[144*16];
const int stepIndex=axis.x==1 ? 1 : 16;
float reciprocal(ivec2 p) {
    ivec2 last=imageSize(@SOURCE@)-1;
    return intBitsToFloat(imageLoad(@SOURCE@,clamp(p,ivec2(0),last)).x);
}
// Perspective depth is affine in inverse distance. Average the reciprocal
// directly, retaining the physical distance for the edge-aware weights.
float filterDepth(int index,float center) {
    float sigma=max(0.025,3.2*particleSize);
    if(center>0.0) {
        float projected=abs(float(imageSize(@SOURCE@).x)*gbufferProjection[1].y*particleSize);
        int taps=int(clamp(round(projected*0.5*min(1000.0,center)),2.0,64.0));
        float spatial=max(1.0,float(taps)/3.0);
        float weighted=0.0,weights=0.0;
        for(int i=-taps;i<=taps;++i) {
            float d=tile[index+stepIndex*i];
            if(d>0.0) {
                vec2 v=vec2(float(i)/spatial,(1.0/d-1.0/center)/sigma);
                float w=exp(-0.5*dot(v,v));
                weighted+=w*d;
                weights+=w;
            }
        }
        return weighted/weights;
    }
    // Empty pixels use a separate eight-pixel search. Where two sides
    // disagree, leave the gap intact instead of bridging different layers.
    int l=0,r=0,n=0;
    float a=0.0,b=0.0;
    for(int i=1;i<=8;++i) {
        float before=tile[index-stepIndex*i],after=tile[index+stepIndex*i];
        if(before>0.0) {++n; if(l==0) {l=i;a=before;}}
        if(after>0.0) {++n; if(r==0) {r=i;b=after;}}
    }
    if(l>0 && r>0 && n>=3) {
        if(l+r<=9 && abs(1.0/a-1.0/b)<2.5*sigma)
            return (float(r)*a+float(l)*b)/float(l+r);
    } else if(n>=2) {
        if(l>0 && l<=2) return a;
        if(r>0 && r<=2) return b;
    }
    return 0.0;
}
void main() {
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(gl_LocalInvocationIndex==0u) live=0u;
    barrier();
    // Every tile and its 8-pixel empty-center halo fit two shifted reads.
    if(reciprocal(p-8*axis)>0.0 || reciprocal(p+8*axis)>0.0) atomicOr(live,1u);
    barrier();
    if(live==0u) return; // both custom images clear at the start of each frame
    ivec2 local=ivec2(gl_LocalInvocationID.xy);
    int index=local.x+local.y*(axis.x==1 ? 144 : 16)+64*stepIndex;
    for(int i=-64;i<=64;i+=16)
        tile[index+i*stepIndex]=reciprocal(p+i*axis);
    barrier();
    if(any(greaterThanEqual(p,imageSize(@SOURCE@)))) return;
    float filtered=filterDepth(index,tile[index]);
    imageStore(@TARGET@,p,ivec4(floatBitsToInt(filtered),0,0,0));
}
