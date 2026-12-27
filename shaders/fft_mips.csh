#version 430 compatibility
// Reduce each cascade independently. All four sides repeat, including corners.
layout(local_size_x=16,local_size_y=16,local_size_z=1) in;
const ivec3 workGroups = ivec3(@TILES@,@TILE_ROWS@,1);
const int N=@N@;
const int first=@ROW@;
const int side=N>>first;
const int span=N-1+2*@LAST@;
layout(rgba16f) uniform readonly image2D fppFftSurface;
layout(rgba16f) uniform image2D fppFftPyramid;
shared vec3 cells[256];

ivec2 base(int layer,int level) {
    return ivec2(1,1+layer*span+N-(N>>(level-1))+2*(level-1));
}
void main() {
    ivec2 tile=ivec2(gl_WorkGroupID.xy);
    int layer=tile.y/@TILES@;
    tile.y%=@TILES@;
    ivec2 local=ivec2(gl_LocalInvocationID.xy);
    int i=local.x+local.y*16;
    ivec2 at=tile*16+local;
    vec3 tap=vec3(0.0);
    if(all(lessThan(at,ivec2(side)))) {
#if @ROW@ == 0
        tap=imageLoad(fppFftSurface,at+ivec2(1,1+layer*(N+2))).xyz;
#else
        tap=imageLoad(fppFftPyramid,at+base(layer,first)).xyz;
#endif
    }
    cells[i]=tap;
    for(int k=1;k<=min(4,@LAST@-first);k++) {
        barrier();
        int halfStep=1<<(k-1);
        if(any(greaterThanEqual(at,ivec2(side))) || any(notEqual(at&ivec2((1<<k)-1),ivec2(0)))) continue;
        vec3 avg=(cells[i]+cells[i+halfStep]+cells[i+16*halfStep]+cells[i+17*halfStep])*.25;
        cells[i]=avg;
        int width=side>>k;
        ivec2 p=at>>k;
        ivec2 dest=base(layer,first+k)+p;
        // A 1x1 level needs both borders on each axis.
        for(int y=(p.y==width-1?-1:0);y<=(p.y==0?1:0);++y)
        for(int x=(p.x==width-1?-1:0);x<=(p.x==0?1:0);++x)
            imageStore(fppFftPyramid,dest+ivec2(x,y)*width,vec4(avg,1.));
    }
}
