#pragma once
#include "BlockDebrisGrabKey.h"
#include "BlockDebrisGrip.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/KeyInputEvent.h"

namespace physics_pro::debris::grab {
// The listener never consumes a key or directly accesses any actor. Register
// only for an explicit keyboard mapping, and detach before mod unload.
class GrabInput {
    std::shared_ptr<Button> button;
    ll::event::ListenerPtr listener;
    uint64_t generation{};
public:
    Grip grip;
    GrabInput()=default;
    GrabInput(GrabInput const&)=delete;
    GrabInput& operator=(GrabInput const&)=delete;
    bool enable(int code=0) {
        if(listener || !validKey(code)) return false;
        if(!code) return true;
        auto state=std::make_shared<Button>(code);
        listener=ll::event::EventBus::getInstance().emplaceListener<ll::event::KeyInputEvent>(
            [state](ll::event::KeyInputEvent& e){
                bool const down=e.isDown();
                if(state->wantsEvent(down)) state->event(e.keyCode(),down,e.isCancelled());
            },ll::event::EventPriority::Lowest);
        if(!listener) return false;
        button=std::move(state);
        return true;
    }
    bool sample(LocalPlayer& player,Joint& joint,std::span<Body const> bodies) {
        if(!button) return false;
        auto client=ll::service::getClientInstance();
        bool const gameplay=client && client->getLocalPlayer()==&player && client->isInGameInputEnabled() &&
                            player.isAlive() && !player.isSpectator();
        button->allow(gameplay);
        auto const key=button->read();
        if(!gameplay) {grip.cancel(joint);return false;}
        grip.presses+=key.first;
        grip.taps+=key.tap;
        if(key.generation!=generation) {
            generation=key.generation;
            grip.reset(joint);
        }
        return grip.sample(player,joint,bodies,key.held);
    }
    void reset(Joint& joint) {
        if(button) button->allow(false);
        grip.reset(joint);
        generation=0;
    }
    bool disable(Joint& joint) {
        reset(joint);
        if(listener && !ll::event::EventBus::getInstance().removeListener(listener)) return false;
        listener.reset();
        button.reset();
        return true;
    }
};
}
