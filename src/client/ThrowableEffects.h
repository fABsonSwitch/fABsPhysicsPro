#pragma once
#include "RagdollCapture.h"
#include <span>
class Level;
class Actor;
namespace physics_pro::throwable {
bool start();
bool stop();
void reset();
bool active();
void tick(::Level&,::Dimension*,std::span<::Actor* const> actors);
uintptr_t levelKey();
void render(uintptr_t key,double partial,void* context,ragdoll::native::Submit draw);
}
