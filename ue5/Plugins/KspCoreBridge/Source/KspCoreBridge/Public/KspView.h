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

struct FKspHudData
{
	FKspNavballView Navball;
	FKspReadoutsView Readouts;
	FKspStagingView Staging;
	TArray<FKspResourceRow> Resources;
	TArray<FKspScreenMessage> Messages;
	FKspFlightView Flight;
};
