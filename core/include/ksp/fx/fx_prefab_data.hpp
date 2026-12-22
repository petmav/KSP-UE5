// WP-UE-16c: the particle prefabs of the game's Unity data as ue5/Tools/extract_fx_particles.py writes them
// (<extraction_root>/fx/particles.json: Resources "Effects/<name>"), and the seams they answer: FXGroupEnvironment::fxPrefabParticleSystems /
// fxPrefabLights (the legacy fx_* lines, ModuleRCS) and EffectEnvironment::prefabParticle (PREFAB_PARTICLE). A prefab the file does not hold
// stays unresolved; no value is made up.
#pragma once

#include <string>

namespace ksp {

inline constexpr const char* kFxPrefabDataFile = "fx/particles.json";  // under the extraction root
inline constexpr const char* kFxPrefabDataSchema = "ksp-ue5-fx/1";

// Installs the three seams from `file`. False (no seam touched) when the file is missing, unreadable or of another schema.
bool InstallFxPrefabData(const std::string& file);

}  // namespace ksp
