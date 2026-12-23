// WP-40: EditorGizmos/GizmoOffset.cs and GizmoRotate.cs -- the maths of the editor's offset and rotate gizmos: coordinate system (world / self),
// grid and angle snapping, the drag deltas handed to the editor callbacks. The gizmo prefab (handles, hover / drag state, the camera facing
// culling of GizmoOffset.LateUpdate, screen-space scaling, the flight-scene Update follow) is the engine shell's: a drag is driven through
// OnHandleMoveStart / OnHandleMove / OnHandleMoveEnd and OnHandleRotateStart / OnHandleRotate / OnHandleRotateEnd, which are the C# handler bodies.
#pragma once

#include <functional>

#include "ksp/editor/editor_types.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp::EditorGizmos {

// The Transform a gizmo is attached to (the editor passes the selected part's reference transform) and the Transform it is a child of
struct GizmoHost {
    PartTransform* transform = nullptr;   // host
    PartTransform* parent = nullptr;      // host.parent (null: the transform is a root)
    Part* part = nullptr;                 // set when `transform` is this part's own transform: the parts below it follow its moves
    void set_position(const Vector3f& v) const;        // Transform.position = v
    void set_rotation(const Quaternionf& q) const;     // Transform.rotation = q
    Vector3f localPosition() const;                    // Transform.localPosition
    void set_localPosition(const Vector3f& v) const;   // Transform.localPosition = v
};

// GizmoOffset.cs:6
class GizmoOffset {
public:
    float gridSnapInterval = 0.2f;        // :20
    float gridSnapIntervalFine = 0.1f;    // :22
    bool useGrid = false;                 // :24
    PartTransform transform{};            // the gizmo's own transform
    GizmoHost host;                       // :28
    Quaternionf rotOffset = Quaternionf::identity();   // :77
    std::function<void(const Vector3f&)> onGizmoMove = [](const Vector3f&) {};    // :90
    std::function<void(const Vector3f&)> onGizmoMoved = [](const Vector3f&) {};   // :90
    bool isDragging = false;              // :40
    Vector3f trfPos0{}, offset0{}, offset{};   // :42-46
    static inline UnityEngine::Space coordSpace = UnityEngine::Space::World;   // :48 (`private static Space coordSpace;` = World)

    float SnapInterval() const;                                     // :51
    bool IsDragging() const { return isDragging; }                  // :63
    UnityEngine::Space CoordSpace() const { return coordSpace; }    // :65
    // :78 Attach(host, rotOffset, onMove, onMoved)
    static GizmoOffset Attach(const GizmoHost& host, const Quaternionf& rotOffset, std::function<void(const Vector3f&)> onMove,
                              std::function<void(const Vector3f&)> onMoved);
    void OnHandleMoveStart();                                       // :146
    void OnHandleMove(const Vector3f& axis, float distance);        // :166
    void OnHandleMoveEnd();                                         // :173
    void onEditorSnapChanged(bool useSnap) { useGrid = useSnap; }   // :188
    void SetCoordSystem(UnityEngine::Space space);                  // :193
    void SnapToGrid();                                              // :212
};

// GizmoRotate.cs:6
class GizmoRotate {
public:
    float gridSnapInterval = 15.0f;       // :16
    float gridSnapIntervalFine = 5.0f;    // :18
    bool useAngleSnap = false;            // :20
    PartTransform transform{};            // the gizmo's own transform
    GizmoHost host;                       // :26
    Vector3f pivot{};                     // :24
    Quaternionf rot0 = Quaternionf::identity();      // :83
    Quaternionf hostRot0 = Quaternionf::identity();  // :83
    Quaternionf rotOffset = Quaternionf::identity(); // :83
    std::function<void(const Quaternionf&)> onGizmoRotate = [](const Quaternionf&) {};    // :90
    std::function<void(const Quaternionf&)> onGizmoRotated = [](const Quaternionf&) {};   // :90
    bool isDragging = false;              // :42
    static inline UnityEngine::Space coordSpace = UnityEngine::Space::Self;   // :14

    UnityEngine::Space CoordSpace() const { return coordSpace; }   // :44
    float SnapDegrees() const;                                     // :46
    const Quaternionf& HostRot0() const { return hostRot0; }       // :58
    bool IsDragging() const { return isDragging; }                 // :60
    // :73 Attach(host, pivotPoint, rotOffset, onRotate, onRotated)
    static GizmoRotate Attach(const GizmoHost& host, const Vector3f& pivotPoint, const Quaternionf& rotOffset,
                              std::function<void(const Quaternionf&)> onRotate, std::function<void(const Quaternionf&)> onRotated);
    void Start() { rot0 = transform.rotation; }                    // :94
    void OnHandleRotateStart();                                    // :130
    void OnHandleRotate(const Vector3f& axis, float dAngle);       // :151
    void OnHandleRotateEnd(const Vector3f& axis, float deltaAngle);   // :163
    void onAngleSnapChanged(bool useSnap) { useAngleSnap = useSnap; }   // :180
    void SetCoordSystem(UnityEngine::Space space);                 // :185
    void SnapToGrid();                                             // :203
};

}  // namespace ksp::EditorGizmos
