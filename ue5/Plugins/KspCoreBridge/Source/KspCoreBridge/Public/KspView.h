#pragma once

#include "CoreMinimal.h"

/**
 * The facade of kspcore/kspcore_view.h (WP-UE-04): copies of core's flight HUD view-models as FKspSim::ReadHud returns them after a frame.
 * Every value is core's, unchanged: the navball's vectors and quaternions stay in KSP's navball space (unit ball, x right, y up, +z towards
 * the viewer), strings keep KSP's TextMeshPro colour tags. The map view's orbit lines, patches and maneuver nodes are read apart
 * (FKspSim::ReadMap): their points stay core's doubles (dominant body frame, core axes, metres).
 */

/** KSPCORE_MARKER_* */
namespace KspMarker
{
	inline constexpr int32 Prograde = 0;
	inline constexpr int32 Retrograde = 1;
	inline constexpr int32 Normal = 2;
	inline constexpr int32 AntiNormal = 3;
	inline constexpr int32 RadialIn = 4;
	inline constexpr int32 RadialOut = 5;
	inline constexpr int32 Target = 6;
	inline constexpr int32 AntiTarget = 7;
	inline constexpr int32 Count = 8;
}

struct FKspNavMarker
{
	bool bActive = false;
	FVector3f LocalPosition = FVector3f::ZeroVector;
	float Opacity = 0.0f;
};

struct FKspNavballView
{
	bool bValid = false;
	FQuat4f Rotation = FQuat4f::Identity;
	FQuat4f Attitude = FQuat4f::Identity;
	FKspNavMarker Markers[KspMarker::Count];
	FString Heading;
	bool bManeuver = false;
	bool bManeuverVector = false;
	bool bManeuverArrow = false;
	FVector3f ManeuverVector = FVector3f::ZeroVector;
	FVector3f ManeuverArrowPosition = FVector3f::ZeroVector;
	FQuat4f ManeuverArrowRotation = FQuat4f::Identity;
	double ManeuverDvRemaining = 0.0;
	FString ManeuverReadout;
};

struct FKspReadoutsView
{
	bool bValid = false;
	/** KSPCORE_SPEED_*: 0 orbit, 1 surface, 2 target. */
	uint32 SpeedMode = 0;
	/** KSPCORE_ALIGN_*: 0 midline left, 1 midline, 2 midline right. */
	uint32 SpeedAlignment = 1;
	FString SpeedTitle;
	FString SpeedText;
	/** AltimeterDisplayState: 0 default, 1 ASL, 2 AGL. */
	uint32 AltimeterMode = 1;
	bool bAltitudeValid = false;
	double Altitude = 0.0;
	/** The digit of each drum, drum 0 = units (the drum count is core's placeholder, see core/STATUS.md WP-UE-04). */
	TArray<double> DrumDigits;
	bool bHasUnitDrum = false;
	double UnitDigit = 0.0;
	int32 UnitLabelIndex = 0;
	bool bNegative = false;
	double VerticalSpeed = 0.0;
	bool bSinkRateLed = false;
};

struct FKspStagingIcon
{
	uint32 PartId = 0;
	/** Part.stagingIcon: a DefaultIcons name or a custom icon. */
	FString Icon;
	int32 InverseStage = 0;
	uint32 GroupLeadId = 0;
	uint32 GroupedCount = 0;
	bool bGrouped = false;
	bool bExpanded = false;
	bool bActive = false;
};

struct FKspStagingStage
{
	int32 InverseStage = 0;
	TArray<FKspStagingIcon> Icons;
	/** DeltaVStageInfo of this stage; all zero while bHasDeltaV is false. */
	bool bHasDeltaV = false;
	float DvVac = 0.0f, DvAsl = 0.0f, DvActual = 0.0f;
	float TwrVac = 0.0f, TwrAsl = 0.0f, TwrActual = 0.0f;
	float StartMass = 0.0f, EndMass = 0.0f;
	double BurnTime = 0.0;
};

struct FKspStagingView
{
	bool bValid = false;
	int32 CurrentStage = 0;
	/** Index = stage number; stage 0 is the bottom of the stack. */
	TArray<FKspStagingStage> Stages;
	/** VesselDeltaV.IsReady and the vessel totals. */
	bool bDeltaVReady = false;
	double TotalDvVac = 0.0, TotalDvAsl = 0.0, TotalDvActual = 0.0;
	double TotalBurnTime = 0.0;
};

