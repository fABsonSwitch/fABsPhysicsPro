#undef NDEBUG
#include "ReplayView.h"
#include "ReplayWeather.h"
#include "ReplayPrecipitation.h"
#include "WeatherParticleBatch.h"
#include "client/PlaybackClient.h"
#include "WeatherScene.h"
#include "WindDomain.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace physics_pro;
using namespace physics_pro::replay;

static float live() {return .75f;}

static PlaybackState playback{};
static int reads{};
PlaybackState physics_pro::replay::current(){++reads;return playback;}

static void renderClock() {
    WeatherSample const sample{4,35};
    assert(!sample.fraction(playback,.5f));
    playback.flags=PLAYBACK_STATE_REPLAY_ACTIVE|PLAYBACK_STATE_EXPORTING|PLAYBACK_STATE_HAS_TICK_ALPHA;
    playback.seekGeneration=4;
    playback.currentTick=35;
    weather_particles::Row row{};
    row.previous={5,70,2};row.delta={.2,-2,.05};
    for(int frame=0;frame<60;++frame) {
        ReplayDrawClock clock;
        assert(reads==frame);
        playback.tickAlpha=float(frame)/60.f;
        auto const& ocean=clock.get();
        playback.tickAlpha=.99f;
        auto const& weather=clock.get();
        assert(&weather==&ocean && reads==frame+1);
        auto a=sample.fraction(weather,.05f),b=sample.fraction(weather,.95f);
        assert(a && b && *a==*b && *a==float(frame)/60.f);
        for(auto kind:{FPP_RAIN,FPP_SNOW}) {
            row.kind=kind;
            auto p=weather_particles::interpolate(row,{},*a).world;
            auto q=weather_particles::interpolate(row,{},*b).world;
            assert(p.x==q.x && p.y==q.y && p.z==q.z && p.y==70.-2.*ocean.tickAlpha);
        }
    }
    playback.tickAlpha=std::numeric_limits<float>::quiet_NaN();
    assert(!sample.fraction(playback,.5f));
    playback.flags=PLAYBACK_STATE_REPLAY_ACTIVE|PLAYBACK_STATE_REPLAY_PAUSED;
    assert(sample.fraction(playback,.8f)==0.f);
    playback.flags|=PLAYBACK_STATE_EXPORTING;
    assert(sample.fraction(playback,.8f)==.8f);
    playback.currentTick=34;
    assert(sample.fraction(playback,.8f)==0.f);
    playback.currentTick=36;
    assert(sample.fraction(playback,.2f)==1.f);
    playback.currentTick=37;
    assert(!sample.fraction(playback,.2f));
    playback.currentTick=35;
    ++playback.seekGeneration;
    assert(!sample.fraction(playback,.2f));
    --playback.seekGeneration;
    playback.flags|=PLAYBACK_STATE_CATCHING_UP;
    assert(!sample.fraction(playback,.2f));
    std::puts("Rain and snow matched across 60 replay fractions with one clock read per pass. Pause, export, tick boundaries and seeks passed.");
}

