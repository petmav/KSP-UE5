// WP-33d: a part entering and leaving a flying vessel's tree (EVA construction).
#include <algorithm>

#include "ksp/events/game_events.hpp"
#include "ksp/modules/module_command.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {
using GE = GameEvents;

// Part.cs:2540. The Rigidbody, collision and highlighter lines are the physics host's (it rebinds the vessel on onVesselWasModified) and the
// shell's; the WaitForStart coroutine (:2610) is the caller's StartVesselInFlight. transform.SetParent is implied by physicalSignificance.
void Part::OnAttachFlight(Part* newParent) {
    if (newParent == nullptr || newParent->vessel == nullptr) return;
    parent = newParent;
    vessel = newParent->vessel;
    onPartAttach(newParent);
    vessel->parts.push_back(this);
    newParent->addChild(this);
    if ((static_cast<int>(vessel->vesselType) <= static_cast<int>(VesselType::Debris) || vessel->vesselType == VesselType::DroppedPart) &&
        fields.vesselType > static_cast<int32_t>(VesselType::Debris)) {
        vessel->vesselType = static_cast<VesselType>(fields.vesselType);
        // the CommNetVessel a new command part would add (:2556) is the host's scenario's, at the next load
        if (auto* command = dynamic_cast<ModuleCommand*>(FindModuleOfClass("ModuleCommand"))) command->UpdateControlState();
    }
    if (vessel->rootPart != nullptr) {
        Game* game = HighLogic::CurrentGame();
        fields.flightID = ShipConstruction::GetUniqueFlightID(game != nullptr ? game->flightState.get() : nullptr);
    }
    if (fields.physicalSignificance != static_cast<int32_t>(Part_PhysicalSignificance::FULL)) hasRigidbody = false;
    else hasRigidbody = true;
    set_State(PartStates::IDLE);
    fields.ResumeState = static_cast<int32_t>(PartStates::IDLE);
    fields.PreFailState = static_cast<int32_t>(PartStates::IDLE);
    // the part is loaded again: its entry among the unloaded ids is over. It names a snapshot of an earlier save's ProtoVessel, which the C#
    // reference keeps alive and core frees (found by the sanitizer run of WP-33d)
    SaveEnvironment::Current().persistentIds.persistentUnloadedPartIds.Remove(fields.persistentId);
    connected_ = true;
    attached_ = true;
    UpdateOrgPosAndRot(newParent->vessel->rootPart);
    InitializeModules();
    GE::onVesselWasModified.Fire(vessel);
    GE::onVesselPartCountChanged.Fire(vessel);
}

// Part.cs:2652. Decoupling takes the part out of vessel.parts; the colliders, joints and buoyancy go with the physics host's rebind.
void Part::OnDetachFlight() {
    if (vessel == nullptr) return;
    onPartDetach();
    set_State(PartStates::CARGO);
    fields.ResumeState = static_cast<int32_t>(PartStates::CARGO);
    fields.PreFailState = static_cast<int32_t>(PartStates::CARGO);
    Decoupling(0.0f);
    if (parent != nullptr) parent->removeChild(this);
    RemoveFromSymmetry();
    connected_ = false;
    Vessel* left = vessel;
    hasRigidbody = false;
    GE::onVesselWasModified.Fire(left);
    parent = nullptr;
    vessel = nullptr;
}

}  // namespace ksp
