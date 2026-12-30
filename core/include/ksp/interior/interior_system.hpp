// WP-34a: the interiors of the flight scene: Part.SpawnIVA / DespawnIVA (Part.cs:2225), Vessel.SpawnCrew / DespawnCrew
// (Vessel.cs:2112), InternalCamera.cs and the IVA half of CameraManager.cs.
//
// Deviation (core/STATUS.md): KSP builds the interior of every crewed part when a vessel goes off rails. Core builds them only after
// they are asked for (Request), for the active vessel, so that a game that never looks inside pays nothing per frame.
#pragma once

#include <memory>
#include <optional>
#include <set>

#include "ksp/interior/internal_model.hpp"

namespace ksp {
class Vessel;
}

namespace ksp::interior {

// InternalCamera.cs. The fields' values are the C# initializers (the scene object's serialized values are not in the repo).
struct InternalCamera {
    float minZoom = 2.0f, baseZoom = 1.0f, maxZoom = 0.333f, modZoom = 0.5f;
    float minPitch = -30.0f, maxPitch = 60.0f, maxRot = 60.0f;
    float maxViewPointOffset = 0.1f;
    float currentZoom = 0.0f, currentFoV = 0.0f, currentPitch = 0.0f, currentRot = 0.0f, currentModZoom = 1.0f;
    float initialZoom = 60.0f;  // Camera.fieldOfView of the InternalSpace camera (not extracted: Unity's default)
    float orbitSensitivity = 0.0f, mouseZoomSensitivity = 0.0f;
    bool enabled = false;
    bool middleClickDouble = false;
    float middleClickEnd = 0.0f;
    Quaternionf localRotation = Quaternionf::identity();
    Vector3f shakeOffset = Vector3f::zero();  // CameraFX's position offset in the camera's parent frame (WP-47b)

    void Start();                        // :109
    void ManualReset(bool resetFov);     // :247
    void ResetCamera();                  // :256
    void SetFOV(float fieldOfView);      // :236
    void UpdateState();                  // :118
    void Update(float realTime);         // :131 (input and clamps; the transform of the flight camera is the system's)
};

struct Pose {
    Vector3f position;
    Quaternionf rotation = Quaternionf::identity();
};

class InteriorSystem {
public:
    InteriorSystem();
    ~InteriorSystem();
    InteriorSystem(const InteriorSystem&) = delete;
    InteriorSystem& operator=(const InteriorSystem&) = delete;

    Library library;
    InternalCamera camera;
    // the Kerbal IVA prefab's eye transform relative to the kerbal (Kerbal.cs:196 eyeInitialPos): a shell seam, the prefab is not in the repo
    Vector3f eyeInitialPos;
    std::optional<Vector3f> eyeInitialPosFemale;  // of kerbalFemale's prefab (WP-UE-66); unset: eyeInitialPos

    bool requested() const { return requested_; }
    void Request();                       // Vessel.SpawnCrew for the active vessel, and from now on for the vessel that is active
    void Close();                         // back to the flight camera, DespawnCrew everywhere
    void SpawnCrew(Vessel& v);            // Vessel.cs:2121
    void DespawnCrew(Vessel& v);          // Vessel.cs:2112
    bool SpawnIVA(Part& p);               // Part.cs:2225
    static InternalModel* ModelOf(const Part& p);

    void Update(float realTime);          // InternalModel.OnUpdate of the active vessel's parts, then InternalCamera.Update

    // CameraManager
    bool SetCameraIVA();                                                                    // :235
    bool SetCameraIVA(const std::shared_ptr<ProtoCrewMember>& kerbal, bool resetCamera);    // :272
    void NextCameraIVA();                                                                   // :335
    void SetCameraInternal(InternalModel& model, Node& target);                             // :367
    void LeaveInterior();
    bool InInterior() const;

    Part* activePart() const;             // activeInternalPart while an interior camera is on, else nullptr
    std::shared_ptr<ProtoCrewMember> activeKerbal() const { return activeKerbal_; }
    int activeKerbalIndex() const { return activeKerbalIndex_; }
    // the interior camera in the vessel's frame (InternalSpace); false outside the interior cameras
    bool CameraPose(Pose& out) const;

private:
    InternalSeat* SeatOf(const ProtoCrewMember& kerbal, Part** part) const;  // the spawned seat on the active vessel
    void SetActiveInternalSpace(Part* visiblePart);                          // Vessel.cs:4217
    void ApplyCamera();

    bool requested_ = false;
    Vessel* spawnedVessel_ = nullptr;
    size_t spawnedParts_ = 0;
    std::shared_ptr<ProtoCrewMember> activeKerbal_;
    int activeKerbalIndex_ = -1;
    Part* activePart_ = nullptr;     // checked against the active vessel's parts before use
    Node* switchTarget_ = nullptr;   // CameraMode.Internal: the camera transform of the active part
};

}  // namespace ksp::interior
