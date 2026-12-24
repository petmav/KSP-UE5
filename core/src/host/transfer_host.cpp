// WP-07b: see transfer_host.hpp.
#include "transfer_host.hpp"

#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_transfer.h"

namespace ksp::host {

TransferHost::TransferHost() {
    tool.activeVessel = [this] { return vessel_; };
    tool.nodeEditLocked = [] { return !InputLockManager::IsUnlocked(ControlTypes::MANNODE_ADDEDIT); };
}

// The availability test of ManeuverTool.cs:138 (the button is not there in a scenario or below these facility levels)
bool TransferHost::Available() {
    if (GameVariables::Instance == nullptr || ScenarioUpgradeableFacilities::Instance == nullptr) return true;
    return GameVariables::Instance->ManeuverToolAvailable(
               ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::TrackingStation)) &&
           GameVariables::Instance->UnlockedFlightPlanning(
               ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::MissionControl));
}

void TransferHost::Frame(Vessel* vessel, PatchedConicSolver* solver, double realDelta) {
    vessel_ = ui::ToolVessel{};
    if (vessel != nullptr) {
        vessel_.exists = true;
        vessel_.id = vessel->persistentId;
        vessel_.situation = static_cast<int>(vessel->situation);
        vessel_.orbit = vessel->orbitDriver != nullptr ? &vessel->orbit() : nullptr;
        vessel_.solver = solver;
        vessel_.displayName = vessel->GetDisplayName();
    }
    tool.Update(realDelta);
}

bool TransferHost::Command(const kspcore_command& c) {
    switch (c.kind) {
        case KSPCORE_CMD_TRANSFER_OPEN:
            if (c.i0 == 0)
                tool.Close();
            else if (Available())
                tool.Open();
            return true;
        case KSPCORE_CMD_TRANSFER_TARGET: {
            const auto& bodies = FlightGlobals::Bodies();
            for (CelestialBody* b : bodies)
                if (b->flightGlobalsIndex == c.i0) tool.SelectTarget(*b);
            return true;
        }
        case KSPCORE_CMD_TRANSFER_POSITION: tool.SelectPosition(c.i0); return true;
        case KSPCORE_CMD_TRANSFER_CANCEL: tool.Cancel(); return true;
        case KSPCORE_CMD_TRANSFER_RECALCULATE: tool.Recalculate(); return true;
        case KSPCORE_CMD_TRANSFER_CREATE: tool.CreateManeuver(); return true;
        case KSPCORE_CMD_TRANSFER_ANSWER: tool.Answer(static_cast<ui::ToolAnswer>(c.i0)); return true;
        case KSPCORE_CMD_TRANSFER_WARP: tool.WarpToDeparture(); return true;
        default: return false;
    }
}

}  // namespace ksp::host
