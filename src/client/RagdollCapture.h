#pragma once
#include "BlockDebrisDraw.h"
#include <memory>

class Dimension;
class ActorResourceDefinition;
namespace mce {class TexturePtr;}

namespace physics_pro::ragdoll::native {
// Boxes of one limb follow each other. half is set when a limb has a joint.
struct FireBox {debris::Vec center,x,y,z;unsigned limb{};double half{};};
bool fireBoxes(uint64_t id,std::vector<FireBox>& out);
struct Batch {
    std::shared_ptr<::ActorResourceDefinition> definition;
    std::shared_ptr<mce::TexturePtr const> texture;
    std::vector<debris::draw::Vertex> vertices;
    bool triangulated{},tagged{},solid{};
    uint8_t sky=15,blockLight=0;
    bool capeGrid{};
    float daylight=1.f;
};
bool start(bool breakable,float threshold,int mode,bool tagged,float intensity,bool pvp);
bool stop();
void tick(::Dimension* dimension,uintptr_t level);
void reset();
uintptr_t levelKey();
using Submit=bool(*)(void*,Batch const&);
void render(uintptr_t level,debris::Vec camera,double partial,void* context,Submit draw);
}
