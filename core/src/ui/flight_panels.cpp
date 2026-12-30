// WP-UE-02: see ksp/ui/flight_panels.hpp.
#include "ksp/ui/flight_panels.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/kerbals/kerbal_misc.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/trajectory.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui {

using Localizer = KSP::Localization::Localizer;

// ---- VesselAutopilotUI ----------------------------------------------------------------------------------------------------------

// C# VesselAutopilotUI.cs:28
VesselAutopilotUI::VesselAutopilotUI() {
    Instance = this;
    SetButtonTrue(0);
    events::GameEvents::onVesselChange.Add(this, &VesselAutopilotUI::OnVesselChange);
}

// C# VesselAutopilotUI.cs:44
VesselAutopilotUI::~VesselAutopilotUI() {
    events::GameEvents::onVesselChange.Remove(this, &VesselAutopilotUI::OnVesselChange);
    if (Instance == this) Instance = nullptr;
}

// VesselAutopilotUI.cs:48 (onKerbalLevelUp and OnGameSettingsApplied only re-run SetPilotSkill: no flight host raises them)
void VesselAutopilotUI::LateUpdate(Vessel& v) {
    if (requiresUpdate > 0) {
        requiresUpdate--;
        if (requiresUpdate == 0) SetPilotSkill(v);
    }
    Inputs in;
    in.sas = v.ActionGroups()[KSPActionGroup::SAS];
    in.controllable = v.IsControllable();
    in.eva = v.isEVA();
    in.autopilotEnabled = v.Autopilot().Enabled();
    in.mode = static_cast<int>(v.Autopilot().Mode());
    for (int i : activeModes)
        if (v.Autopilot().CanSetMode(static_cast<VesselAutopilot::AutopilotMode>(i))) in.canSetMode |= 1u << i;
    const Actions a = Update(in);
    if (a.disable) v.Autopilot().Disable();
    if (a.setMode >= 0) v.Autopilot().SetMode(static_cast<VesselAutopilot::AutopilotMode>(a.setMode));
}

VesselAutopilotUI::Actions VesselAutopilotUI::Update(const Inputs& in) {
    Actions a;
    uiIsActive = in.sas && in.controllable && !in.eva;  // ToggleUI
    if (!uiIsActive) return a;
    if (activeModes.empty()) {
        a.disable = in.autopilotEnabled;
        uiIsActive = false;
        return a;
    }
    if (activeModes.size() == 1) {
        modeButtons[0].shown = true;
        modeButtons[0].state = true;
        for (int i = 1; i < kButtons; i++) modeButtons[static_cast<size_t>(i)].shown = false;
        if (in.mode != static_cast<int>(VesselAutopilot::AutopilotMode::StabilityAssist))
            a.setMode = static_cast<int>(VesselAutopilot::AutopilotMode::StabilityAssist);
        return a;
    }
    for (int j = 0; j < kButtons; j++) {
        Button& b = modeButtons[static_cast<size_t>(j)];
        if (std::find(activeModes.begin(), activeModes.end(), j) != activeModes.end()) {  // :236 IsSkillActive
            b.shown = true;
            if ((in.canSetMode >> j) & 1u) {
                b.interactable = true;
                b.state = in.mode == j;
            } else {
                b.interactable = false;
            }
        } else {
            b.shown = false;
        }
    }
    return a;
}

// VesselAutopilotUI.cs:160
void VesselAutopilotUI::OnClickButton(Vessel& v, int buttonIndex) {
    const int mode = static_cast<int>(v.Autopilot().Mode());
    if (buttonIndex == mode)
        SetButtonTrue(buttonIndex);
    else if (v.Autopilot().SetMode(static_cast<VesselAutopilot::AutopilotMode>(buttonIndex)))
        SetButtonTrue(buttonIndex);
}

bool VesselAutopilotUI::Clickable(int i) const {
    return uiIsActive && i >= 0 && i < kButtons && modeButtons[static_cast<size_t>(i)].shown && modeButtons[static_cast<size_t>(i)].interactable;
}

// VesselAutopilotUI.cs:144
void VesselAutopilotUI::OnVesselChange(Vessel* v) {
    requiresUpdate = 20;
    if (v != nullptr) OnClickButton(*v, 0);
}

// VesselAutopilotUI.cs:173
void VesselAutopilotUI::SetButtonTrue(int btn) {
    for (int i = 0; i < kButtons; i++) {
        Button& b = modeButtons[static_cast<size_t>(i)];
        if (b.shown && b.interactable) b.state = i == btn;
    }
}

// VesselAutopilotUI.cs:212
void VesselAutopilotUI::SetPilotSkill(Vessel& v) {
    activeModes.clear();
    for (int i = 0; i < kButtons; i++)
        if (APSkillExtensions::AvailableAtLevel(static_cast<VesselAutopilot::AutopilotMode>(i), v)) activeModes.push_back(i);
}

// ---- patched conics -------------------------------------------------------------------------------------------------------------

