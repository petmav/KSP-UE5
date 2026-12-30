// WP-FIX-25: ActiveJointPivot (see include/ksp/physics/active_joint.hpp). Engine glue around the C# state machine: the poses are read in double from the
// parts' transforms, no managed float statement decides anything here.
#include "ksp/physics/active_joint.hpp"

#include "ksp/modules/module_docking_node.hpp"

#include <algorithm>

#include "ksp/events/game_events.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {

using GE = events::GameEvents;

namespace {
QuaternionD Unit(const Quaternionf& q) {
    const QuaternionD d(q);
    const double n = 1.0 / dotnet::Math::Sqrt(d.x * d.x + d.y * d.y + d.z * d.z + d.w * d.w);
    return QuaternionD(d.x * n, d.y * n, d.z * n, d.w * n);
}

// PartJoint.SetJointLimits (PartJoint.cs:359): the limit a joint has that no pivot has written to
constexpr float kJointLimit = 180.0f;
}  // namespace

ActiveJointPivot::ActiveJointPivot(ModuleGrappleNode& moduleHost) : moduleHost_(&moduleHost) { live_.push_back(this); }

ActiveJointPivot::~ActiveJointPivot() {
    live_.erase(std::remove(live_.begin(), live_.end(), this), live_.end());
    GE::onPartDie.Remove(this, &ActiveJointPivot::onPartDestroyed);
    GE::onPartDestroyed.Remove(this, &ActiveJointPivot::onPartDestroyed);
    GE::onPartPack.Remove(this, &ActiveJointPivot::onPartPack);
    GE::onPartUnpack.Remove(this, &ActiveJointPivot::JointReset);
    GE::onVesselWasModified.Remove(this, &ActiveJointPivot::onVesselModified);
    GE::onActiveJointNeedUpdate.Remove(this, &ActiveJointPivot::onActiveJointNeedUpdate);
}

// ActiveJointPivot.cs:22
std::shared_ptr<ActiveJointPivot> ActiveJointPivot::Create(ModuleGrappleNode& moduleHost) {
    std::shared_ptr<ActiveJointPivot> pivot(new ActiveJointPivot(moduleHost));
    pivot->startForRefNode();
    return pivot;
}

bool ActiveJointPivot::IsValid() { return hostPart_ != nullptr; }

ActiveJointDriveMode ActiveJointPivot::DriveMode() {
    DropLostJoint();
    return driveMode_;
}

// ActiveJoint.cs:120
void ActiveJointPivot::Terminate() {
    GE::onPartDie.Remove(this, &ActiveJointPivot::onPartDestroyed);
    GE::onPartDestroyed.Remove(this, &ActiveJointPivot::onPartDestroyed);
    GE::onPartPack.Remove(this, &ActiveJointPivot::onPartPack);
    GE::onPartUnpack.Remove(this, &ActiveJointPivot::JointReset);
    GE::onVesselWasModified.Remove(this, &ActiveJointPivot::onVesselModified);
    GE::onActiveJointNeedUpdate.Remove(this, &ActiveJointPivot::onActiveJointNeedUpdate);
    if (driveMode_ != ActiveJointDriveMode::NoJoint) SetDriveMode(ActiveJointDriveMode::Park);
    hostPart_ = nullptr;
    moduleHost_ = nullptr;
    pJoint_.reset();
    wait_ = 0;
}

// ActiveJoint.cs:145
void ActiveJointPivot::startForRefNode() {
    driveMode_ = ActiveJointDriveMode::NoJoint;
    hostPart_ = moduleHost_->GetHostPart();
    GE::onPartDie.Add(this, &ActiveJointPivot::onPartDestroyed);
    GE::onPartDestroyed.Add(this, &ActiveJointPivot::onPartDestroyed);
    if (!DockingEnvironment::SceneIsFlight()) return;
    // the coroutine startAfterJointsCreated runs up to its first yield at once: the joints of a part that has started are there
    if (hostPart_ != nullptr && hostPart_->fields.started) InitJoint();
    else wait_ = 1;
}

