uniform sampler2D fppRippleClock;
uniform sampler2D fppRippleFirst;
uniform sampler2D fppRippleSecond;
varying float fppRippleLayer;
const float fppRippleSize = @GRID@.0;
const float fppRippleY = @LAYER@ + 0.888888889;

float fppRippleRaw(vec2 uv,float selector) {
    if(any(lessThan(uv,vec2(0.0))) || any(greaterThan(uv,vec2(1.0)))) return 0.0;
    float edge=min(min(uv.x,uv.y),min(1.0-uv.x,1.0-uv.y));
    float h=selector<0.5 ? texture2D(fppRippleFirst,uv).x : texture2D(fppRippleSecond,uv).x;
    return h*smoothstep(0.0,0.035,edge);
}
bool fppRippleLive(out float selector) {
    vec4 state=texelFetch2D(fppRippleClock,ivec2(0,0),0);
    vec4 stamp=texelFetch2D(fppRippleClock,ivec2(1,0),0);
    selector=state.x;
    return state.z>0.0 && state.z<=480.0 && stamp.w==736.0;
}
float fppRippleHeight(vec2 relativeXZ) {
    float selector;
    if(!fppRippleLive(selector)) return 0.0;
    return 0.01*fppRippleRaw(relativeXZ/64.0+0.5,selector);
}
vec3 fppRippleNormal(vec2 relativeXZ,vec3 normalIn) {
    float selector;
    if(!fppRippleLive(selector)) return normalIn;
    vec2 uv=relativeXZ/64.0+0.5;
    vec2 dx=vec2(1.0/fppRippleSize,0.0);
    if(any(greaterThan(abs(uv-0.5),vec2(0.5+dx.x)))) return normalIn;
    float c=fppRippleRaw(uv,selector);
    float l=fppRippleRaw(uv-dx,selector);
    float r=fppRippleRaw(uv+dx,selector);
    float t=fppRippleRaw(uv-dx.yx,selector);
    float b=fppRippleRaw(uv+dx.yx,selector);
    float flux=abs(c)+abs(l)+abs(r)+abs(t)+abs(b);
    float mixWeight=0.32*smoothstep(0.006,0.10,flux);
    vec2 slope=normalIn.xz/max(normalIn.y,0.001)+vec2(l-r,t-b)*(0.042*mixWeight*fppRippleSize/128.0);
    return normalize(vec3(slope.x,1.0,slope.y));
}
