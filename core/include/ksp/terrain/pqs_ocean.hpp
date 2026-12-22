#pragma once
// WP-UE-11c: the ocean child sphere of a body's PQS (GameObjects KerbinOcean, EveOcean, LaytheOcean below the PQS GameObject).
//
// PQS.ChildSpheres (PQS.cs:379, :555) starts, shows, hides and targets it with its parent; PQSMod_CelestialBodyTransform.secondaryFades
// drives its material's opacity. WP-11's extraction left its PQS component out, so its serialized settings are read at run time from
//   <extraction_root>/pqs/ocean_spheres.json   (ue5/Tools/extract_ocean_pqs.py, from the user's own copy of the game).
// Without that file a body has no ocean surface, as before; nothing else depends on it (water contact is PartBuoyancy, WP-20e).
#include <memory>
#include <string>

#include "ksp/terrain/pqs.hpp"

namespace ksp::terrain {

// The ocean PQS of `bodyName` with its prefab settings and PQSMod_UVPlanetRelativePosition, not started and with no parent set; null
// when the file or the body's entry is missing. Throws std::runtime_error for a file that is not of this schema.
std::unique_ptr<PQS> LoadOceanPQS(const std::string& bodyName, const std::string& extractionRoot);

}  // namespace ksp::terrain