void ActiveJointPivot::TickAll() {
    const std::vector<ActiveJointPivot*> all(live_);
    for (ActiveJointPivot* p : all) {
        if (std::find(live_.begin(), live_.end(), p) == live_.end()) continue;
        if (p->hostPart_ != nullptr && !Part::IsLive(p->hostPart_)) {  // Unity's `hostPart != null`; its coroutines went with it
            p->pJoint_.reset();
            p->driveMode_ = ActiveJointDriveMode::NoJoint;
            p->Terminate();
            continue;
        }
        if (p->wait_ == 1 && p->hostPart_->fields.started) {
            p->wait_ = 0;
            p->InitJoint();
            if (p->pJoint_ && !p->pJoint_->child->fields.packed) p->JointReset(p->pJoint_->child);  // in KSP the parts start before their vessel is unpacked
        } else if (p->wait_ == 2) {
            p->wait_ = 0;
            p->hostPart_ = p->moduleHost_->GetHostPart();
            p->InitJoint();
        }
        p->DropLostJoint();
    }
}

// ActiveJoint.cs:198
void ActiveJointPivot::restartJoint() {
    if (hostPart_ != nullptr && Part::IsLive(hostPart_) && hostPart_->State() != PartStates::DEAD) wait_ = 2;
    else Terminate();
}

// ActiveJoint.cs:220
void ActiveJointPivot::InitJoint() {
    pJoint_.reset();
    const AttachNode* node = moduleHost_->GrappleNode();
    if (Part* p = node != nullptr ? findJointAtNode(*node) : nullptr) pJoint_ = physics::AttachJointOf(*p);
    if (pJoint_) {
        rest_ = QuaternionD::Inverse(Unit(pJoint_->target->fields.orgRot)) * Unit(pJoint_->child->fields.orgRot);
        GE::onPartPack.Add(this, &ActiveJointPivot::onPartPack);
        GE::onPartUnpack.Add(this, &ActiveJointPivot::JointReset);
        GE::onActiveJointNeedUpdate.Add(this, &ActiveJointPivot::onActiveJointNeedUpdate);
        driveMode_ = ActiveJointDriveMode::Park;
        // ActiveJointPivot.setupPivot (ActiveJointPivot.cs:40) changes the first ConfigurableJoint only: the two others of a large node still hold the parts
        limit_ = pivotRange_;
        stiff_ = pJoint_->internalJoints != 1;
        moduleHost_->OnJointInit(this);
    } else {
        GE::onVesselWasModified.Add(this, &ActiveJointPivot::onVesselModified);
        moduleHost_->OnJointInit(nullptr);
    }
}

namespace {
// ActiveJoint.findAttachJointForTargetPart (ActiveJoint.cs:300): the first part below `p`, depth first, whose attach joint is connected to `body`
Part* FindAttachJointForTargetPart(Part& p, const Part* body) {
    for (Part* c : p.children) {
        const std::optional<physics::PartJointSpec> j = physics::AttachJointOf(*c);
        if (j && j->targetBody == body) return c;
        if (Part* below = FindAttachJointForTargetPart(*c, body)) return below;
    }
    return nullptr;
}
}  // namespace

// ActiveJoint.cs:268
Part* ActiveJointPivot::findJointAtNode(const AttachNode& node) const {
    if (node.attachedPart == nullptr) return nullptr;
    if (node.attachedPart == hostPart_->parent) return hostPart_;
    if (node.owner == nullptr) return nullptr;
    if (node.owner->fields.physicalSignificance != 0) return FindAttachJointForTargetPart(*node.attachedPart, physics::RigidBodyPart(hostPart_));
    return node.owner;
}

