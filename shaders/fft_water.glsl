// The atlas has one mirrored edge texel on each side for periodic filtering.
varying vec2 fppFftPoint;
const float fppFftN=@N@.0;
#define fppFftDomains (vec4(5.0,20.0,100.0,600.0)*@AREA@)
vec4 fppFftFade(vec2 point) {
    float horizontal=length(point-(cameraPosition.xz-FPP_ORIGIN));
    vec4 a=clamp(horizontal/vec4(40.0,160.0,800.0,1000.0),0.0,1.0);
    return 1.0-a*a*a;
}
vec2 fppFftTexel(vec2 uv,float layer) {
    vec2 coord=(1.0+fract(uv)*fppFftN)/(fppFftN+2.0);
    return vec2(coord.x,(coord.y+layer)*0.25);
}
#ifdef FPP_FFT_VERTEX
uniform sampler2D fppFftOffsets;
#ifdef FPP_NORMAL_FALLBACK
// A source face with no native alpha tag may receive normals, never a
// guessed water depth. Explicit shallow and sheltered faces keep their tag.
bool fppUnmarkedSource(float clearance,float y) {
    if((clearance>=0.0 && clearance<=32.0) || abs(fract(y)-0.888)>=0.05) return false;
    vec4 flags=texelFetch2D(colortex22,ivec2(3,0),0);
    return flags.w==752.0 && flags.z==1.0 && texelFetch2D(colortex22,ivec2(0),0).w==619.0;
}
#endif
vec3 fppFftVertex(vec2 p,float weight) {
    vec4 state=texelFetch2D(colortex22,ivec2(0),0);
    if(weight<=0.0 || state.w!=619.0) return vec3(0.0);
    vec4 fade=fppFftFade(p);
    vec3 offset=vec3(0.0);
    for(int i=0;i<4;++i) {
        if(fade[i]<=0.0) continue;
        vec2 uv=fppFftTexel(p/fppFftDomains[i],float(i));
        offset+=texture2DLod(fppFftOffsets,uv,0.0).xyz*fade[i];
    }
    return offset*(clamp(weight,0.0,1.0)*@HEIGHT@*@AREA@*state.z/1.45);
}
#else
uniform sampler2D fppFftNormals;
uniform sampler2D fppFftMip;
vec3 fppFftLod(vec2 uv,float layer,float level) {
    if(level<.5) return texture2DLod(fppFftNormals,fppFftTexel(uv,layer),0.0).xyz;
    float width=fppFftN*exp2(-level);
    float span=fppFftN-1.0+2.0*@LAST@.0;
    vec2 p=fract(uv)*width+1.0;
    p.y+=layer*span+fppFftN-2.0*width+2.0*(level-1.0);
    return texture2DLod(fppFftMip,p/vec2(fppFftN*.5+2.0,4.0*span),0.0).xyz;
}
vec3 fppFftTap(vec2 uv,float layer,float lod) {
    float low=floor(lod);
    vec3 first=fppFftLod(uv,layer,low);
    if(lod==low) return first;
    return mix(first,fppFftLod(uv,layer,low+1.0),lod-low);
}
// Pick the mip once for all four taps instead of repeating the choice and
// the level blend inside each of them.
vec3 fppFftSpline(vec4 at,vec2 left,float layer,float level) {
    vec3 bottom=mix(fppFftLod(at.zy,layer,level),fppFftLod(at.xy,layer,level),left.x);
    vec3 top=mix(fppFftLod(at.zw,layer,level),fppFftLod(at.xw,layer,level),left.x);
    return mix(top,bottom,left.y);
}
vec3 fppFftCubic(vec2 uv,float layer,float lod) {
    // The last level is one texel with identical wrapped neighbors.
    if(lod>=@LAST@.0) return fppFftLod(uv,layer,@LAST@.0);
    float low=floor(lod);
    vec2 q=fract(uv)*fppFftN-0.5;
    vec2 a=fract(q),b=1.0-a;
    vec2 l=b*b*b/6.0,r=a*a*a/6.0;
    vec2 left=l+(4.0-6.0*a*a+3.0*a*a*a)/6.0;
    vec4 at=vec4((floor(q)+0.5-l/left)/fppFftN,(floor(q)+1.5+r/(1.0-left))/fppFftN);
    vec3 first=fppFftSpline(at,left,layer,low);
    if(lod==low) return first;
    return mix(first,fppFftSpline(at,left,layer,low+1.0),lod-low);
}
vec3 fppFftNormal(vec2 p,float weight,out float crest) {
    crest=0.0;
    vec4 state=texelFetch2D(colortex22,ivec2(0),0);
    // The -1 sentinel must cover the entire face. Interpolation on a
    // boundary must not promote an unmeasured edge to geometric depth.
    bool normalsOnly=weight<=-0.999;
    if((weight<=0.0 && !normalsOnly) || state.w!=619.0) return vec3(0.0,1.0,0.0);
    vec4 fade=min(fppFftFade(p)+vec4(0.15,0.20,0.25,0.25),vec4(1.0));
    vec2 slope=vec2(0.0);
    for(int i=0;i<4;++i) {
        vec2 uv=p/fppFftDomains[i];
        vec2 dx=dFdx(uv)*fppFftN,dy=dFdy(uv)*fppFftN;
        float lod=clamp(.5*log2(max(1.,max(dot(dx,dx),dot(dy,dy)))),0.,@LAST@.0);
        vec3 channel=(i==0 || i==3) ? fppFftCubic(uv,float(i),lod) : fppFftTap(uv,float(i),lod);
        slope+=fade[i]*(channel.xz*2.0-1.0);
        crest+=channel.y;
    }
    crest=normalsOnly ? 0.0 : clamp(crest,0.0,1.0);
    vec2 xz=normalize(vec3(slope*(state.z/1.45),1.0)).xy;
    xz*=normalsOnly ? 0.25 : mix(0.1,1.0,clamp(weight,0.0,1.0));
    return normalize(vec3(xz.x,1.0,xz.y));
}
#endif
