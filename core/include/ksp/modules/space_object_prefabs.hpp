// WP-38e: what ModuleAsteroid.OnStart (ModuleAsteroid.cs:68) and ModuleComet.OnStart (ModuleComet.cs:183) do to the simulation: the seed
// and the state of the object, its radius, and the volume of the procedural body that gives it its mass. The values of the
// ProceduralAsteroid / ProceduralComet prefabs ("Procedural/PA_A".."PC_I") are game data: core/tools/wp38e/extract_space_object_prefabs.py
// writes them from the player's own game into <extractionRoot>/space_objects/prefabs.cfg. Without that file an object keeps the mass of
// its part config, and a warning says so. The meshes and colliders of the body are not built.
#pragma once

#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp {

class PartModule;

struct SpaceObjectPrefab {
    // ProceduralSpaceObject.ModValue (of a field the mod's class has) and the field's C# type
    struct Value {
        std::string name, type;
        float minValue = 0.0f, maxValue = 0.0f, radiusFactor = 0.0f;
    };
    // one entry of `mods` whose component the prefab has
    struct Mod {
        std::string type;
        bool enabled = true;
        int seed = 0;
        double deformity = 0.0, cutoff = 0.0, octaves = 0.0, persistence = 0.0, frequency = 0.0;
        std::vector<Value> values;
    };
    float radius = 0.0f;
    std::vector<Vector3f> verts;  // visualSphere (SphereBaseSO)
    std::vector<Mod> mods;
};

// where the extracted file lies (the host sets it; "" = none). The file is read once.
void SetSpaceObjectPrefabRoot(const std::string& extractionRoot);
const SpaceObjectPrefab* FindSpaceObjectPrefab(const std::string& name);  // "PA_C"; nullptr if there is no data

// ProceduralAsteroid.Generate's draws from UnityEngine.Random and ProceduralSpaceObject.CreateMeshVisual's `volume`
float GenerateSpaceObjectVolume(const SpaceObjectPrefab& prefab, int seed, float radius);

// ModuleAsteroid.OnStart / ModuleComet.OnStart without the pictures; the caller guards against a second call (wasStarted)
void StartSpaceObjectModule(PartModule& module, bool comet, float& objectMass);

}  // namespace ksp
