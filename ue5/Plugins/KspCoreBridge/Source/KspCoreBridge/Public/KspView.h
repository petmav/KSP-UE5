#pragma once

#include "CoreMinimal.h"

/**
 * The facade of kspcore/kspcore_view.h (WP-UE-04): copies of core's flight HUD view-models as FKspSim::ReadHud returns them after a frame.
 * Every value is core's, unchanged: the navball's vectors and quaternions stay in KSP's navball space (unit ball, x right, y up, +z towards
 * the viewer), strings keep KSP's TextMeshPro colour tags. The orbit lines (map view) are not read here: WP-UE-15.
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
};

struct FKspStagingView
{
	bool bValid = false;
	int32 CurrentStage = 0;
	/** Index = stage number; stage 0 is the bottom of the stack. */
	TArray<FKspStagingStage> Stages;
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
};
