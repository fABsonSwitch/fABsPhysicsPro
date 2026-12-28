#version 400 compatibility
/* RENDERTARGETS: 22 */
/*
const int colortex22Format = RGBA32F;
const bool colortex22Clear = false;
*/
uniform sampler2D colortex22;
uniform float rainStrength;
uniform float thunderStrength;
uniform float frameTime;
uniform int worldTime;
#ifdef FPP_SYNC
uniform int frameCounter;
uniform sampler2D fppWindHeading;
#endif
layout(location = 0) out vec4 fppState;
void main() {
    vec4 s=texelFetch(colortex22,ivec2(0),0);
    vec4 t=texelFetch(colortex22,ivec2(1,0),0);
    // Carry the live lighting preference in the warm-up tag's sign. This
    // avoids another bound sampler in the translucent water pass.
    t.w=abs(t.w);
    int now=(worldTime%24000+24000)%24000;
    bool fresh=(s.w!=619.0 && s.w!=620.0) || !(t.w>=438.0 && t.w<=441.0) || !(s.x>=0.0);
    if(fresh || (t.w<441.0 && t.x<4.0 && now>20)) {
        s=vec4(float(now)*0.0385,1.0,2.5,619.0);
        t=vec4(float(now),0.0,0.0,fresh ? 438.0 : t.w+1.0);
    }
    int elapsed=(now-int(t.x)+24000)%24000;
    if(elapsed>20) elapsed=1;
    float lightning=rainStrength>0.0001 ? clamp(thunderStrength/rainStrength,0.0,1.0) : 0.0;
#ifdef FPP_TUNABLE
    // Particle markers can be absent during loading or culled independently
    // of terrain. Use one coherent set of OceanPackets.h defaults until the
    // complete set arrives. Never turn a valid zero slider into a default.
    vec4 motion=texelFetch(fppWindHeading,ivec2(2,0),0);
    vec4 foam=texelFetch(fppWindHeading,ivec2(3,0),0);
    vec4 climate=texelFetch(fppWindHeading,ivec2(4,0),0);
    if(motion.w!=751.0 || foam.w!=752.0 || climate.w!=753.0) {
        motion=vec4(1.0,1.0,1.0,751.0);
        foam=vec4(0.8,0.5,0.0,752.0);
        climate=vec4(0.0,0.75,0.25,753.0);
    }
    if(gl_FragCoord.x>=2.0) {
        // Only a recent native phase or wind marker can authorize normal
        // detail on a source face with no clearance data. A default or a
        // cached control triplet by itself is not evidence of an active mod.
        vec4 phase=texelFetch(fppWindHeading,ivec2(1,0),0);
        vec4 wind=texelFetch(fppWindHeading,ivec2(0),0);
        float phaseAge=float(frameCounter)-phase.y;
        float windAge=float(frameCounter)-wind.y;
        bool livePhase=phase.w==732.0 && phase.z>=0.0 && phaseAge>=0.0 && phaseAge<=240.0;
        bool liveWind=wind.w==731.0 && windAge>=0.0 && windAge<=240.0;
        foam.z=(livePhase || liveWind) && motion.x>0.0 ? 1.0 : 0.0;
        fppState=gl_FragCoord.x<3.0 ? motion : foam;
        return;
    }
    float weather=max(0.0,climate.x+climate.y*rainStrength+climate.z*lightning);
#else
    float weather=max(0.0,0.75*rainStrength+0.25*lightning);
#endif
#ifdef FPP_SYNC
    vec4 stamp=texelFetch(fppWindHeading,ivec2(1,0),0);
    float age=float(frameCounter)-stamp.y;
    bool hold=stamp.w==732.0 && stamp.z< -0.5 && age>=0.0 && age<=240.0;
    // worldTime is daylight, which can stop while the world keeps ticking.
    // Carry partial ticks in t.z for interpolation. The half-bit in t.x
    // records a frame-paid tick so a late daylight update cannot count twice.
    bool prepaid=fract(t.x)>0.25;
    if(hold) {
        elapsed=0;
        prepaid=false;
    } else if(elapsed>0) {
        if(prepaid) --elapsed;
        if(!prepaid || elapsed>0) t.z=0.0;
        prepaid=false;
    } else {
        t.z+=clamp(frameTime,0.0,0.25);
        elapsed=int(floor(t.z*20.0));
        if(elapsed>0) {
            t.z=max(0.0,t.z-0.05*float(elapsed));
            prepaid=true;
        }
    }
    t.x=float(now)+(prepaid ? 0.5 : 0.0);
#else
    t.x=float(now);
    t.z=elapsed==0 ? min(0.05,t.z+max(0.0,frameTime)) : 0.0;
#endif
    t.w=min(441.0,t.w+float(elapsed));
    vec2 goal=vec2(0.98+0.12*weather,1.45+0.35*(3.0+weather));
    for(int i=0;i<elapsed;++i) {
        s.yz+=(goal-s.yz)*(1.0-exp(-0.2));
        float change=s.y*(0.0385*@SPEED@)-t.y;
        precise float advance=s.x+change;
        t.y=(advance-s.x)-change;
        s.x=advance;
    }
#ifdef FPP_SYNC
    // Reloading a pack resets its local clock. The contact simulation keeps
    // integrating weather and ignores time commands. Recover its phase once
    // a new signal arrives, without retriggering on ordinary tick jitter.
    s.w=hold ? 620.0 : 619.0;
    if(stamp.w==732.0 && stamp.z>=0.0 && stamp.z<0.5) t.w=-t.w;
    if(stamp.w==732.0 && stamp.z>=0.0 && age>=0.0 && age<=1.0 && stamp.x>=0.0 && stamp.x<524288.0 &&
       abs(s.x-stamp.x)>0.12) {
        s.x=stamp.x;
        t.yz=vec2(0.0);
        t.x=float(now);
    }
#endif
    fppState=gl_FragCoord.x<1.0 ? s : t;
}