// Run the production particle integration around a detached replay shot. A
// camera centred on the observer instead would discard all rain before impact.
static std::vector<double> storm(PlaybackState state,int first,bool detached,uint64_t worldTick=400) {
    WeatherScene scene;
    WindDomain field;
    SurfaceConfig surface;
    std::vector<double> rings;
    ViewPoint const camera{500,65,500},observer{4655,71,0};
    for(int i=0;i<42;++i) {
        state.currentTick=first+i;
        field.begin(1,weatherTick(state,worldTick+i));
        auto unit=weatherSource(state,live);
        auto impact=weatherSource<true>(state,live);
        scene.beginReplayBirths(weatherSeed(weatherTick(state,0)));
        auto const view=effectView(state,observer,camera);
        assert(view && distance(*view,camera)==0);
        auto const eye=detached?*view:observer;
        scene.begin(1);
        scene.advance({eye.x,eye.y,eye.z},surface,true,
            [](Vector,Vector end){return end.y<=64?WeatherHit::Water:WeatherHit::None;},impact,[](Vector){});
        for(auto const& ring:scene.ripples()) {
            rings.push_back(ring.x);
            rings.push_back(ring.z);
        }
        for(int j=0;j<20;++j) {
            auto v=launchWeather(Precipitation::Rain,field.direction(500,68,500),1,unit);
            assert(scene.launch(Precipitation::Rain,{camera.x+unit(),68,camera.z+unit()},v,surface,unit));
        }
    }
    return rings;
}
int main() {
    {
        RainHistory saved;
        WeatherScene scene;
        Vector const camera{662.,68.,-3551.5};
        for(int tick:{79,144}) {
            scene.begin(11);
            scene.beginReplayBirths(weatherSeed(tick));
            assert(scene.launch(Precipitation::Rain,camera,{0,-1,0},SurfaceConfig{},live));
            scene.entry(camera,1.,1.f);
            saved.mark(11,tick,camera);
            assert(saved.covers(11,tick,camera));
            assert(saved.covers(11,tick,{662.1,68.,-3551.5}));
            assert(!saved.covers(11,tick,{630.,68.,-3551.5}));
            assert(!saved.covers(11,tick+1,camera));
            assert(!saved.covers(12,tick,camera));
            saved.leave(scene);
            assert(!saved.covers(11,tick,camera));
            scene={};
        }
        assert(!saved.restore(scene,12,79,camera));
        assert(!saved.restore(scene,11,78,camera));
        assert(!saved.restore(scene,11,79,{630.,68.,-3551.5}));
        assert(saved.restore(scene,11,79,camera));
        assert(saved.covers(11,79,camera));
        assert(scene.liveCount()==1 && scene.ripples().empty());
        std::vector<FppPrecipitationV1> particles;
        std::vector<uint32_t> seeds;
        scene.snapshot(particles,seeds);
        assert(seeds[0]==(weatherSeed(79)+1u)*2654435761u);
        saved.leave(scene);
        assert(saved.restore(scene,11,144,camera));
        scene.snapshot(particles,seeds);
        assert(seeds[0]==(weatherSeed(144)+1u)*2654435761u);
        saved={};
        assert(!saved.restore(scene,11,79,camera));
    }
    renderClock();
    PlaybackState s{};
    assert(weatherSource(s,live)==live);
    assert(weatherSource<true>(s,live)==live);
    s.flags=PLAYBACK_STATE_RECORDING;
    assert(weatherSource(s,live)==live);
    assert(weatherTick(s,987654)==987654);
    s.flags=PLAYBACK_STATE_REPLAY_ACTIVE;
    s.cameraMode=PLAYBACK_CAMERA_FREECAM;
    auto first=weatherSource(s,live)();
    auto births=weatherSource(s,live);
    auto impacts=weatherSource<true>(s,live);
    for(int j=0;j<193;++j) impacts();
    assert(first==births());
    WeatherScene scene;
    scene.begin(1);
    std::vector<FppPrecipitationV1> drops;
    std::vector<uint32_t> seeds;
    auto spawn=[&](){
        assert(scene.launch(Precipitation::Rain,{5,64,4},{0,-1,0},SurfaceConfig{},births));
        scene.snapshot(drops,seeds);
        return seeds.back();
    };
    scene.beginReplayBirths(weatherSeed(33));
    auto sprite=spawn();
    spawn();
    scene.beginReplayBirths(weatherSeed(34));
    assert(sprite!=spawn());
    scene.clearParticles();
    scene.beginReplayBirths(weatherSeed(33));
    assert(sprite==spawn());
    assert(!effectView(s,{0,0,0},{}));
    assert(effectView(s,{0,0,0},ViewPoint{0,0,0}));
    assert(storm(s,20,false).empty());
    auto const baseline=storm(s,20,true);
    assert(!baseline.empty() && storm(s,21,true)!=baseline);
    auto noise=weatherSource(s,live);
    for(int i=0;i<943;++i) noise();
    s.seekGeneration=5;
    s.replaySpeed=2;
    assert(storm(s,20,true,7610)==baseline);
    s.flags|=PLAYBACK_STATE_EXPORTING;
    s.cameraMode=PLAYBACK_CAMERA_FIRST_PERSON;
    assert(storm(s,20,true,95032)==baseline);
    std::printf("Detached camera: %zu rings matched across repeat, speed and export. Observer: 0. Live RNG unchanged.\n",baseline.size()/2);
}
