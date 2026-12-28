#pragma once
#include "BlockDebris.h"
#include <optional>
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
                   bool taggedPack=false,std::optional<Vec> replayEye={});
void clearRender();
bool disableRender();
RenderStats renderStats();
std::string renderDiagnostics();
// Remember a particle definition while effects are held, or drop it.
void keepDefinition(LocalPlayer& player);
void forgetDefinition();
void resetExportView();
// Request a camera sample for this level and consume the preceding world pass.
std::optional<Vec> renderedView(uintptr_t level);
}
