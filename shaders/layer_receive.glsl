layout(rgba32f) uniform writeonly image2D fppRippleInbox;
uniform int frameCounter;
bool fppReceiveRipple() {
    vec4 code=floor(gl_Color*255.0+0.5);
    if(code.r!=251.0 || code.g<134.0 || code.g>138.0 || code.a<128.0) return false;
    vec2 scaled=gl_MultiTexCoord0.xy*2048.0;
    vec2 pixel=floor(scaled+0.5);
    vec2 cell=floor(pixel*0.5);
    vec2 corner=pixel-2.0*cell;
    if(any(lessThan(cell,vec2(0))) || any(greaterThan(cell,vec2(1023))) ||
       any(greaterThan(abs(scaled-pixel),vec2(0.16))) || floor(cell.x/512.0)!=mod(code.a,2.0)) return false;
    if(corner.x<0.5 && corner.y<0.5) {
        float stamp=float(frameCounter)+1.0;
        int row=int(max(0.0,code.g-136.0));
        vec4 data=vec4(cell.y/64.0,-code.b/255.0,code.a*4.0+code.g-134.0,stamp);
        if(row!=0) {
            float value=code.b*1024.0+cell.y;
            data=vec4(mod(value,8192.0)/64.0,floor(value/8192.0),code.a,stamp);
        }
        imageStore(fppRippleInbox,ivec2(int(cell.x),row),data);
    }
    return true;
}
