#pragma once
#include <algorithm>
#include <cstdint>

namespace physics_pro::combustion {
// Local visual lifetime only. Water cancels the burn but leaves the
// currently assigned remaining lifetime unchanged.
struct Clock {
    float duration{},remaining{},progress{},smokeTimer{},soundTimer{};
    bool soul{};
    bool burning() const {return duration>0 && remaining>0;}
    bool spent() const {return duration>0 && remaining<=0;}
    float light() const {return 1.f-.94f*progress;}
    float intensity() const {return 1.f-progress;}
    float scale() const {return spent()?0.f:1.f-std::clamp((progress-.88f)/.12f,0.f,1.f);}
    void extinguish() {*this={};}
    template<class Unit>
    bool ignite(float& life,float speed,bool blue,Unit&& unit) {
        if(spent() || !(life>0)) return false;
        soul|=blue;
        if(burning()) return false;
        smokeTimer=.06f+unit()*.42f;
        soundTimer=.12f+unit()*.96f;
        if(life<=speed) duration=std::max(.05f,life);
        else duration=life=8.f;
        remaining=duration;
        return true;
    }
    void advance(double seconds) {
        if(!burning() || !(seconds>0)) return;
        remaining-=float(seconds);
        progress=std::clamp(1.f-std::max(0.f,remaining)/std::max(.05f,duration),progress,1.f);
    }
    bool smokePulse(float dt) {
        if(!burning() || (smokeTimer-=dt)>0) return false;
        smokeTimer=.35f+progress*.9f;
        return true;
    }
    template<class Unit>
    bool soundPulse(float dt,Unit&& unit) {
        if(!burning() || (soundTimer-=dt)>0) return false;
        soundTimer=.65f+unit()*.75f;
        return true;
    }
};
}