/** ThrottleGauge / GeeGauge inputs (unclamped) and the SAS button column (kspcore_flight_view). */
struct FKspFlightView
{
	bool bValid = false;
	float Throttle = 0.0f;
	double GForce = 0.0;
	bool bSas = false;
	bool bRcs = false;
	bool bSasUiVisible = false;
	/** VesselAutopilot.AutopilotMode: 0 stability assist .. 9 maneuver. */
	int32 SasMode = 0;
	/** Bit i = mode i. */
	uint32 SasShown = 0, SasUsable = 0, SasLit = 0;
	/** FlightCtrlState, -1 .. 1: what the control gauges read (LinearControlGauges.cs:7). */
	float ControlPitch = 0.0f, ControlYaw = 0.0f, ControlRoll = 0.0f, ControlX = 0.0f, ControlY = 0.0f, ControlZ = 0.0f;
	bool bPrecision = false;
	/** The air's density against the surface's, 0 .. 1 (LinearAtmosphereGauge.cs:18). */
	float Atmosphere = 0.0f;
};

/** KSPCORE_FILTER_*: the vessel types the map shows. */
namespace KspMapFilter
{
	inline constexpr int32 Debris = 0x1;
	inline constexpr int32 Unknown = 0x2;
	inline constexpr int32 SpaceObjects = 0x4;
	inline constexpr int32 Probes = 0x8;
	inline constexpr int32 Rovers = 0x10;
	inline constexpr int32 Landers = 0x20;
	inline constexpr int32 Ships = 0x40;
	inline constexpr int32 Stations = 0x80;
	inline constexpr int32 Bases = 0x100;
	inline constexpr int32 Evas = 0x200;
	inline constexpr int32 Flags = 0x400;
	inline constexpr int32 Planes = 0x800;
	inline constexpr int32 Sites = 0x2000;
	inline constexpr int32 Relays = 0x1000;
	inline constexpr int32 DeployedScience = 0x4000;
}

struct FKspBurnStageMarker
{
	int32 Stage = 0;
	/** Position on the gauge's 0 .. MaxValue scale, unclamped. */
	double Value = 0.0;
	float MaxValue = 0.0f;
	bool bLabel = false;
	FString Label;
};

/** The maneuver burn read-outs (kspcore_burn_view); nothing but bValid is meaningful while bShown is false. */
struct FKspBurnView
{
	bool bValid = false;
	/** There is a maneuver node. */
	bool bShown = false;
	/** Remaining delta-v. */
	float GaugeValue = 0.0f, GaugeMax = 0.0f;
	/** The vessel has less delta-v than the node needs. */
	bool bRedGauge = false;
	float RedGaugeValue = 0.0f, RedGaugeMax = 0.0f;
	bool bStartBurnShown = false, bBurnBeforeShown = false, bPercentButtonsEnabled = false;
	bool bAcceptShown = false, bDismissShown = false, bDismissEnabled = false, bWarpToEnabled = false;
	int32 BurnBeforePercent = 0;
	/** TextMeshPro strings, colour tags included. */
	FString PercentText, BurnTimeText, NodeTimeText, StartBurnText;
	TArray<FKspBurnStageMarker> Markers;
};

/** KSPCORE_TARGET_* */
namespace KspTargetMarker
{
	inline constexpr int32 AscendingNode = 0;
	inline constexpr int32 DescendingNode = 1;
	inline constexpr int32 Intersect1Own = 2;
	inline constexpr int32 Intersect1Target = 3;
	inline constexpr int32 Intersect2Own = 4;
	inline constexpr int32 Intersect2Target = 5;
	inline constexpr int32 ApproachOwn = 6;
	inline constexpr int32 ApproachTarget = 7;
}

/** A marker of the active vessel's orbit against its target (kspcore_target_marker). Positions: dominant body frame, core axes, metres. */
struct FKspTargetMarkerView
{
	int32 Kind = 0;
	FVector Position = FVector::ZeroVector;
	/** The other end of the dotted line while bLine is set. */
	FVector LineEnd = FVector::ZeroVector;
	bool bLine = false;
	/** Header, then up to three lines. */
	FString Text[4];
};

struct FKspTargetView
{
	bool bValid = false;
	/** 0: none, or a body. */
	int32 VesselId = 0;
	/** -1: none, or a vessel. */
	int32 BodyId = -1;
	/** KspMapFilter bits. */
	int32 MapFilter = 0;
	TArray<FKspTargetMarkerView> Markers;
};

/** KSPCORE_VESSELTYPE_* (VesselType.cs). */
namespace KspVesselType
{
	inline constexpr int32 Debris = 0;
	inline constexpr int32 SpaceObject = 1;
	inline constexpr int32 Unknown = 2;
	inline constexpr int32 Probe = 3;
	inline constexpr int32 Relay = 4;
	inline constexpr int32 Rover = 5;
	inline constexpr int32 Lander = 6;
	inline constexpr int32 Ship = 7;
	inline constexpr int32 Plane = 8;
	inline constexpr int32 Station = 9;
	inline constexpr int32 Base = 10;
	inline constexpr int32 Eva = 11;
	inline constexpr int32 Flag = 12;
	inline constexpr int32 DeployedScienceController = 13;
	inline constexpr int32 DeployedSciencePart = 14;
	inline constexpr int32 DroppedPart = 15;
	inline constexpr int32 DeployedGroundPart = 16;
}

