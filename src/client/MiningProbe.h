#pragma once
#include <memory>
class Level;
class Dimension;
namespace physics_pro::debris {struct RuleBook;}
namespace physics_pro::debris::mining::probe {
void start();
void observe(::Level&,::Dimension&,std::shared_ptr<RuleBook const> const&,bool enabled);
void leave();
bool stop();
}
