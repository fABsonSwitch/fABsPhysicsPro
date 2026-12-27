#pragma once
#include "BlockDebrisDraw.h"
#include <memory>

class Dimension;
class ActorResourceDefinition;
namespace mce {class TexturePtr;}

namespace physics_pro::ragdoll::native {
struct Batch {
    std::shared_ptr<::ActorResourceDefinition> definition;
    std::shared_ptr<mce::TexturePtr const> texture;
    std::vector<debris::draw::Vertex> vertices;
    bool triangulated{},tagged{};
};
bool start(bool breakable,float threshold,int mode,bool tagged);
bool stop();
void tick(::Dimension* dimension,uintptr_t level);
void reset();
uintptr_t levelKey();
using Submit=bool(*)(void*,Batch const&);
void render(uintptr_t level,debris::Vec camera,double partial,void* context,Submit draw);
}
