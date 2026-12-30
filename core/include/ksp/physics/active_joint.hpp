// WP-FIX-25: ActiveJointPivot (ActiveJoint.cs, ActiveJointPivot.cs), the "Free Pivot" of a claw, on the reduced model.
//
// KSP keeps one ConfigurableJoint between two parts and changes its swing drive: parked, a spring of PartJoint.stiffness holds the pose the parts have; neutral, no
// spring: the parts swing freely about the claw's point, up to pivotRange away from the pose the joint was made in (a cone), and cannot twist. Here:
//   parked    the joint is a weld like every attach joint (the wobble of the spring is not reproduced);
//   neutral   VesselPhysicsOptions::freePivot reports the joint, the vessel is rebound with the two sides as bodies of their own and a cone joint
//             (PhysicsWorld::CreateConeConstraint) between them; parking again rebinds it welded in the pose it has then.
//
// Which joint it is (findJointAtNode) is the C#'s, also where that surprises: a claw that grabbed a part of its own ship frees the joint to its OWN parent.
// The limit too: PartJoint.SetUnbreakable, run by every Part.Pack and Part.Unpack, writes the joint's limits anew (180 degrees, PartJoint.cs:364), so a claw's
// pivot has its 30 degrees from the grab until the first time warp or loading, and no limit after that.
//
// Differences: the pose a parked pivot leaves in orgPos / orgRot is taken from the parts as they stand (the C# undoes its last swing and applies the new one, in
// the vessel's axes: the same numbers up to rounding, but wrong after a docking has given the vessel another root); the limit has no rebound (bounciness 0.1);
// the twist is locked, KSP's is the stiff undamped spring of the X drive.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "ksp/math/quaterniond.hpp"
#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/physics/vessel_physics.hpp"

namespace ksp {

class ActiveJointPivot final : public IGrapplePivot {
public:
    // the pivot (ActiveJointPivot.cs:22) at the claw's grapple node (ModuleGrappleNode::GrappleNode, wherever the node is kept)
    static std::shared_ptr<ActiveJointPivot> Create(ModuleGrappleNode& moduleHost);
    ~ActiveJointPivot() override;
    ActiveJointPivot(const ActiveJointPivot&) = delete;
    ActiveJointPivot& operator=(const ActiveJointPivot&) = delete;

    bool IsValid() override;                                // ActiveJoint.cs:99
    ActiveJointDriveMode DriveMode() override;              // ActiveJoint.cs:97
    void SetDriveMode(ActiveJointDriveMode m) override;     // ActiveJoint.cs:353
    void SetPivotAngleLimit(float maxDegrees) override;     // ActiveJointPivot.cs:53
    void Terminate() override;                              // ActiveJoint.cs:120
    Quaternionf GetLocalPivotRotation() override;           // ActiveJointPivot.cs:75

    // PartJoint of the pivot now (none: the claw holds nothing, or the part it holds has no joint), its limit now in degrees
    const std::optional<physics::PartJointSpec>& Joint() const { return pJoint_; }
    float Limit() const { return limit_; }

    // VesselPhysicsOptions::freePivot: whether attach joint `j` is the joint of a pivot that is free now, with its cone
    static bool FreePivot(const physics::PartJointSpec& j, physics::PivotSpec& out);
    // one Unity frame of the coroutines (startAfterJointsCreated, waitAndRestart) and of the joints destroyed since (PartJoint.DestroyJoint)
    static void TickAll();
    // the vessel whose joint became free or stiff: its bodies are to be made again (VesselPhysicsHost::RequestRebind)
    static inline std::function<void(Vessel&)> jointChanged;

private:
    explicit ActiveJointPivot(ModuleGrappleNode& moduleHost);
    void startForRefNode();                                 // ActiveJoint.cs:145
    void InitJoint();                                       // ActiveJoint.cs:220
    void restartJoint();                                    // ActiveJoint.cs:198
    Part* findJointAtNode(const AttachNode& node) const;    // ActiveJoint.cs:268: the part whose attach joint it is
    void applyCoordsUpdate();                               // ActiveJoint.cs:511
    void onPartDestroyed(Part* p);                          // ActiveJoint.cs:400
    void onVesselModified(Vessel* v);                       // ActiveJoint.cs:408
    void onPartPack(Part* p);                               // ActiveJoint.cs:441
    void onActiveJointNeedUpdate(Vessel* v);                // ActiveJoint.cs:456
    void JointReset(Part* p);                               // onPartUnpack: PartJoint.SetUnbreakable (PartJoint.cs:315) on the joint
    void DropLostJoint();                                   // the joint's two parts are no longer parent and child: onPartJointBreak (ActiveJoint.cs:432)
    void SetMode(ActiveJointDriveMode m);
    bool Free() const { return driveMode_ == ActiveJointDriveMode::Neutral && pJoint_.has_value() && !stiff_; }

    ModuleGrappleNode* moduleHost_ = nullptr;
    Part* hostPart_ = nullptr;
    std::optional<physics::PartJointSpec> pJoint_;
    QuaternionD rest_ = QuaternionD::identity();            // the child's rotation in its parent's axes when the joint was made: the cone's centre
    ActiveJointDriveMode driveMode_ = ActiveJointDriveMode::NoJoint;
    float pivotRange_ = 60.0f;                              // ActiveJointPivot.cs:11
    float limit_ = 180.0f;                                  // angularYLimit.limit / angularZLimit.limit
    bool stiff_ = false;                                    // angularYMotion Locked (Part.rigidAttachment, PartJoint.cs:361), or two more sub-joints hold the parts
    int wait_ = 0;                                          // 1: startAfterJointsCreated, 2: waitAndRestart
    static inline std::vector<ActiveJointPivot*> live_;
};

}  // namespace ksp
