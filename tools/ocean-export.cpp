// Standalone CSV emitter. The caller chooses the output location using stdout.
#include "OceanClassic.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
using namespace physics_pro::classic;
namespace {
void row(char const* name,FppWaveStateV1 const& state,double x,double z,int ax,int az,float weight,
         float detail,float fade=1.f,float raw=0.f,RippleTaps taps={}) {
    auto const r=sample(state,x,z,ax,az,weight,fade,raw,detail,taps);
    std::printf("%s,%.17g,%.9g,%.9g,%.9g,%.9g,%.17g,%.17g,%d,%d,%.9g,%.9g,%.9g,%.9g,"
                "%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n",
        name,state.ocean_time,state.speed_factor,state.height_factor,state.height_multiplier,state.horizontal_scale,
        x,z,ax,az,weight,detail,fade,raw,taps.left,taps.right,taps.top,taps.bottom,taps.step,
        r.dx,r.dy,r.dz,r.nx,r.ny,r.nz,r.pixelHeight,r.phaseX,r.phaseZ,r.directionX,r.directionZ);
}
}

int main(int argc,char** argv) {
    std::puts("case,time,speed,height,multiplier,scale,x,z,anchor_x,anchor_z,weight,detail,fade,ripple,left,right,top,bottom,step,dx,dy,dz,nx,ny,nz,pixel_height,phase_x,phase_z,dir_x,dir_z");
    if(argc>1) {
        if(argc!=10 || std::strcmp(argv[1],"point")!=0) {
            std::fputs("Expected point X Z anchorX anchorZ elapsedSeconds rain thunder weight\n",stderr);
            return 2;
        }
        double args[8]{};
        for(int i=0;i<8;++i) {
            char* end=nullptr;
            args[i]=std::strtod(argv[i+2],&end);
            if(end==argv[i+2] || *end || !std::isfinite(args[i])) return 2;
        }
        for(int i=2;i<=3;++i)
            if(args[i]<INT32_MIN || args[i]>=INT32_MAX || std::trunc(args[i])!=args[i]) return 2;
        if(args[4]<0. || args[4]>86400. || args[5]<0 || args[5]>1 || args[6]<0 || args[6]>1 ||
           args[7]<-1 || args[7]>1) return 2;
        auto state=initialState;
        int const ticks=int(args[4]*20.);
        for(int i=0;i<ticks;++i) advance(state,0.05,float(args[5]),float(args[6]));
        advance(state,std::max(0.,args[4]-ticks*0.05),float(args[5]),float(args[6]));
        row("point",state,args[0],args[1],int(args[2]),int(args[3]),float(args[7]),1.f);
        return 0;
    }
    for(int weather=0;weather<3;++weather) {
        auto state=initialState;
        for(int step=0;step<=240;++step) {
            if(step) advance(state,0.05,weather?1.f:0.f,weather==2?1.f:0.f);
            if(step!=0 && step!=1 && step!=20 && step!=240) continue;
            for(float d:{0.f,0.5f,1.f})
                for(int x=-8;x<=8;++x) for(int z=-8;z<=8;++z)
                    row(weather==0?"clear":weather==1?"rain":"storm",state,x,z,0,0,vertexWeight(32),d);
        }
    }
    for(float scale:{0.1f,0.5f,1.f,2.f}) for(float h:{0.f,0.75f,2.f})
        for(float w:{-1.f,0.f,0.125f,0.5f,0.9375f,1.f}) {
            auto s=initialState;
            s.ocean_time=3.25; s.horizontal_scale=scale; s.height_multiplier=h;
            row("settings",s,2000000.25,-2000003.75,2000000,-2000000,w,1.f);
            row("fade",s,-1.25,3.5,0,0,w,0.5f,0.5f,0.25f,{0.7f,-0.2f,0.05f,0.17f,0.125f});
        }
}
