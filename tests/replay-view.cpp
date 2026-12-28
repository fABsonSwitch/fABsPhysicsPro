#undef NDEBUG
#include "ReplayView.h"
#include "BlockDebris.h"
#include "Smoke.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace physics_pro;
using namespace physics_pro::replay;
int main() {
    ViewPoint const observer{500,70,500},camera{8,70,8};
    PlaybackState state{};
    state.flags=PLAYBACK_STATE_REPLAY_ACTIVE|PLAYBACK_STATE_EXPORTING;
    auto same=[](std::optional<ViewPoint> const& a,ViewPoint b){return a && distance(*a,b)==0;};
    for(unsigned mode:{PLAYBACK_CAMERA_NONE,PLAYBACK_CAMERA_FREECAM,PLAYBACK_CAMERA_FIRST_PERSON,PLAYBACK_CAMERA_THIRD_PERSON}) {
        state.cameraMode=mode;
        // Export: the drawn camera wins. Without one, the old rule remains.
        assert(same(effectView(state,observer,camera),camera));
        auto const old=effectView(state,observer,{});
        assert(mode==PLAYBACK_CAMERA_FREECAM?same(old,observer):!old);
        // The editor free camera follows it too. Live play is unchanged.
        auto editor=state;editor.flags=PLAYBACK_STATE_REPLAY_ACTIVE;
        auto const view=effectView(editor,observer,camera);
        assert(mode==PLAYBACK_CAMERA_FREECAM?same(view,camera):!view);
        assert(useDrawnView(editor)==(mode==PLAYBACK_CAMERA_FREECAM));
        assert(mode==PLAYBACK_CAMERA_FREECAM?same(effectView(editor,observer,{}),observer):!effectView(editor,observer,{}));
        editor.flags|=PLAYBACK_STATE_REPLAY_PAUSED;
        assert(useDrawnView(editor)==(mode==PLAYBACK_CAMERA_FREECAM));
        editor.flags=PLAYBACK_STATE_NONE;assert(!effectView(editor,observer,camera));
        editor.flags=PLAYBACK_STATE_EXPORTING;assert(!effectView(editor,observer,camera));
    }
    RenderedView view;
    assert(!view.tick(1) && !view.tick(0));
    view.record(1,camera);
    assert(same(view.tick(1),camera) && !view.tick(2) && !view.tick(0));
    view.record(1,{std::numeric_limits<double>::quiet_NaN(),0,0});
    view.record(1,{4e7,0,0});view.record(0,observer);
    assert(same(view.tick(1),camera));
    view.record(1,camera);
    for(int i=0;i<20;++i) assert(view.tick(1));
    assert(!view.tick(1) && !view.tick(1));
    view.record(2,observer);assert(same(view.tick(2),observer) && !view.tick(1));
    view.reset();assert(!view.tick(2));

    // The logged symptoms with the real gates: a far viewpoint loses both effects.
    debris::Break broken{{10,69,10},"minecraft:stone"};
    broken.model={{0,0,0},{1,1,1}};
    auto spawned=[&](ViewPoint p) {
        debris::World world;
        return world.spawn(std::span<debris::Break const>{&broken,1},{p.x,p.y,p.z}).spawned;
    };
    assert(!spawned(observer) && spawned(camera));
    smoke::Settings const settings;
    auto owns=[&](ViewPoint p){return smoke::ownsCampfire(smoke::Kind::Campfire,{10,69,10},{p.x,p.y,p.z},settings,false);};
    assert(!owns(observer) && owns(camera));
    state.cameraMode=PLAYBACK_CAMERA_FREECAM;
    state.flags=PLAYBACK_STATE_REPLAY_ACTIVE;
    auto eye=effectView(state,observer,camera);
    assert(eye && owns(*eye) && spawned(*eye));
    std::puts("Editor and export viewpoints, expiry and range gates passed");
}
