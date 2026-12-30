// WP-09b: the procedural mesh of an asteroid or comet and the convex colliders Unity makes of it. SphereBaseSO.CreateMesh (SphereBaseSO.cs:305)
// turns a unit sphere and one length per vertex into the mesh; SpaceObjectCollider (SpaceObjectCollider.cs) cuts that mesh into patches and
// gives each patch a convex MeshCollider of its own, so the body's hollows stay hollow. Pure geometry: no part, no physics world.
#pragma once

#include <array>
#include <vector>

#include "ksp/unity/vector.hpp"

namespace ksp {

// SphereBaseSO's `verts` positions and `tris` corner indices (game data, see space_object_prefabs.hpp)
struct SphereBase {
    std::vector<Vector3f> verts;
    std::vector<std::array<int, 3>> tris;
};

struct SpaceObjectMesh {
    std::vector<Vector3f> vertices, normals;
    std::vector<Vector2f> uv;       // empty without createUV (CreateMeshCollider)
    std::vector<int> triangles;     // 3 per triangle, in Unity's winding
};

// SphereBaseSO.cs:305 CreateMesh with its CalculateNormals; `lengths` has one value per vertex of the sphere
SpaceObjectMesh CreateSphereMesh(const SphereBase& sphere, const std::vector<float>& lengths, bool createUV);

// One convex MeshCollider "solid<i>": the hull is that of all `vertices` (PhysX cooks a convex mesh from the vertices alone; `triangles`
// are what the C# gives the mesh and may hold degenerate and stale entries, ported as they are)
struct SpaceObjectSolid {
    std::vector<Vector3f> vertices, normals;
    std::vector<int> triangles;
};

// SpaceObjectCollider.cs:525 GenCoroutine: chunks, links, march, the solids' meshes and the shared-edge fix, in one call (KSP spreads it over
// frames). Unity's RandomColor draws one UnityEngine.Random.onUnitSphere per solid for a debug colour; the caller does that.
std::vector<SpaceObjectSolid> BuildSpaceObjectSolids(const SpaceObjectMesh& mesh);

}  // namespace ksp