// ActiveJoint.cs:353 (the modes a pivot is given: NoJoint, Park, Neutral)
void ActiveJointPivot::SetDriveMode(ActiveJointDriveMode m) {
    DropLostJoint();
    if (m != ActiveJointDriveMode::NoJoint && !pJoint_) return;
    if (m == ActiveJointDriveMode::NoJoint) {
        GE::onPartPack.Remove(this, &ActiveJointPivot::onPartPack);
        GE::onPartUnpack.Remove(this, &ActiveJointPivot::JointReset);
        GE::onActiveJointNeedUpdate.Remove(this, &ActiveJointPivot::onActiveJointNeedUpdate);
    } else if (m == ActiveJointDriveMode::Park) {
        applyCoordsUpdate();
    }
    SetMode(m);
}

void ActiveJointPivot::SetMode(ActiveJointDriveMode m) {
    if (m == driveMode_) return;
    const bool free = Free();
    driveMode_ = m;
    moduleHost_->OnDriveModeChanged(m);
    // a joint that is gone needs no word from here: the event that took it rebinds the vessel
    if (m != ActiveJointDriveMode::NoJoint && free != Free() && jointChanged && pJoint_->child->vessel != nullptr) jointChanged(*pJoint_->child->vessel);
}

// PartJoint.DestroyJoint (PartJoint.cs:427) tells the pivot through onPartJointBreak. The joints are data here and go with the tree: a joint is destroyed when its
// child has another parent or none (Part.Undock, decouple, SetHierarchyRoot of a docking) or one of the two parts is gone
void ActiveJointPivot::DropLostJoint() {
    if (!pJoint_ || driveMode_ == ActiveJointDriveMode::NoJoint) return;
    const Part* child = pJoint_->child;
    if (Part::IsLive(child) && Part::IsLive(pJoint_->parent) && child->parent == pJoint_->parent) return;
    GE::onPartPack.Remove(this, &ActiveJointPivot::onPartPack);
    GE::onPartUnpack.Remove(this, &ActiveJointPivot::JointReset);
    GE::onActiveJointNeedUpdate.Remove(this, &ActiveJointPivot::onActiveJointNeedUpdate);
    SetMode(ActiveJointDriveMode::NoJoint);
    pJoint_.reset();
    restartJoint();
}

// ActiveJoint.cs:400
void ActiveJointPivot::onPartDestroyed(Part* p) {
    if (p == hostPart_) Terminate();
}

// ActiveJoint.cs:408
void ActiveJointPivot::onVesselModified(Vessel* v) {
    if (hostPart_ == nullptr || !Part::IsLive(hostPart_) || hostPart_->State() == PartStates::DEAD) {
        Terminate();
        return;
    }
    if (v != hostPart_->vessel) return;
    if (driveMode_ == ActiveJointDriveMode::NoJoint) {
        GE::onVesselWasModified.Remove(this, &ActiveJointPivot::onVesselModified);
        restartJoint();
    } else {
        applyCoordsUpdate();
    }
}

// ActiveJoint.cs:441 (sent for every part that is packed, of any vessel)
void ActiveJointPivot::onPartPack(Part* p) {
    if (!pJoint_) return;
    if (p != pJoint_->host) {
        applyCoordsUpdate();
        return;
    }
    if (driveMode_ == ActiveJointDriveMode::Neutral) SetDriveMode(ActiveJointDriveMode::Park);
    JointReset(p);  // Part.Pack: attachJoint.SetUnbreakable (Part.cs:3779), after the event
}

// PartJoint.SetUnbreakable (PartJoint.cs:315) by Part.Pack and Part.ResetJoints: SetJointLimits gives the pivot's joint the motions and limits of any other
void ActiveJointPivot::JointReset(Part* p) {
    if (!pJoint_ || p != pJoint_->child) return;
    limit_ = kJointLimit;
    stiff_ = pJoint_->internalJoints != 1 || pJoint_->rigid || p->fields.rigidAttachment;
}

// ActiveJoint.cs:456
void ActiveJointPivot::onActiveJointNeedUpdate(Vessel* v) {
    if (hostPart_ != nullptr && v == hostPart_->vessel) applyCoordsUpdate();
}

