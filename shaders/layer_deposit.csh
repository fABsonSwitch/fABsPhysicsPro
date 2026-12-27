#version 430 compatibility
layout(local_size_x=8,local_size_y=8,local_size_z=1) in;
const ivec3 workGroups = ivec3(1024,1,1);
uniform sampler2D fppRippleEvents;
layout(rgba32f) uniform readonly image2D fppRippleSeen;
layout(rgba32f) uniform readonly image2D fppRippleMeta;
layout(r32i) uniform iimage2D fppRippleForce;
uniform vec3 cameraPosition;
const int N=@GRID@;
shared vec4 eventPoint;
shared vec4 eventData;
shared int row;
void main() {
    int id=int(gl_WorkGroupID.x);
    if(gl_LocalInvocationIndex==0u) {
        row=-1;
        if(imageLoad(fppRippleSeen,ivec2(id,0)).w==1.0) {
            vec4 p=texelFetch(fppRippleEvents,ivec2(id,0),0);
            vec4 x=texelFetch(fppRippleEvents,ivec2(id,1),0);
            vec4 z=texelFetch(fppRippleEvents,ivec2(id,2),0);
            float y=x.y+32.0*z.y-64.0;
            for(int i=0;i<3;++i) if(imageLoad(fppRippleMeta,ivec2(3,i)).x==y) row=i;
            vec2 local=mod(vec2(x.x,z.x)-mod(cameraPosition.xz,128.0)+64.0,128.0)-64.0;
            eventPoint=vec4(local.x,y,local.y,p.x);
            eventData=vec4(p.y,mod(p.z,4.0),0,0);
        }
    }
    barrier();
    if(row<0) return;
@PROFILE@
}