/** KSPCORE_PART_CONTROL_* */
namespace KspPartControl
{
	inline constexpr int32 None = 0;
	inline constexpr int32 Toggle = 1;
	inline constexpr int32 FloatRange = 2;
	/** A button of named states: ControlValue the state (0 to ControlMax), ValueText its name; a press is one click. */
	inline constexpr int32 Cycle = 3;
	/** UI_ChooseOption: ControlValue the name's number (0 to ControlMax), ValueText the name. */
	inline constexpr int32 Choose = 4;
	/** UI_ColorPicker: ControlValue 0xRRGGBB. */
	inline constexpr int32 Color = 5;
}

/** A mission of the Making History mission system as the flight screen shows it (kspcore_mission_get_state / _objective). */
struct FKspMissionObjective
{
	FString Title, Description;
	bool bReached = false, bActive = false, bNext = false;
};

struct FKspMissionView
{
	/** A scene with a running mission is up; nothing else is meaningful while false. */
	bool bValid = false;
	/** KSPCORE_MISSION_*: 0 not started, 1 running, 2 succeeded, 3 failed. */
	int32 State = 0;
	FString Title;
	bool bScoreEnabled = false;
	double Score = 0.0, MaxScore = 0.0;
	TArray<FKspMissionObjective> Objectives;
	/** The end dialog's texts (MissionEndDialog.cs:146-151); empty until the mission has ended. EndSerial counts the askings. */
	FString EndMessage, EndScoreText;
	uint32 EndSerial = 0;
	/** The oldest open message dialog; none while DialogCount is 0. */
	int32 DialogCount = 0;
	FString DialogHeading, DialogMessage, DialogButton;
};

/** kspcore_part_window_item kinds. */
namespace KspPartItem
{
	inline constexpr int32 Event = 1;
	inline constexpr int32 Field = 2;
}

/** One line of a part's action window (kspcore_part_window): a value, or a button for FKspSim::PressPartEvent. */
struct FKspPartWindowItem
{
	int32 Kind = 0;
	int32 ModuleIndex = 0;
	FString ModuleName, Name, GuiName;
	/** Empty without a group. */
	FString GroupName, GroupTitle;
	bool bGroupCollapsed = false;
	/** Fields: the value as the window shows it, with its units. */
	FString ValueText;
	/** "Button", or KSP's UI_Control class of the field. */
	FString Control;
	/** Fields the player can change now (kspcore_part_field): the control's kind (KspPartControl), value and range. */
	int32 ControlKind = KspPartControl::None;
	double ControlValue = 0.0, ControlMin = 0.0, ControlMax = 0.0, ControlStep = 0.0;
};

/** One resource row of a part's action window (kspcore_part_resources). */
struct FKspPartResourceRow
{
	/** The RESOURCE_DEFINITION name, what FKspSim::SetPartResourceFlow takes, and the localised name. */
	FString Name, Title;
	/** The abbreviation KSP shows for a long title (UIPartActionResource.cs:26-28), empty when the row shows the title. */
	FString Label;
	double Amount = 0.0, MaxAmount = 0.0;
	bool bFlow = false;
	/** The row has the flow toggle. */
	bool bFlowButton = false;
	/** KspTransfer::*: moving the resource between the open part windows (WP-UE-14f); Absent: the row has no transfer buttons. */
	int32 Transfer = -1;
};

/** kspcore_part_transfer.h KSPCORE_RESOURCE_TRANSFER_*: None shows the In and Out buttons, the others the stop button. */
namespace KspTransfer
{
	inline constexpr int32 Absent = -1, None = 0, Out = 1, In = 2;
}

/** A kerbal on the way to another part (kspcore_crew_transfer). */
struct FKspCrewTransfer
{
	/** The part the kerbal is in. */
	uint32 PartId = 0;
	FString CrewName;
	/** "Select a Part to transfer ... to". */
	FString Instruction;
	/** Crewed parts of the ship with a free seat, and those without. */
	TArray<uint32> FreeParts, FullParts;
};

