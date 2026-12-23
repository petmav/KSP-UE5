#pragma once
// WP-FIX-11: where the ids come from that KSP makes with Guid.NewGuid(). GameConfig.guidSeed 0 (a player) draws them from the
// operating system, so that they stay unique over play sessions; any other value gives every sim the same sequence from that seed
// (tests, the parity hash).
#include <cstdint>

#include "ksp/config/config_node.hpp"

namespace ksp::host {

// SaveEnvironment's Guid.NewGuid().GetHashCode() source and InventoryEnvironment's Guid.NewGuid().ToString("N") for one sim.
// `state` is the sim's sequence state and must live as long as SaveEnvironment keeps the hook.
void InstallUniqueIds(uint32_t& state);
// Guid.NewGuid() (version 4) from the save environment's source
Guid NewEnvironmentGuid();
// SandCastleLogic.cs:8 / MainMenuEnvLogic.cs:49: a session's UnityEngine.Random starts at a random state (random mode only)
void ReseedUnityRandom();

}  // namespace ksp::host
