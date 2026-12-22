// WP-UE-02: two more flight-UI models beside ksp/ui/flight_hud.hpp.
//   VesselAutopilotUI   VesselAutopilotUI.cs   which SAS mode buttons are shown, usable and lit, and the click
//   patch rendering     PatchedConicRenderer.cs / PatchRendering.cs   what the map view draws of a vessel's conic patches and flight plan
// The sample points are Trajectory's (ksp/orbit/trajectory.hpp); the line material, colours and Vectrosity's spline are the shell's.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/vessel/vessel_autopilot.hpp"

namespace ksp {
class CelestialBody;
class PatchedConicSolver;
class Vessel;
}

namespace ksp::ui {

class VesselAutopilotUI {
public:
    static constexpr int kButtons = 10;                   // one per VesselAutopilot.AutopilotMode
    static inline const VesselAutopilotUI* Instance = nullptr;  // the flight scene's, for the view (not a C# member)

    struct Button {
        bool shown = true, interactable = true, state = false;  // gameObject.activeSelf, Button.interactable, StateBool
    };
    std::array<Button, kButtons> modeButtons{};
    bool uiIsActive = true;                               // canvas.enabled
    int requiresUpdate = 20;                              // :14 updateWaitFrames
    std::vector<int> activeModes;                         // :18

    VesselAutopilotUI();                                  // :28 Start (and the onVesselChange subscription)
    ~VesselAutopilotUI();                                 // :44
    VesselAutopilotUI(const VesselAutopilotUI&) = delete;
    VesselAutopilotUI& operator=(const VesselAutopilotUI&) = delete;

    // what LateUpdate reads of the vessel, and what it asks of its autopilot
    struct Inputs {
        bool sas = false, controllable = false, eva = false, autopilotEnabled = false;
        int mode = 0;
        uint32_t canSetMode = 0;                          // bit i: VesselAutopilot.CanSetMode(i)
    };
    struct Actions {
        bool disable = false;                             // Autopilot.Disable()
        int setMode = -1;                                 // Autopilot.SetMode(setMode)
    };

    void LateUpdate(Vessel& v);                           // :50
    Actions Update(const Inputs& in);                     // :50 after the wait, on plain values
    void OnClickButton(Vessel& v, int buttonIndex);       // :158
    bool Clickable(int buttonIndex) const;                // what the pointer can reach: canvas, button object, interactable

private:
    void OnVesselChange(Vessel* v);                       // :142
    void SetButtonTrue(int btn);                          // :171
    void SetPilotSkill(Vessel& v);                        // :196
};

// ---- patched conics on the map --------------------------------------------------------------------------------------------------
constexpr int kPatchSamples = 48;                         // PatchedConicRenderer.cs:10

enum class RelativityMode : int { LOCAL_TO_BODIES, LOCAL_AT_SOI_ENTRY_UT, LOCAL_AT_SOI_EXIT_UT, RELATIVE, DYNAMIC };  // PatchRendering.cs:10

// PatchRendering.cs:483-496: the mode a patch is drawn in, from the renderer's mode and where the bodies sit
RelativityMode PatchRelativityMode(RelativityMode rendererMode, bool endsFinal, bool mainBodyHasParentPatchBody, bool patchBodyIsMainBody,
                                   bool patchBodyIsOrHasFocusBody);

// PatchRendering.cs:316-337: MapNode visibility, CanDrawAnyNode() true (the map is shown and the patch is active)
struct PatchNodeFlags {
    bool ap = false, pe = false, end = false, refBody = false;
};
PatchNodeFlags PatchNodesVisible(bool visible, const Orbit& patch);

struct PatchView {
    int index = 0;                                        // position in solver.patches / solver.flightPlan
    bool flightPlan = false, visible = true;
    int colorIndex = 0;                                   // MapView.PatchColors index (GetPatchColor)
    int referenceBodyId = -1, nextBodyId = -1;            // nextBodyId: the body of an ENCOUNTER / ESCAPE patch's next patch
    int startTransition = 0, endTransition = 0;           // Orbit.PatchTransitionType
    RelativityMode relativity = RelativityMode::LOCAL_TO_BODIES;
    double startUT = 0.0, endUT = 0.0;
    std::vector<Vector3d> points;                         // world metres minus the dominant body's position
    Vector3d ap, pe, start, end, refBody;
    PatchNodeFlags nodes;
    std::string apCaption, peCaption, endCaption, refBodyCaption;
};

struct ManeuverView {
    double ut = 0.0;
    Vector3d deltaV;                                      // radial / normal / prograde, ManeuverNode.DeltaV
    double burnDv = 0.0;                                  // |GetBurnVector(orbit)|
    double timeTo = 0.0;                                  // UT - now
};

// PatchedConicRenderer.LateUpdate (:90-180) with the map shown: the active patches, then the flight plan's. `focusBody` =
// PlanetariumCamera.target.GetReferenceBody(); `centre` = the dominant body's position.
std::vector<PatchView> BuildPatches(PatchedConicSolver& solver, const Orbit& vesselOrbit, const CelestialBody* focusBody, const Vector3d& centre);
std::vector<ManeuverView> BuildManeuvers(const PatchedConicSolver& solver, const Orbit& vesselOrbit);

}  // namespace ksp::ui