struct FKspOrbitLine
{
	/** The snapshot vessel id, 0 for a body's orbit. */
	int32 VesselId = 0;
	/** The snapshot body id of the orbiting body, -1 for a vessel's orbit. */
	int32 BodyId = -1;
	int32 ReferenceBodyId = -1;
	/** Dominant body frame, core axes, metres. */
	TArray<FVector> Points;
	/** The last point index the line is drawn to. */
	int32 DrawEnd = 0;
	FVector Ap = FVector::ZeroVector, Pe = FVector::ZeroVector;
	bool bApVisible = false, bPeVisible = false;
	FString ApCaption, PeCaption, CaptionLine1, CaptionLine2;
	/** Draw the line, with this opacity. bOpacityKnown is false for a body whose camera ratios core was not given (SetBodyOrbitRatios). */
	bool bLineActive = false;
	float LineOpacity = 1.0f;
	bool bOpacityKnown = false;
	/** The orbiting object's own icon (the vessel type filter). */
	bool bIconVisible = false;
	/** KspVesselType of a vessel's orbit, -1 for a body's. */
	int32 VesselType = -1;
};

/** KSPCORE_PATCH_NODE_* */
namespace KspPatchNode
{
	inline constexpr uint32 Ap = 1;
	inline constexpr uint32 Pe = 2;
	inline constexpr uint32 End = 4;
	inline constexpr uint32 RefBody = 8;
}

/** Orbit.PatchTransitionType */
namespace KspTransition
{
	inline constexpr int32 Initial = 0;
	inline constexpr int32 Final = 1;
	inline constexpr int32 Encounter = 2;
	inline constexpr int32 Escape = 3;
	inline constexpr int32 Maneuver = 4;
	inline constexpr int32 Impact = 5;
}

struct FKspPatch
{
	int32 Index = 0;
	/** A patch after a maneuver node: dotted line. */
	bool bFlightPlan = false;
	bool bVisible = false;
	int32 ColorIndex = 0;
	int32 ReferenceBodyId = -1;
	int32 NextBodyId = -1;
	int32 StartTransition = 0;
	int32 EndTransition = 0;
	double StartUt = 0.0;
	double EndUt = 0.0;
	TArray<FVector> Points;
	FVector Ap = FVector::ZeroVector, Pe = FVector::ZeroVector, Start = FVector::ZeroVector, End = FVector::ZeroVector, RefBody = FVector::ZeroVector;
	uint32 NodesVisible = 0;
	FString ApCaption, PeCaption, EndCaption, RefBodyCaption;
};

struct FKspManeuver
{
	double Ut = 0.0;
	/** Radial, normal, prograde, m/s. */
	double DeltaV[3] = {};
	double BurnDv = 0.0;
	double TimeTo = 0.0;
};

struct FKspMapData
{
	/** The active vessel's orbit first. */
	TArray<FKspOrbitLine> Orbits;
	TArray<FKspPatch> Patches;
	TArray<FKspManeuver> Maneuvers;
	FKspTargetView Target;
	/** PlanetariumCamera's target list (bodies by flightGlobalsIndex, then the loaded vessels) and the current target. */
	TArray<FString> TargetNames;
	int32 TargetIndex = -1;
	double CameraDistance = 0.0;
};

struct FKspResourceRow
{
	int32 ResourceId = 0;
	bool bStageMode = false;
	double Amount = 0.0;
	double MaxAmount = 0.0;
	float Bar = 0.0f;
	float Rate = 0.0f;
	FString Name;
	FString AmountText;
	FString MaxText;
	FString RateText;
};

struct FKspScreenMessage
{
	/** KSPCORE_MESSAGE_*: 0 upper centre, 1 upper left, 2 upper right, 3 lower centre, 4 kerbal EVA. */
	int32 Style = 0;
	float Duration = 0.0f;
	float StartTime = 0.0f;
	FString Text;
};

/** The mode of the flight screen (kspcore_flight_ui; FlightUIModeController.cs). */
namespace KspFlightUi
{
	inline constexpr int32 Staging = 0, Docking = 1, Map = 2, ManeuverEdit = 3, ManeuverInfo = 4;
}

struct FKspFlightUiView
{
	bool bValid = false;
	/** KspFlightUi::* */
	int32 Mode = 0;
	/** In the docking mode W A S D turn the ship; false: they move it. */
	bool bRotation = false;
	/** The stage list is shown; hidden, Space does not stage. */
	bool bStageStack = true;
};

struct FKspHudData
{
	FKspNavballView Navball;
	FKspReadoutsView Readouts;
	FKspStagingView Staging;
	TArray<FKspResourceRow> Resources;
	TArray<FKspScreenMessage> Messages;
	FKspFlightView Flight;
	FKspFlightUiView FlightUi;
	FKspBurnView Burn;
	/** The map is shown; its vessel type filter (KspMapFilter bits). */
	bool bMapView = false;
	int32 MapFilter = 0;
	/** While the map is shown: the number on each filter button (MapViewFiltering.cs:194-263), by KspMapFilter bit. */
	TMap<int32, int32> FilterCounts;
	FKspMissionView Mission;
};
