#pragma once
#include "RagdollCapture.h"
namespace physics_pro::item_effects {
bool start();
bool stop();
void reset();
void tick(::Dimension*,uintptr_t level);
uintptr_t levelKey();
void render(uintptr_t level,double partial,void* context,ragdoll::native::Submit draw);
}
