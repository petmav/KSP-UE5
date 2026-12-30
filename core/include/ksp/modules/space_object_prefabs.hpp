// WP-38e: what ModuleAsteroid.OnStart (ModuleAsteroid.cs:68) and ModuleComet.OnStart (ModuleComet.cs:183) do to the simulation: the seed
// and the state of the object, its radius, and the volume of the procedural body that gives it its mass. The values of the
// ProceduralAsteroid / ProceduralComet prefabs ("Procedural/PA_A".."PC_I") are game data: core/tools/wp38e/extract_space_object_prefabs.py
// writes them from the player's own game into <extractionRoot>/space_objects/prefabs.cfg. Without that file an object keeps the mass of
// its part config, and a warning says so. WP-09b: the body's visual mesh and convex colliders (space_object_mesh.hpp) are built from the same
// data; a file without sphere triangles (the synthetic prefabs of the tests) gives sizes only.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"
#include "ksp/modules/space_object_mesh.hpp"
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
        int order = 100;  // PQSMod.order (ProceduralComet sorts by it, ProceduralComet.cs:30)
        int seed = 0;
        double deformity = 0.0, cutoff = 0.0, octaves = 0.0, persistence = 0.0, frequency = 0.0;
        std::vector<Value> values;
    };
    float radius = 0.0f;
    std::vector<Vector3f> verts;  // visualSphere (SphereBaseSO)
    // visualSphere with its triangles, convexSphere (the colliders) and ProceduralComet.optimizedCollider; null where the data has none
    std::shared_ptr<const SphereBase> visual, convex, optimized;
    std::string primaryMaterial, secondaryMaterial;  // names of the MATERIAL entries
    std::vector<Mod> mods;
};

// a UnityEngine.Material of the prefabs: what the shell needs to draw the body
struct SpaceObjectMaterial {
    struct Texture {
        std::string property, name;  // the Texture2D of KSP_x64_Data/resources.assets
        float scale[2] = {1, 1}, offset[2] = {0, 0};
    };
    struct Number {
        std::string name;
        float value[4] = {0, 0, 0, 0};
    };
    std::string name, shader;
    std::vector<Texture> textures;
    std::vector<Number> floats, colors;
};

// The procedural body of one object, in part space (PSpaceObject's transform keeps the part's)
struct SpaceObjectBody {
    bool comet = false;
    int seed = 0;
    float radius = 0.0f, volume = 0.0f, highestPoint = 0.0f;
    bool secondary = false;            // currentState 2: the secondary material with its glow
    float emissive[4] = {0, 0, 0, 0};  // _emissiveColor of a secondary body
    std::string material;              // the MATERIAL drawn
    SpaceObjectMesh visual;            // white vertex colours (no mod of the prefabs colours a vertex)
    std::vector<SpaceObjectSolid> solids;  // the colliders
    Vector3f centerOffset;             // the colliding mesh's bounds centre (ModuleComet's Part.CoMOffset)
    mutable std::shared_ptr<const void> hostCache;  // the host's physics shapes of `solids`
};

// where the extracted file lies (the host sets it; "" = none). The file is read once.
void SetSpaceObjectPrefabRoot(const std::string& extractionRoot);
const SpaceObjectPrefab* FindSpaceObjectPrefab(const std::string& name);  // "PA_C"; nullptr if there is no data
const SpaceObjectMaterial* FindSpaceObjectMaterial(const std::string& name);

// ProceduralAsteroid.Generate's draws from UnityEngine.Random and ProceduralSpaceObject.CreateMeshVisual's `volume`
float GenerateSpaceObjectVolume(const SpaceObjectPrefab& prefab, int seed, float radius);

// ProceduralAsteroid.Generate / ProceduralComet.Generate (`comet`) with their CreatePAsteroid / CreatePComet and PSpaceObject.Setup: the
// meshes of the body; `optimizeCollider` is CometVessel.optimizedCollider. Null without the sphere's triangles. Draws from
// UnityEngine.Random as the C# does.
std::shared_ptr<SpaceObjectBody> GenerateSpaceObject(const SpaceObjectPrefab& prefab, bool comet, int seed, float radius, bool optimizeCollider,
                                                     bool secondary);

// ModuleAsteroid.OnStart / ModuleComet.OnStart without the events; the caller guards against a second call (wasStarted)
void StartSpaceObjectModule(PartModule& module, bool comet, float& objectMass);

}  // namespace ksp