// PatchRendering.cs:483
RelativityMode PatchRelativityMode(RelativityMode mode, bool endsFinal, bool mainBodyHasParentPatchBody, bool patchBodyIsMainBody,
                                   bool patchBodyIsOrHasFocusBody) {
    if (mode == RelativityMode::RELATIVE && endsFinal) mode = RelativityMode::LOCAL_AT_SOI_ENTRY_UT;
    if (mainBodyHasParentPatchBody) mode = RelativityMode::LOCAL_TO_BODIES;
    if (patchBodyIsMainBody) mode = RelativityMode::LOCAL_TO_BODIES;
    if (patchBodyIsOrHasFocusBody) mode = RelativityMode::LOCAL_TO_BODIES;
    return mode;
}

// PatchRendering.cs:316
PatchNodeFlags PatchNodesVisible(bool visible, const Orbit& patch) {
    using T = Orbit::PatchTransitionType;
    PatchNodeFlags f;
    f.end = visible && (patch.patchEndTransition == T::ENCOUNTER || patch.patchEndTransition == T::ESCAPE);
    f.ap = visible && patch.eccentricity < 1.0 && patch.timeToAp > 0.0 &&
           (patch.StartUT + patch.timeToAp < patch.EndUT || patch.patchEndTransition == T::FINAL) &&
           (patch.patchStartTransition != T::INITIAL || !(patch.vel.sqrMagnitude() < 25.0));
    f.pe = visible && patch.timeToPe > 0.0 && (patch.StartUT + patch.timeToPe < patch.EndUT || patch.patchEndTransition == T::FINAL) &&
           patch.PeR() > patch.referenceBody->Radius;
    f.refBody = visible && (patch.patchStartTransition == T::ENCOUNTER || patch.patchEndTransition == T::MANEUVER);
    return f;
}

namespace {

// PatchRendering.cs:455 (UpdatePR) up to the scaled-space conversion, and the MapNode captions (:339-375)
PatchView Patch(Orbit& patch, const CelestialBody* mainBody, const CelestialBody* focusBody, const Vector3d& centre) {
    using T = Orbit::PatchTransitionType;
    PatchView o;
    CelestialBody* ref = patch.referenceBody;
    CelestialBody* relativeTo = ref->referenceBody();
    Trajectory trajectory;
    trajectory.UpdateFromOrbit(patch, kPatchSamples);
    o.relativity = PatchRelativityMode(static_cast<RelativityMode>(GameSettings::CONIC_PATCH_DRAW_MODE),
                                       patch.patchEndTransition == T::FINAL, mainBody->HasParent(ref), ref == mainBody,
                                       focusBody != nullptr && (ref == focusBody || ref->HasChild(focusBody)));
    const double universalTime = Planetarium::GetUniversalTime();
    const double utAp = patch.StartUT + patch.timeToAp;
    std::vector<Vector3d> points(static_cast<size_t>(kPatchSamples));
    switch (o.relativity) {
        case RelativityMode::LOCAL_TO_BODIES:
            trajectory.GetPointsLocal(&points);
            o.pe = trajectory.GetPeriapsisLocal();
            o.ap = trajectory.GetApoapsisLocal();
            o.start = trajectory.GetPatchStartLocal();
            o.end = trajectory.GetPatchEndLocal();
            o.refBody = trajectory.GetRefBodyPosLocal();
            break;
        case RelativityMode::LOCAL_AT_SOI_ENTRY_UT:
        case RelativityMode::LOCAL_AT_SOI_EXIT_UT: {
            const double at = o.relativity == RelativityMode::LOCAL_AT_SOI_ENTRY_UT ? patch.StartUT : patch.EndUT;
            trajectory.GetPointsLocalAtUT(&points, relativeTo, at);
            o.pe = trajectory.GetPeriapsisLocalAtUT(relativeTo, at);
            o.ap = trajectory.GetApoapsisLocalAtUT(relativeTo, at);
            o.start = trajectory.GetPatchStartLocalAtUT(relativeTo, at);
            o.end = trajectory.GetPatchEndLocalAtUT(relativeTo, at);
            o.refBody = trajectory.GetRefBodyPosLocalAtUT(relativeTo, at);
            break;
        }
        case RelativityMode::RELATIVE:
            trajectory.GetPointsRelative(&points, relativeTo);
            o.pe = trajectory.GetPeriapsisRelative(relativeTo);
            o.ap = trajectory.GetApoapsisRelative(relativeTo);
            o.start = trajectory.GetPatchStartRelative(relativeTo);
            o.end = trajectory.GetPatchEndRelative(relativeTo);
            o.refBody = trajectory.GetRefBodyPosRelative(relativeTo);
            break;
        case RelativityMode::DYNAMIC: {
            const double from = std::max(universalTime, patch.StartUT), linearity = 2.0;  // PatchRendering.cs:91 dynamicLinearity
            trajectory.GetPointsLerped(&points, ref, relativeTo, from, patch.EndUT, linearity);
            o.pe = trajectory.GetPeriapsisLerped(ref, relativeTo, from, patch.EndUT, linearity);
            o.ap = trajectory.GetApoapsisLerped(ref, relativeTo, from, patch.EndUT, linearity);
            o.start = trajectory.GetPatchStartLerped(ref, relativeTo, from, patch.EndUT, linearity);
            o.end = trajectory.GetPatchEndLerped(ref, relativeTo, from, patch.EndUT, linearity);
            o.refBody = trajectory.GetRefBodyPosLerped(ref, relativeTo, from, patch.EndUT, linearity);
            break;
        }
    }
    for (Vector3d& p : points) p = p - centre;
    o.points = std::move(points);
    o.pe = o.pe - centre;
    o.ap = o.ap - centre;
    o.start = o.start - centre;
    o.end = o.end - centre;
    o.refBody = o.refBody - centre;
    o.referenceBodyId = ref->flightGlobalsIndex;
    o.startTransition = static_cast<int>(patch.patchStartTransition);
    o.endTransition = static_cast<int>(patch.patchEndTransition);
    o.startUT = patch.StartUT;
    o.endUT = patch.EndUT;
    if ((patch.patchEndTransition == T::ENCOUNTER || patch.patchEndTransition == T::ESCAPE) && patch.nextPatch != nullptr &&
        patch.nextPatch->referenceBody != nullptr)
        o.nextBodyId = patch.nextPatch->referenceBody->flightGlobalsIndex;
    auto time = [universalTime](double at) { return "T " + KSPUtil::PrintTime(universalTime - at, 3, true); };
    o.apCaption = Localizer::Format("#autoLOC_200022", {ref->displayName(), career::FormatNumber(patch.ApA(), "N0")}) + "\n" + time(utAp);
    o.peCaption = Localizer::Format("#autoLOC_200028", {ref->displayName(), career::FormatNumber(patch.PeA(), "N0")}) + "\n" +
                  time(patch.StartUT + patch.timeToPe);
    if (patch.patchEndTransition == T::ENCOUNTER && patch.nextPatch != nullptr)
        o.endCaption = Localizer::Format("#autoLOC_200007", {patch.nextPatch->referenceBody->displayName()}) + "\n" + time(patch.EndUT);
    else if (patch.patchEndTransition == T::ESCAPE)
        o.endCaption = Localizer::Format("#autoLOC_200010", {ref->displayName()}) + "\n" + time(patch.EndUT);
    else if (patch.patchEndTransition == T::IMPACT)
        o.endCaption = Localizer::Format("#autoLOC_200013", {ref->displayName()}) + "\n" + time(patch.EndUT);
    o.refBodyCaption = Localizer::Format("#autoLOC_7001301", {ref->displayName()});
    return o;
}

}  // namespace

