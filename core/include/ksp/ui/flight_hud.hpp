// WP-UE-04: the engine-independent view-models of the flight HUD and of the map view (ue5/DESIGN.md D1, 1.3, 6.3).
//
// Ported from the decompiled UI MonoBehaviours, statement for statement, with the Unity objects they write replaced by plain
// fields (a marker's GameObject.activeSelf, Transform.localPosition, the material's _Opacity; a TextMeshProUGUI's text). What
// the C# reads from the scene (FlightGlobals, the active vessel's ReferenceTransform, FlightCamera, the main body's transform)
// is one input struct per class, filled each frame by GatherFlightHud (ksp/ui/flight_hud.hpp, src/ui/hud_gather.cpp) or by a
// test. Nothing here touches the simulation: the shell (WP-UE-14 / 15) only draws what these classes hold.
//
//   NavBall               KSP/UI/Screens/Flight/NavBall.cs              navball rotation, attitude gymbal, 8 marker vectors, heading text
//   NavBallBurnVector     KSP/UI/Screens/Flight/NavBallBurnVector.cs    the maneuver marker, its off-ball arrow, the dV readout
//   SpeedDisplay          KSP/UI/Screens/Flight/SpeedDisplay.cs         speed mode title and speed text
//   AltitudeTumbler       KSP/UI/Screens/Flight/AltitudeTumbler.cs      ASL / AGL mode and the value fed to the tumbler
//   Tumbler               KSP/UI/Screens/Tumbler.cs (+ uGUITumblerObject.cs) the digit drums of the altimeter
//   VerticalSpeedGauge    KSP/UI/Screens/Flight/VerticalSpeedGauge.cs   the sink-rate LED and the gauge value
//   OrbitRendererBase     OrbitRendererBase.cs                          orbit line samples, Ap / Pe / AN / DN node positions, captions, icon flags
//
// Prefab values (serialized fields of the UI prefabs, not in the decompile): NavBall's vectorUnitScale 112, vectorUnitCutoff 2 and
// vectorVelocityThreshold 0.1 are the game's (KSP_x64_Data/sharedassets7.assets, root NavBallController, pathID 699); the initial marker
// localPositions are taken as zero; the tumbler's digit count and whether it has a unit drum are constructor parameters. Each is listed
// in core/STATUS.md "WP-UE-04".
#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/math/vector3d.hpp"
#include "ksp/save/save_enums.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp {
class Orbit;
class CelestialBody;
}  // namespace ksp

namespace ksp::KSP::UI::Screens::Flight {

// A navball marker (a Transform under the ball with a MeshRenderer): GameObject.activeSelf, Transform.localPosition and the
// "_Opacity" material float that SetVectorAlphaTint writes.
struct NavBallMarker {
    bool active = false;
    Vector3f localPosition{};
    float opacity = 0.0f;
};

// Everything NavBall.Update reads (NavBall.cs:93-176), for one frame.
struct NavBallInput {
    bool ready = true;                     // FlightGlobals.ready
    Quaternionf targetRotation = Quaternionf::identity();  // ActiveVessel.ReferenceTransform.rotation
    Vector3f targetPosition{};             // ActiveVessel.ReferenceTransform.position
    Vector3d bodyPosition;                 // FlightGlobals.currentMainBody.position
    Vector3f bodyUp{0.0f, 1.0f, 0.0f};     // currentMainBody.transform.up
    double bodyRadius = 0.0;               // currentMainBody.Radius
    bool isEVA = false;                    // ActiveVessel.isEVA
    bool mapIsEnabled = false;             // MapView.MapIsEnabled
    bool hasFlightCamera = false;          // FlightCamera.fetch != null
    Quaternionf cameraReferenceFrame = Quaternionf::identity();  // FlightCamera.fetch.getReferenceFrame()
    float camHdg = 0.0f, camPitch = 0.0f;  // FlightCamera.fetch.camHdg / camPitch (radians)
    FlightGlobals_SpeedDisplayModes speedMode = FlightGlobals_SpeedDisplayModes::Surface;  // FlightGlobals.speedDisplayMode
    Vector3d obtVelocity, srfVelocity, tgtVelocity;  // FlightGlobals.ship_obtVelocity / ship_srfVelocity / ship_tgtVelocity
    bool landedOrSplashed = false;         // ActiveVessel.LandedOrSplashed
    float heightFromTerrain = -1.0f;       // ActiveVessel.heightFromTerrain
    bool hasOrbit = true;                  // ActiveVessel.orbit != null && orbit.referenceBody != null
    Vector3f CoM{};                        // ActiveVessel.CurrentCoM
    Vector3d orbitVel;                     // ActiveVessel.orbit.GetVel()
    Vector3d mainBodyPosition;             // ActiveVessel.mainBody.position
    bool hasVesselTargetTransform = false; // FlightGlobals.fetch.vesselTargetTransform != null
    Vector3f vesselTargetDirection{};      // FlightGlobals.fetch.vesselTargetDirection
    bool prelaunch = false;                // ActiveVessel.situation == PRELAUNCH
    float ctrlPitch = 0.0f, ctrlYaw = 0.0f, ctrlRoll = 0.0f;  // ActiveVessel.ctrlState.pitch / yaw / roll
};

class NavBall {
public:
    // serialized fields: the prefab's values (NavBall.cs:44-50 holds other initialisers)
    float vectorUnitScale = 112.0f;
    float vectorUnitCutoff = 2.0f;
    float vectorVelocityThreshold = 0.1f;
    Vector3f rotationOffset{90.0f, 0.0f, 0.0f};  // NavBall.cs:33

