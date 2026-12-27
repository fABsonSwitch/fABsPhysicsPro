#include "DebrisClock.h"
#include <cassert>
#include <iostream>
using namespace physics_pro::debris;
int main(){
    for(int fps:{30,60,75,90,144,240}) {
        DebrisClock clock;
        double prior=0,raw=0,ms=1000./fps;
        int repeats=0,corrected=0;
        for(int i=0;i<fps*5;++i) {
            double const tick=i*20./fps;
            auto const n=uint64_t(tick)+1;
            auto const alpha=tick-std::floor(tick);
            bool const stall=i%11==4 && alpha>ms/50.;
            double const input=stall?raw:alpha;
            double const output=clock.sample(n,input,ms);
            assert(output>=0 && output<=1);
            double const now=n+output;
            if(i>0) {
                assert(now>=prior && now-prior<=ms/50.*1.21);
                if(stall) ++repeats;
                if(now==prior) ++corrected;
            }
            prior=now;raw=input;
        }
        assert(corrected==0);
        std::cout<<fps<<" FPS: "<<repeats<<" stalls, "<<corrected<<" repeated poses\n";
    }
    DebrisClock clock;
    assert(clock.sample(1,.7,0)==.7);
    assert(clock.sample(1,.2,5)>.7);
    assert(clock.sample(2,.8,200)==.8);
    assert(clock.sample(5,.3,1)==.3);
    assert(clock.sample(6,.1,6)==0.);
    assert(clock.sample(8,1.1,10)==1.);
    // A publisher 20 ms late holds the end pose in an unbuffered renderer.
    DebrisClock buffered;
    double lastTime=0;
    int held=0;
    for(int i=0;i<500;++i) {
        double const sim=i*.2;
        uint64_t const scheduled=uint64_t(sim)+1;
        auto const serial=(i>0 && i%25<2 && scheduled>1)?scheduled-1:scheduled;
        auto const alpha=std::min(1.,sim+1.-serial);
        auto const now=serial+buffered.sample(serial,alpha,10,true);
        if(i) {
            assert(now>=lastTime && now<=lastTime+.26);
            if(now==lastTime) ++held;
        }
        lastTime=now;
    }
    assert(held==0);
    // Consecutive frames past the expected publication boundary.
    DebrisClock late;
    double pos=late.sample(20,1.,200,true);
    for(int i=0;i<4;++i) {
        double const next=late.sample(20,1.,14,true);
        assert(next>pos && next<=1.);
        pos=next;
    }
}
