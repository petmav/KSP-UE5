// WP-41a: the rays KSP casts in the editor against part colliders (Physics.Raycast of EditorLogicBase.pickPart, EditorLogic.checkAttach and Mouse.CheckHoveredPart;
// Collider.Raycast of EditorLogicBase.FindPartSurface), answered from the parts' collider shapes at the parts' current poses.
//
// Shapes, first that knows the part wins: the part's live model (the transforms its modules moved, switched-off variants left out), its .mu files
// (physics::MuPartColliders), and for a part without a readable model the box of its first drag cube, labelled FIXTURE as in the flight's physics.
//
// Unity / PhysX semantics kept: a ray that starts inside a collider does not hit it; triggers are hit (Physics.queriesHitTriggers); the distance is to the nearest
// surface; a MeshCollider is the convex hull of its vertices (every KSP part collider is convex). Changed against PhysX: the hull is Jolt's (hull tolerance 1e-3 m,
// no 255-vertex reduction), the arithmetic is double, so points differ by the rounding of either engine (UNVERIFIED against the game, no capture of editor rays).
//
// Cost: a bounding-sphere test per collider, then the exact test; the hulls are built once per part and pose of its model.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ksp/physics/vessel_physics.hpp"
#include "ksp/editor/editor_types.hpp"
#include "ksp/parts/part_colliders.hpp"

namespace ksp {
class Part;
namespace mu {
class PartModelRig;
}
}  // namespace ksp

namespace ksp::host {

// One convex collider in part space
struct PickShape {
    std::string name;         // the GameObject's name (Collider.name)
    std::string tag = "Untagged";
    int layer = 0;            // as the model file gives it
    int kind = 0;             // 0 box, 1 sphere, 2 capsule, 3 hull
    double c[3] = {};         // box / sphere / capsule centre; hull: centre of its bounding sphere
    double axis[3][3] = {};   // box axes; capsule: axis[0] is its axis
    double h[3] = {};         // box half extents
    double r = 0.0;           // sphere / capsule radius
    double half = 0.0;        // capsule: half length of the cylinder
    double bound = 0.0;       // bounding sphere radius about c
    struct Plane {
        double n[3];
        double d;
    };
    std::vector<Plane> planes;   // hull
    // nearest intersection of the ray o + t d (|d| = 1) from outside with 0 <= t <= maxT; `n` = the outward surface normal
    bool Ray(const double o[3], const double d[3], double maxT, double& t, double n[3]) const;
    static PickShape From(const mu::PartColliderShape& shape);
};

struct EditorPickHit {
    Part* part = nullptr;
    size_t shape = 0;
    float distance = 0.0f;
    Vector3f point{}, normal{};
};

class EditorPick {
public:
    using RigSource = std::function<const mu::PartModelRig*(Part&)>;                                   // the live model; null: not readable
    using ShapeSource = std::function<std::vector<mu::PartColliderShape>(const Part&)>;                // the model files; empty: not readable
    EditorPick(RigSource rig, ShapeSource files) : rig_(std::move(rig)), files_(std::move(files)) {}

    // Physics.Raycast over the parts; `layerOf` = the layer EditorLogic put the part on (GameObject.SetLayerRecursive(layer, true, 2097152): every object of
    // the part except those on layer 21). maxDistance <= 0: unlimited.
    std::optional<EditorPickHit> Raycast(const EditorRay& ray, float maxDistance, int layerMask, const std::vector<Part*>& parts, const std::function<int(Part&)>& layerOf);
    // EditorLogicBase.FindPartSurface (EditorLogicBase.cs:260, layerMask 0)
    float FindPartSurface(Part& p, const Vector3f& origin, const Vector3f& direction, const Vector3f& fromParent, const Vector3f& hitNormal, Vector3f& srfNormal);

    const std::vector<PickShape>& Shapes(Part& p);
    bool IsFixture(Part& p);                              // the drag-cube box stands in for the part's colliders
    void Forget(const Part* p) { cache_.erase(p); }
    void Clear() { cache_.clear(); }

private:
    struct Entry {
        uint32_t instanceID = 0;
        const mu::PartModelRig* rig = nullptr;
        uint64_t version = 0;
        bool fixture = false;
        int cube = -1;  // the drag cube of the fixture box
        std::vector<PickShape> shapes;
    };
    Entry& EntryOf(Part& p);
    RigSource rig_;
    ShapeSource files_;
    std::map<const Part*, Entry> cache_;
};

// The box that stands in for a part's renderers and, without a readable model, for its colliders: the drag cube with the most weight now, so a stowed
// parachute has its packed box. Among equals the last: LoadCubes reads the file backwards (DragCubeList.cs:899), so that is the file's first cube (a
// fresh parachute: three weights of 1, PACKED last; harness/captures/out2/part_database.json, table drag_cubes). DragCubeSystem measured centre and
// size from the renderers in the part's own axes.
int HeaviestDragCube(const Part& p);  // -1: the part has none
physics::ColliderProxy DragCubeBox(const Part& p);

}  // namespace ksp::host
