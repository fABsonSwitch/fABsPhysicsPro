// Local v190b foam texture. The exporter omits this entire include without a JAR.
uniform sampler2D fppFftFoam;
vec2 fppFftGradient(ivec2 cell) {
    uint state=uint(cell.x)+11111u*uint(cell.y);
    state^=state<<13u;
    state=1376312589u+state*(789221u+15731u*state*state);
    float angle=float(state>>16u);
    if(angle>=32768.0) angle-=65536.0;
    return vec2(cos(angle),sin(angle));
}
float fppFftNoise(vec2 p) {
    vec2 offset=fract(p);
    vec2 w=offset*offset*(3.0-2.0*offset);
    ivec2 cell=ivec2(floor(p));
    vec2 values=vec2(0);
    for(int k=0;k<2;++k) {
        vec2 f=offset-vec2(0,k);
        float a=dot(fppFftGradient(cell+ivec2(0,k)),f);
        float b=dot(fppFftGradient(cell+ivec2(1,k)),f-vec2(1,0));
        values[k]=mix(a,b,w.x);
    }
    return mix(values.x,values.y,w.y);
}
vec2 fppFftJitter(vec2 v) {
    vec2 h=vec2(dot(v,vec2(127.1,311.7)),dot(v,vec2(269.5,183.3)));
    h-=3.14159*sign(h)*floor(abs(h)/3.14159);
    return fract(43758.5453*sin(h));
}
float fppFftBubble(vec2 uv,vec2 cell,vec2 dx,vec2 dy) {
    return textureGrad(fppFftFoam,uv+fppFftJitter(cell),dx,dy).r;
}
float fppFftPattern(vec2 uv,vec2 dx,vec2 dy) {
    vec2 triangle=3.464*vec2(uv.x,1.15470054*uv.y-0.57735027*uv.x);
    vec2 cell=floor(triangle),f=fract(triangle);
    float center=1.0-f.x-f.y;
    vec2 nearestCorner=center>=0.0 ? cell : cell+1.0;
    vec2 edgeWeights=center>=0.0 ? f : 1.0-f.yx;
    return abs(center)*fppFftBubble(uv,nearestCorner,dx,dy)+
        edgeWeights.x*fppFftBubble(uv,cell+vec2(1,0),dx,dy)+
        edgeWeights.y*fppFftBubble(uv,cell+vec2(0,1),dx,dy);
}
float fppFftCoverage(vec2 point,float history,float depth) {
    // Measure the continuous surface before branching or randomizing the
    // texture origin. Tile boundaries must not force a coarser mip.
    vec2 uv=point*0.05;
    vec2 dx=dFdx(uv),dy=dFdy(uv);
    if(depth<=0.0 || history<=0.0) return 0.0;
    vec4 clockState=texelFetch2D(colortex22,ivec2(0),0);
    float seconds=clockState.x+clockState.y*texelFetch2D(colortex22,ivec2(1,0),0).z*(0.77*@SPEED@);
    float a=fppFftNoise(point*0.026+0.06*seconds);
    float b=fppFftNoise(point*0.024-0.07*seconds-40.0);
    float clear=1.0-clamp(0.75*max(a,b),0.0,1.0);
    float noise=min(1.0,0.1+pow(clear,5.0));
    float amount=clamp(history*(1.35*1.25*@FOAM_AMOUNT@)*noise,0.0,1.0);
    float bubbles=pow(max(fppFftPattern(uv,dx,dy),0.0),2.25);
    return clamp(bubbles+sqrt(amount)-1.0,0.0,1.0)*@FOAM_OPACITY@*clamp(depth,0.0,1.0);
}
