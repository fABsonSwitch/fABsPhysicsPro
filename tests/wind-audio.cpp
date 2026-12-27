#include "WindAudio.h"
#include "WindDomain.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro;

struct Sink {
    bool fail=false,playingNow=false;
    int starts=0,stops=0;
    WindCue cue{};
    std::optional<uint64_t> play(WindCue const& next) {
        assert(!playingNow && next.volume>=0 && next.volume<=1);
        assert(next.pitch>=0.5f && next.pitch<=2);
        assert(next.offsetSeconds>=0 && next.offsetSeconds<windSeconds);
        ++starts;
        if(fail) return {};
        playingNow=true;
        cue=next;
        return uint64_t(starts);
    }
    bool playing(uint64_t id) const {
        assert(id==uint64_t(starts));
        return playingNow;
    }
    void stop(uint64_t id) {
        assert(id==uint64_t(starts));
        ++stops;
        playingNow=false;
    }
};

int main() {
    FppCameraWindV1 frame{};
    frame.volume=0.8f;
    frame.pitch=4.f;
    auto near=[](double a,double b){return std::abs(a-b)<0.00001;};
    assert(near(windCue(frame,0.5f).volume,0.4) && windCue(frame,3.f).volume==1);
    assert(windCue(frame,NAN).volume==0 && windCue(frame,-1).volume==0);
    assert(windCue(frame,1).pitch==2 && near(windCue(frame,1,63.2).offsetSeconds,0.25));
    frame.pitch=-1;
    assert(windCue(frame,1).pitch==0.5f);
    frame.pitch=std::numeric_limits<float>::infinity();
    assert(windCue(frame,1).pitch==1 && windCue(frame,1,NAN).offsetSeconds==0);
    frame.pitch=1.25f;
    Sink sink;
    WindAudio loop;
    loop.update(0,frame,1,sink);
    assert(sink.starts==0);
    for(int n=0;n<10;++n) {
        frame.tick=100+n;
        loop.update(1,frame,1,sink);
    }
    assert(sink.starts==1 && sink.stops==0 && sink.cue.offsetSeconds==0);
    frame.tick=110;
    loop.update(1,frame,0.5f,sink);
    assert(sink.starts==2 && sink.stops==1 && near(sink.cue.offsetSeconds,0.625));
    frame.pitch=1;
    for(frame.tick=111;frame.tick<114;++frame.tick) loop.update(1,frame,0.5f,sink);
    assert(sink.starts==2);
    loop.update(1,frame,0.5f,sink);
    assert(sink.starts==3 && near(sink.cue.offsetSeconds,0.875));
    loop.update(1,frame,0,sink);
    assert(!sink.playingNow && sink.stops==3);
    frame.tick=120;
    loop.update(1,frame,1,sink);
    assert(near(sink.cue.offsetSeconds,1.175));
    loop.update(2,frame,1,sink);
    assert(sink.stops==4 && sink.cue.offsetSeconds==0);
    frame.tick=80;
    loop.update(2,frame,1,sink);
    assert(sink.stops==5 && sink.cue.offsetSeconds==0);
    frame.tick=1340;
    sink.playingNow=false;
    loop.update(2,frame,1,sink);
    assert(sink.playingNow && near(sink.cue.offsetSeconds,0.05));
    loop.reset(sink);
    loop.reset(sink);
    assert(!sink.playingNow && sink.stops==6);

    Sink unavailable;
    unavailable.fail=true;
    for(frame.tick=0;frame.tick<300;++frame.tick) loop.update(1,frame,1,unavailable);
    assert(unavailable.starts==3 && !unavailable.playingNow && unavailable.stops==0);
    unavailable.fail=false;
    loop.update(1,frame,1,unavailable);
    assert(unavailable.playingNow);
    unavailable.playingNow=false;
    for(frame.tick=309;frame.tick<400;++frame.tick) loop.update(1,frame,1,unavailable);
    assert(unavailable.starts==4);
    loop.update(1,frame,1,unavailable);
    assert(unavailable.starts==5 && unavailable.playingNow);
    loop.reset(unavailable);

    Sink scene;
    WindEnvelope envelope;
    for(frame.tick=0;frame.tick<1200;++frame.tick) {
        bool const sheltered=frame.tick>=300 && frame.tick<600;
        bool const thunder=frame.tick<900;
        envelope.step(sheltered?0.f:1.f,{0.8f,0,0,0,thunder?0.89992f:0.1f});
        frame.volume=envelope.volume;
        frame.pitch=envelope.pitch;
        loop.update(7,frame,1.f,scene);
        if(frame.tick==290) assert(scene.playingNow && scene.cue.volume>0.97f && scene.cue.pitch>1.35f);
        if(frame.tick==599) assert(!scene.playingNow);
        if(frame.tick==899) assert(scene.playingNow && scene.cue.volume>0.97f);
    }
    assert(scene.playingNow && scene.cue.volume<=0.1f && scene.cue.pitch<=1.025f);
    loop.reset(scene);
    assert(scene.starts==scene.stops && scene.starts<150);
    std::cout<<"Wind cue, wrap, mute, world reset, missing pack and 1200 shelter ticks passed ("
             <<scene.starts<<" starts)\n";
}
