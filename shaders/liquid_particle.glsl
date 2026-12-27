// Shared by the Overworld textured and textured_lit stages.
#ifdef FPP_LIQUID_VERTEX
out vec4 fppLiquidBall;
void fppReadBall() {
    fppLiquidBall=vec4(0.0);
    vec4 key=floor(gl_Color*255.0+0.5);
    if(any(notEqual(key,vec4(106,177,219,64)))) return;
    vec2 uv=gl_MultiTexCoord0.xy*2048.0;
    vec2 pixel=floor(uv+0.5);
    float code=floor(0.5*pixel.x);
    vec2 corner=pixel-vec2(2.0*code,1728.0);
    if(code<1.0 || code>832.0 || corner.y<0.0 || corner.y>1.0 ||
       any(greaterThan(abs(pixel-uv),vec2(0.16)))) return;
    float depth=-(gl_ModelViewMatrix*gl_Vertex).z;
    fppLiquidBall=vec4(corner*2.0-1.0,depth,code/2048.0);
}
#else
in vec4 fppLiquidBall;
layout(r32i) uniform iimage2D fppLiquidDepth;
void fppStoreBall() {
    if(fppLiquidBall.w<=0.0) return;
    ivec2 p=ivec2(gl_FragCoord.xy);
    float z2=1.0-dot(fppLiquidBall.xy,fppLiquidBall.xy);
    if(z2>0.0 && all(lessThan(p,imageSize(fppLiquidDepth)))) {
        float front=fppLiquidBall.z-fppLiquidBall.w*sqrt(z2);
        // Positive reciprocal depths sort in signed integer bit order.
        if(front>0.001) imageAtomicMax(fppLiquidDepth,p,floatBitsToInt(1.0/front));
    }
    discard;
}
#endif
