#include "ReplayOcean.h"
#include "OceanTag.h"
#include <cassert>
#include <sstream>
#include <iostream>

using namespace physics_pro;
int main() {
    using namespace replay;
    assert(oceanSeed(24000)==0 && oceanSeed(24400)==400);
    WaveHistory history;
    fft::Clock baseline,at79;
    ocean_packets::Controls waves;
    waves.speed=1.45f;
    for(int i=0;i<=144;++i) {
        float const storm=i<40?.25f:.91f;
        if(i)baseline.advance(.05,storm,waves.speed);
        auto const got=history.at(10,0,i,waves,storm);
        assert(got.seconds==baseline.seconds && got.speed==baseline.speed && got.scale==baseline.scale);
        if(i==79)at79=got;
    }
    auto const rewind=history.at(10,0,79,waves,0.f);
    assert(rewind.seconds==at79.seconds && rewind.scale==at79.scale && rewind.speed==at79.speed);
    assert(history.at(10,1,79,waves,0.f).seconds!=at79.seconds);
    auto const steady=history.at(10,1,79,waves,.9f);
    assert(history.at(11,1,79,waves,.9f).seconds!=steady.seconds);
    history.clear();
    assert(history.at(11,1,79,waves,0.f).seconds==steady.seconds);
    waves.speed=0.f;
    assert(history.at(11,1,79,waves,1.f).seconds==0.);
    assert(history.at(11,1,24000,waves,1.f).seconds==0.);
    waves.speed=1.45f;
    fft::Clock longRun;
    for(int i=0;i<24129;++i)longRun.advance(.05,.91f,waves.speed);
    auto const far=history.at(11,1,24129,waves,.91f,true);
    assert(std::abs(far.seconds-longRun.seconds)<1e-6);
    assert(history.at(11,1,24129,waves,.25f).seconds!=far.seconds);
    history.clear();
    auto const before=history.at(11,1,24127,waves,.91f,true);
    auto const after=history.at(11,1,24128,waves,.91f,true);
    assert(after.seconds>before.seconds && after.seconds-before.seconds<.1);
    PlaybackState s{};
    s.flags=PLAYBACK_STATE_REPLAY_ACTIVE|PLAYBACK_STATE_EXPORTING|PLAYBACK_STATE_HAS_TICK_ALPHA;
    s.seekGeneration=55;
    s.currentTick=17;
    s.tickAlpha=.75f;
    OceanSample sample{55,17,18.,.04,true};
    auto p=sample.signal(s,.2f);
    assert(p && p->a==1.f && p->u==2*(uint32_t(18.03*256.)&1023));
    s.seekGeneration++;
    assert(!sample.signal(s,0));
    s.seekGeneration--;
    s.flags|=PLAYBACK_STATE_CATCHING_UP;
    assert(!sample.signal(s,0));
    s.flags=PLAYBACK_STATE_REPLAY_ACTIVE;
    sample.enhanced=false;
    assert(!sample.signal(s,NAN));
    auto q=sample.signal(s,.75f);
    assert(q && std::lround(q->a*255)==254 && q->u==p->u);
    s.flags|=PLAYBACK_STATE_REPLAY_PAUSED;
    auto paused=sample.signal(s,.9f);
    assert(paused && paused->u==sample.signal(s,.2f)->u && paused->u!=q->u);
    s.flags|=PLAYBACK_STATE_HAS_TICK_ALPHA;
    assert(sample.signal(s,.2f)->u==q->u);
    s.currentTick=20;
    assert(!sample.signal(s,0));
    s.currentTick=17;
    s.flags=0;
    assert(!sample.signal(s,0));
    std::string tail="FPP-tris-v2FPP-liquidFPP-layeredFPP-ripplesFPP-windFPP-syncFPP-holdFPP-tune1";
    tail.append(12,'\0');
    uint32_t side=256;
    tail.append(reinterpret_cast<char*>(&side),4);
    tail+="fABsPhysicsPro/Bliss-fft-v1";
    for(bool enabled:{false,true}) {
        ExportedOcean pack;
        std::istringstream archive((enabled?"FPP-replay1":"")+tail);
        assert(readOceanTag(archive,pack) && pack.controls && pack.triangles && pack.relay && pack.liquid);
        assert(pack.replayClock==enabled);
    }
    std::cout<<"Replay ocean sub-tick, seek, legacy and opt-in signals passed\n";
}