// ActiveJoint.cs:511: the pristine poses (orgPos / orgRot) of the child and what hangs from it follow the swing, about the joint's anchor. Parked, the parts
// stand still against each other (the C# follows the flexing of the spring)
void ActiveJointPivot::applyCoordsUpdate() {
    if (!pJoint_ || !Free()) return;
    Part& child = *pJoint_->child;
    const Part& target = *pJoint_->target;
    const QuaternionD now = Unit(target.fields.orgRot) * QuaternionD::Inverse(Unit(target.partTransform.rotation)) * Unit(child.partTransform.rotation);
    const QuaternionD org = Unit(child.fields.orgRot);
    const QuaternionD dRot = now * QuaternionD::Inverse(org);
    const Vector3d pivot = Vector3d(child.fields.orgPos) + org * Vector3d(pJoint_->anchors[0]);
    std::vector<Part*> stack{&child};  // ActiveJoint.recurseCoordUpdate (ActiveJoint.cs:573)
    while (!stack.empty()) {
        Part* p = stack.back();
        stack.pop_back();
        p->fields.orgPos = (dRot * (Vector3d(p->fields.orgPos) - pivot) + pivot).ToVector3f();
        p->fields.orgRot = (dRot * QuaternionD(p->fields.orgRot)).ToQuaternionf();
        stack.insert(stack.end(), p->children.begin(), p->children.end());
    }
}

// ActiveJointPivot.cs:53
void ActiveJointPivot::SetPivotAngleLimit(float maxDegrees) {
    pivotRange_ = maxDegrees;
    if (driveMode_ == ActiveJointDriveMode::NoJoint) return;
    limit_ = maxDegrees;
    if (Free() && jointChanged && pJoint_->child->vessel != nullptr) jointChanged(*pJoint_->child->vessel);
}

// ActiveJointPivot.cs:75
Quaternionf ActiveJointPivot::GetLocalPivotRotation() {
    if (!pJoint_ || hostPart_ == nullptr) return Quaternionf::identity();
    return UnityNative::Inverse(hostPart_->partTransform.rotation) * pJoint_->host->partTransform.rotation * UnityNative::LookRotation(pJoint_->axis, pJoint_->secAxis);
}

bool ActiveJointPivot::FreePivot(const physics::PartJointSpec& j, physics::PivotSpec& out) {
    // WP-FIX-27: the attach joint between two docked ports that are not locked, or that still turn: a hinge about the child's up axis, the one
    // SetTargetRotationLocal(AngleAxis(angle, Vector3.up)) turns it about (ModuleDockingNode.cs:1563-1564)
    if (j.child != nullptr && j.internalJoints >= 1 && j.kind == physics::JointKind::Attach) {
        PartModuleList& modules = j.child->Modules();
        for (size_t i = 0; i < modules.Count(); ++i) {
            auto* port = dynamic_cast<ModuleDockingNode*>(modules.GetModule(i));
            if (port == nullptr || !port->DrivesJoint(*j.child, j.parent)) continue;
            constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
            out.driven = true;
            out.axis = Vector3f(0.0f, 1.0f, 0.0f);
            out.secAxis = Vector3f(1.0f, 0.0f, 0.0f);
            out.driveAngle = static_cast<double>(port->driveTargetAngle) * kDegToRad;
            out.breakFactor = port->partJointUnbreakable ? 10.0f : 1.0f;
            return true;
        }
    }
    for (const ActiveJointPivot* p : live_) {
        if (!p->Free() || p->pJoint_->child != j.child || p->pJoint_->parent != j.parent || j.internalJoints != 1) continue;
        out.rest = p->rest_;
        out.axis = p->pJoint_->axis;
        out.secAxis = p->pJoint_->secAxis;
        out.halfAngle = static_cast<double>(p->limit_) * (3.14159265358979323846 / 180.0);
        return true;
    }
    return false;
}

}  // namespace ksp
