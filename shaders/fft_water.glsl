// The atlas has one mirrored edge texel on each side for periodic filtering.
varying vec2 fppFftPoint;
const float fppFftN=@N@.0;
const vec4 fppFftDomains=vec4(5.0,20.0,100.0,600.0)*@AREA@;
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
vec3 fppFftVertex(vec2 p,float weight) {
    vec4 state=texelFetch2D(colortex22,ivec2(0),0);
    if(weight<=0.0 || state.w!=619.0) return vec3(0.0);
    vec4 fade=fppFftFade(p);
    vec3 offset=vec3(0.0);
    for(int i=0;i<4;++i) {
        vec2 uv=fppFftTexel(p/fppFftDomains[i],float(i));
        offset+=texture2DLod(fppFftOffsets,uv,0.0).xyz*fade[i];
    }
    return offset*(clamp(weight,0.0,1.0)*@HEIGHT@*@AREA@*state.z/1.45);
}
#else
uniform sampler2D fppFftNormals;
vec3 fppFftTap(vec2 uv,float layer) {
    return texture2DLod(fppFftNormals,fppFftTexel(uv,layer),0.0).xyz;
}
vec3 fppFftCubic(vec2 uv,float layer) {
    vec2 q=fract(uv)*fppFftN-0.5;
    vec2 a=fract(q),b=1.0-a;
    vec2 l=b*b*b/6.0,r=a*a*a/6.0;
    vec2 left=l+(4.0-6.0*a*a+3.0*a*a*a)/6.0;
    vec2 low=(floor(q)+0.5-l/left)/fppFftN;
    vec2 high=(floor(q)+1.5+r/(1.0-left))/fppFftN;
    vec3 bottom=mix(fppFftTap(vec2(high.x,low.y),layer),fppFftTap(low,layer),left.x);
    vec3 top=mix(fppFftTap(high,layer),fppFftTap(vec2(low.x,high.y),layer),left.x);
    return mix(top,bottom,left.y);
}
vec3 fppFftNormal(vec2 p,float weight,out float crest) {
    crest=0.0;
    vec4 state=texelFetch2D(colortex22,ivec2(0),0);
    if(weight<0.0 || state.w!=619.0) return vec3(0.0,1.0,0.0);
    vec4 fade=min(fppFftFade(p)+vec4(0.15,0.20,0.25,0.25),vec4(1.0));
    vec2 slope=vec2(0.0);
    for(int i=0;i<4;++i) {
        vec2 uv=p/fppFftDomains[i];
        vec3 channel=(i==0 || i==3) ? fppFftCubic(uv,float(i)) : fppFftTap(uv,float(i));
        slope+=fade[i]*(channel.xz*2.0-1.0);
        crest+=channel.y;
    }
    crest=clamp(crest,0.0,1.0);
    vec2 xz=normalize(vec3(slope*(state.z/1.45),1.0)).xy;
    xz*=mix(0.1,1.0,clamp(weight,0.0,1.0));
    return normalize(vec3(xz.x,1.0,xz.y));
}
#endif