    // published state
    Quaternionf navBallRotation = Quaternionf::identity();  // navBall.rotation
    Quaternionf attitudeGymbal = Quaternionf::identity();
    Quaternionf relativeGymbal = Quaternionf::identity();
    Quaternionf offsetGymbal = Quaternionf::identity();
    NavBallMarker progradeVector, retrogradeVector, normalVector, antiNormalVector, radialInVector, radialOutVector, progradeWaypoint,
        retrogradeWaypoint;
    std::string headingText;
    // private fields of the C# (kept: the next frame reads some of them)
    Vector3f displayVelocity{};
    float displaySpeed = 0.0f;
    Vector3f displayVelDir{};
    bool initialHeadingSet = false;
    Vector3f wCoM{}, obtVel{}, cbPos{}, normal{}, radial{};

    void Update(const NavBallInput& in);                // NavBall.cs:93
    static float VectorAlphaTint(const Vector3f& localPosition);  // NavBall.cs:178 SetVectorAlphaTint (the _Opacity value)

private:
    void DrawOrbitalCues(const NavBallInput& in, bool drawCondition);  // NavBall.cs:194
};

// What NavBallBurnVector.LateUpdate reads for the maneuver marker (NavBallBurnVector.cs:173-280), for one frame.
struct NavBallBurnVectorInput {
    bool ready = true;               // FlightGlobals.ready
    bool hasManeuverNode = false;    // solver != null && solver.maneuverNodes.Count != 0
    bool navBallExpanded = true;     // navBallIsExpanded()
    Vector3d burnVector;             // solver.maneuverNodes[0].GetBurnVector(patch)
};

// The maneuver marker part of NavBallBurnVector: vectorProgr, indicationArrow and readoutText. The burn-time estimate, the dV
// stage markers, the buttons and the burn timers (CalculateBurnTime, UpdateDVStageMarkers, UpdateBurnUIText's other lines) are
// not ported yet (core/STATUS.md "WP-UE-04").
class NavBallBurnVector {
public:
    bool gaugeActive = false;           // deltaVGauge.gameObject.activeSelf (the "burn UI shown" flag)
    NavBallMarker vectorProgr;          // opacity unused (the C# sets no tint on it)
    bool indicationArrowActive = false;
    Vector3f indicationArrowLocalPosition{};
    Quaternionf indicationArrowLocalRotation = Quaternionf::identity();
    Vector3f direction{};
    double dVremaining = 0.0;
    std::string readoutText;            // readoutText.text (#autoLOC_460807)

    void LateUpdate(const NavBallBurnVectorInput& in, const NavBall& navBall);  // NavBallBurnVector.cs:173 (marker part)

private:
    void UpdateNavballBurnVectors(const NavBall& navBall);  // NavBallBurnVector.cs:282
};

enum class TextAlignment { MidlineLeft, Midline, MidlineRight };

// SpeedDisplay.cs: the title (mode) and the speed text.
class SpeedDisplay {
public:
    static inline double speedMultiplier = 1.0;  // SpeedDisplay.cs:18
    static inline std::string format = "0.0";    // :22
    std::string units = "m/s";                   // :20 (Awake: Localizer.Format("#autoLOC_180095"))
    std::string textTitle, textSpeed;
    TextAlignment titleAlignment = TextAlignment::MidlineLeft;

