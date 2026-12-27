#include "BlockDebrisGrabKey.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::debris::grab;
int main() {
    assert(validKey(0) && validKey(71) && !validKey(27) && !validKey(1) && !validKey(255));
    Button off(0);
    off.allow(true);off.event(71,true,false);
    assert(!off.read().held);
    Button button(71);
    assert(!button.wantsEvent(true) && !button.wantsEvent(false));
    button.event(71,true,false);
    button.allow(true);
    assert(!button.read().held);
    button.event(71,false,true);button.event(71,true,true);
    assert(!button.read().held);
    button.event(71,false,false);button.event(72,true,false);
    assert(!button.read().held);
    button.event(71,true,false);
    auto first=button.read();
    assert(first.held);
    button.event(71,true,false);
    assert(button.read().generation==first.generation);
    button.event(71,false,false);button.event(71,true,false);
    assert(button.read().held && button.read().generation==first.generation+1);
    button.event(27,true,false);
    button.event(71,true,false);
    assert(!button.read().held);
    button.event(71,false,true);button.event(71,true,false);
    assert(button.read().held);
    button.allow(false);button.allow(true);button.event(71,true,false);
    assert(!button.read().held);
    button.event(71,false,true);button.event(71,true,false);
    assert(button.read().held);
    button.allow(false);
    assert(!button.wantsEvent(true) && button.wantsEvent(false));
    button.event(71,false,false);
    assert(!button.wantsEvent(true) && !button.wantsEvent(false));
    std::puts("Unassigned, cancelled input, repeat, re-press, Escape and focus loss passed");
}
