// WP-33b: what a kerbal outside must have for the repair buttons of a part. The modules ask; the game host answers (inventory_host.cpp).
// Unset (headless tests, module goldens): the checks are assumed to pass, as before.
#pragma once
#include <functional>

namespace ksp {

struct RepairEnvironment {
    // ModuleDeployablePart.cs:406 / ModuleWheelDamage.cs:452: the engineer and repair-kit checks; true when the kits were taken
    static inline std::function<bool(int repairKitsNecessary, bool wheel)> takeRepairKits;
    // ModuleParachute.cs:252: the engineer check of Repack
    static inline std::function<bool()> repackAllowed;
};

}  // namespace ksp