    void Awake();                                               // SpeedDisplay.cs:26 (the units string)
    void OnSetSpeedMode(FlightGlobals_SpeedDisplayModes mode);  // :64
    void LateUpdate(bool ready, double displaySpeed);           // :48 (displaySpeed = FlightGlobals.GetDisplaySpeed())
};

}  // namespace ksp::KSP::UI::Screens::Flight

namespace ksp::KSP::UI::Screens {

// uGUITumblerObject.cs: the unit drum of a tumbler (its labels are prefab strings; published: the drum state and the label index /
// offset UpdateDelta computes).
class uGUITumblerObject {
public:
    double tgtRot = 0.0, currRot = 0.0, N = 0.0;
    int labelIndex = 0;        // UpdateDelta's `num` (the label shown at slot 2 is Values[num])
    double labelOffset = 0.0;  // UpdateDelta's `num2` (degrees into the current step)
    void TumbleTo(double n, int tumble);                 // uGUITumblerObject.cs:21
    void UpdateDelta(float deltaTime, float sharpness);  // :43
};

// Tumbler.cs: the digit drums.
class Tumbler {
public:
    enum class TumbleDirection { Up, Down };
    struct TumblerObject {  // Tumbler.cs:15
        double tgtRot = 0.0, currRot = 0.0, N = 0.0;
        Quaternionf localRotation = Quaternionf::identity();  // transform.localRotation
        void TumbleTo(double n, TumbleDirection tumble);       // :30
        void Update(float deltaTime, float sharpness);          // :52
    };

    // `digits` = tumblerTransforms.Length, `hasUnitTumbler` = unitTumbler != null (prefab values); Awake runs here.
    Tumbler(int digits, bool hasUnitTumbler);
    std::vector<TumblerObject> tumblers;
    std::optional<uGUITumblerObject> unitTumbler;
    float sharpness = 1.0f;
    double currValue = 0.0;
    int lastUnit = 0;
    float maxValue = 0.0f;
    bool negative = false;

    double Value() const { return currValue; }
    void LateUpdate(float deltaTime);  // Tumbler.cs:106 (deltaTime = realtimeSinceStartup - lastUpdateTime)
    void SetValue(double val);         // :121
};

}  // namespace ksp::KSP::UI::Screens

namespace ksp::KSP::UI::Screens::Flight {

// AltitudeTumbler.cs: the ASL / AGL switch and the value fed to its Tumbler (the mode drum and the analytics counters are not ported).
class AltitudeTumbler {
public:
    static inline double altitudeMultiplier = 1.0;  // AltitudeTumbler.cs:37
    AltimeterDisplayState aglMode = AltimeterDisplayState::ASL;
    int aslSelected = 0, aglSelected = 0;  // UsageStats

    void Start(std::optional<AltimeterDisplayState> activeVesselState);  // :70 (nullopt = no active vessel)
    void ChangeAltimeterMode();                                           // :102
    void SetModeTumbler(AltimeterDisplayState mode);                     // :119 (writes ActiveVessel.altimeterDisplayState through `vesselState`)
    // :149, the tumbler part: the value SetValue receives (radarAltitude or altitude * altitudeMultiplier); nullopt when not ready
    std::optional<double> TumblerValue(bool ready, double radarAltitude, double altitude) const;
    AltimeterDisplayState* vesselState = nullptr;  // ActiveVessel.altimeterDisplayState (unset = no active vessel)
};

// VerticalSpeedGauge.cs: the sink-rate LED and the value given to the RotationalGauge (whose needle geometry is prefab data).
class VerticalSpeedGauge {
public:
    static inline double SinkRateOn = -15.0;   // :92
    static inline double SinkRateOff = -14.0;  // :94
    bool sinkRateLEDOn = false;                // Start: setOff
    double gaugeValue = 0.0;                   // gauge.SetValue(verticalSpeed)
    void LateUpdate(bool ready, double verticalSpeed);  // :107
};

}  // namespace ksp::KSP::UI::Screens::Flight

namespace ksp {

// OrbitRendererBase.cs: the map view's orbit line and its Ap / Pe / AN / DN nodes for one orbit (a vessel's or a body's).
// Positions are KSP world positions (double); the scaled-space line is published as KSP stores it (List<Vector3>).
class OrbitRendererBase {
public:
    static inline double sampleResolution = 2.0;  // :~60
    // ScaledSpace (ScaledSpace.cs:28, :12): InverseScaleFactor = 1f / scaleFactor (6000) and the running totalOffset
    float scaleFactor = 6000.0f;
    Vector3d totalOffset;

