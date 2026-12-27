#version 430 compatibility
layout(local_size_x=16,local_size_y=16,local_size_z=1) in;
const ivec3 workGroups = ivec3(@GROUPS@,@ROWS@,1);
const int N=@N@;
layout(rgba16f) uniform readonly image2D fppFftPosition;
layout(rgba16f) uniform image2D fppFftSurface;
uniform int frameCounter;

vec3 at(int layer,ivec2 cell) {
    ivec2 pixel=(cell & ivec2(N-1))+ivec2(1,1+layer*(N+2));
    return imageLoad(fppFftPosition,pixel).xyz;
}
// The 16x16 group needs four neighboring offsets for each cell. Evaluate
// the horizontal part of the broadest cascade only once per shared sample.
// The extra two columns cover dx, the five rows cover dz and the cubic halo.
shared vec3 horizontal[18*21];
void prepareRows(ivec2 cell) {
    ivec2 origin=cell-ivec2(gl_LocalInvocationID.xy);
    for(int k=int(gl_LocalInvocationIndex);k<18*21;k+=256) {
        ivec2 p=origin+ivec2(k%18-1,k/18-3);
        vec3 inner=at(3,p-ivec2(1,0))+at(3,p);
        vec3 outer=at(3,p-ivec2(2,0))+at(3,p+ivec2(1,0));
        horizontal[k]=outer+23.0*inner;
    }
}
vec3 offsetAt(int layer,ivec2 cell) {
    if(layer!=3) return at(layer,cell);
    ivec2 local=cell-ivec2(gl_WorkGroupID.xy)*16+ivec2(1,3*N+3);
    int base=local.y*18+local.x;
    vec3 value=vec3(0);
    for(int j=-2;j<=1;++j)
        value+=horizontal[base+18*j]*((j==-1 || j==0) ? 23.0 : 1.0);
    return value/2304.0;
}
void main() {
    ivec2 id=ivec2(gl_GlobalInvocationID.xy);
    int layer=id.y/N;
    ivec2 cell=ivec2(id.x,id.y%N);
    // N is a multiple of 16, so every lane takes the same branch.
    if(int(gl_WorkGroupID.y)>=3*(N/16)) {
        prepareRows(cell);
        barrier();
    }
    float patchSize=vec4(5,20,100,600)[layer];
    vec3 dx=(offsetAt(layer,cell+ivec2(1,0))-offsetAt(layer,cell-ivec2(1,0)))/patchSize;
    vec3 dz=(offsetAt(layer,cell+ivec2(0,1))-offsetAt(layer,cell-ivec2(0,1)))/patchSize;
    float stepSize=2.0/float(N);
    vec3 axis=cross(dz+vec3(0,0,stepSize),dx+vec3(stepSize,0,0));
    float flatArea=stepSize*stepSize;
    vec3 normal=dot(axis,axis)>flatArea*flatArea*0.000001 ?
        normalize(axis)*(axis.y<0.0 ? -1.0 : 1.0) : vec3(0,1,0);
    ivec2 pixel=cell+ivec2(1,layer*(N+2)+1);
    float foam=0.0;
    if(layer>0) {
        vec4 previous=imageLoad(fppFftSurface,pixel);
        float old=(frameCounter>0 && previous.a==913.0 && previous.y>=0.0 && previous.y<=1.0) ? previous.y : 0.0;
        dx*=3.0*float(N);
        dz*=3.0*float(N);
        float fold=(1.0+dx.x)*(1.0+dz.z)-dx.z*dz.x;
        if(layer==1) fold*=0.25;
        float source=clamp(-fold,0.0,1.0)*@FOAM_STRENGTH@*0.1;
        foam=clamp((old-0.001)*(0.90+0.099*0.9)+source,0.0,1.0);
    }
    vec4 packedValue=vec4(normal.x*0.5+0.5,foam,normal.z*0.5+0.5,913.0);
    int x=cell.x==0 ? N : (cell.x==N-1 ? -N : 0);
    int z=cell.y==0 ? N : (cell.y==N-1 ? -N : 0);
    imageStore(fppFftSurface,pixel,packedValue);
    if(x!=0) imageStore(fppFftSurface,pixel+ivec2(x,0),packedValue);
    if(z!=0) imageStore(fppFftSurface,pixel+ivec2(0,z),packedValue);
    if(x*z!=0) imageStore(fppFftSurface,pixel+ivec2(x,z),packedValue);
}
