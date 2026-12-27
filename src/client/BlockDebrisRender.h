#pragma once
#include "BlockDebris.h"
class LocalPlayer;
namespace physics_pro::debris {
struct RuleBook;
enum class RenderMode { Off,Observe,Atlas,BlockPass };
struct RenderStats {
    uint64_t calls{},passes{},published{},missing{},overflow{},skipped{},unavailable{},rejected{},submitted{},vertices{};
    uint32_t inFlight{};
};
bool enableRender(RenderMode mode=RenderMode::Observe);
void publishRender(LocalPlayer& player,std::span<Body const> bodies,RuleBook const* rules=nullptr,
                   bool taggedPack=false);
void clearRender();
bool disableRender();
RenderStats renderStats();
std::string renderDiagnostics();
}