    std::vector<Vector3d> orbitPoints;  // 360 / (int)sampleResolution samples (Start)
    std::vector<double> sampleE;        // the eccentric anomaly of each orbitPoints entry (not a C# field: the argument UpdateSpline passes)
    std::vector<Vector3f> points3;      // orbitLine.points3 (GetSegmentCount entries)
    int drawEnd = 0;
    double st = 0.0, end = 0.0, rng = 0.0, itv = 0.0;

    OrbitRendererBase();
    static int GetSegmentCount(double sampleResolution);  // :443
    float InverseScaleFactor() const;                     // ScaledSpace.cs:28
    Vector3d LocalToScaledSpace(const Vector3d& p) const; // ScaledSpace.cs:120
    void UpdateSpline(const Orbit& orbit);                // :276

    // node positions (scaled space, as the MapNode callbacks return them)
    Vector3d ascNodePosition(const Orbit& orbit) const;    // :848
    Vector3d descNodePosition(const Orbit& orbit) const;   // :853
    Vector3d apNodePosition(const Orbit& orbit) const;     // :874
    Vector3d peNodePosition(const Orbit& orbit, const CelestialBody& driverReferenceBody) const;  // :890
    // the same nodes before ScaledSpace (world metres)
    Vector3d ascNodeWorldPosition(const Orbit& orbit) const;
    Vector3d descNodeWorldPosition(const Orbit& orbit) const;
    Vector3d apNodeWorldPosition(const Orbit& orbit) const;
    Vector3d peNodeWorldPosition(const Orbit& orbit, const CelestialBody& driverReferenceBody) const;
    // captions (MapNode.CaptionData.Header)
    static std::string ascNodeCaption(const Orbit& orbit);   // :858
    static std::string descNodeCaption(const Orbit& orbit);  // :863
    static std::string apNodeCaption(const Orbit& orbit);    // :879
    static std::string peNodeCaption(const Orbit& orbit);    // :905
    // the "default" branch of objectNode_OnUpdateCaption (an orbiting vessel): caption lines 1 and 2 (:713-714)
    static std::string vesselCaptionLine1(const Orbit& orbit);
    static std::string vesselCaptionLine2(const Orbit& orbit);
    // icon flags with CanDrawAnyIcons() and HaveStateVectorKnowledge() given (MapViewFiltering, DiscoveryInfo and the line
    // opacity are not ported)
    static bool apIconVisible(const Orbit& orbit, bool canDrawAnyIcons, bool stateVectors, int drawIcons);  // :884
    static bool peIconVisible(const Orbit& orbit, const CelestialBody& driverReferenceBody, bool canDrawAnyIcons, bool stateVectors,
                              int drawIcons);  // :899
};

}  // namespace ksp

namespace ksp::ui {

// The flight HUD view-models the game host refreshes each frame (the later C ABI step copies these into kspcore_view.h structs).
struct FlightHudView {
    KSP::UI::Screens::Flight::NavBall navBall;
    KSP::UI::Screens::Flight::NavBallBurnVector burnVector;
    KSP::UI::Screens::Flight::SpeedDisplay speedDisplay;
    KSP::UI::Screens::Flight::AltitudeTumbler altitudeTumbler;
    KSP::UI::Screens::Tumbler altitudeDigits{6, true};  // digit count / unit drum: prefab values, NOT extracted (6 + unit: placeholder)
    KSP::UI::Screens::Flight::VerticalSpeedGauge verticalSpeed;
    OrbitRendererBase activeOrbit;
    bool started = false;
    bool mapIsEnabled = false;  // MapView.MapIsEnabled, set by the host
    FlightGlobals_SpeedDisplayModes lastSpeedMode = FlightGlobals_SpeedDisplayModes::Surface;
    std::optional<double> altitudeValue;  // the value fed to the tumbler this frame
};

// Reads FlightGlobals / the active vessel into a NavBallInput (NavBall.cs:93-176's reads). Returns false when there is no active
// vessel or main body (then `in.ready` is false).
bool GatherNavBallInput(KSP::UI::Screens::Flight::NavBallInput& in);
// One frame of every HUD view-model from the live FlightGlobals state (LateUpdate order of the C#: NavBall.Update, then the
// LateUpdates of NavBallBurnVector, SpeedDisplay, AltitudeTumbler, VerticalSpeedGauge; the orbit renderer's LateUpdate for the active
// vessel). `realDeltaTime` drives the tumbler drums (Time.realtimeSinceStartup differences).
void UpdateFlightHud(FlightHudView& view, float realDeltaTime);

}  // namespace ksp::ui