// PatchedConicRenderer.cs:90
std::vector<PatchView> BuildPatches(PatchedConicSolver& solver, const Orbit& vesselOrbit, const CelestialBody* focusBody, const Vector3d& centre) {
    std::vector<PatchView> out;
    const CelestialBody* mainBody = vesselOrbit.referenceBody;
    int num = 0;
    for (size_t k = 0; k < solver.patches.size(); k++) {
        if (solver.patches[k]->activePatch && solver.patches[k]->referenceBody != nullptr) {
            PatchView v = Patch(*solver.patches[k], mainBody, focusBody, centre);
            v.index = v.colorIndex = static_cast<int>(k);
            v.nodes = PatchNodesVisible(true, *solver.patches[k]);
            out.push_back(std::move(v));
        }
        if (k < solver.flightPlan.size() && solver.flightPlan[k] == solver.patches[k]) num = static_cast<int>(k);
    }
    for (size_t l = 0; l < solver.flightPlan.size(); l++) {
        // A plan patch can be active and still have no body (see PatchedConics::_CalculatePatch): PatchRendering.UpdatePR
        // (PatchRendering.cs:455) throws on it in KSP and nothing is drawn.
        if (!solver.flightPlan[l]->activePatch || solver.flightPlan[l]->referenceBody == nullptr) continue;
        PatchView v = Patch(*solver.flightPlan[l], mainBody, focusBody, centre);
        v.index = static_cast<int>(l);
        v.flightPlan = true;
        v.visible = static_cast<int>(l) > num;
        v.colorIndex = std::max(static_cast<int>(l) - num, 0);
        v.nodes = PatchNodesVisible(v.visible, *solver.flightPlan[l]);
        out.push_back(std::move(v));
    }
    return out;
}

std::vector<ManeuverView> BuildManeuvers(const PatchedConicSolver& solver, const Orbit& vesselOrbit) {
    std::vector<ManeuverView> out;
    for (const auto& node : solver.maneuverNodes) {
        ManeuverView m;
        m.ut = node->UT;
        m.deltaV = node->DeltaV;
        m.burnDv = node->GetBurnVector(&vesselOrbit).magnitude();
        m.timeTo = node->UT - Planetarium::GetUniversalTime();
        out.push_back(m);
    }
    return out;
}

}  // namespace ksp::ui
