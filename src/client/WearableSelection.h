#pragma once
#include "ClothAssignments.h"

namespace physics_pro::wearables {
cloth::assignments::Catalog installedCloth();
std::string localIdentity();
void applyAssignments(cloth::assignments::Book next);
}
