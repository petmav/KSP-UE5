#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"
#include "KspView.h"

/**
 * The editor part of core's C ABI (kspcore_editor.h, WP-41a; guide: core/STATUS.md "WP-41a"), converted to Unreal's axes and
 * centimetres. Every call runs under the FP guard. The strings and arrays are copies: nothing points into core.
 */
namespace KspEditorMode
{
	inline constexpr int32 Place = 0;
	inline constexpr int32 Offset = 1;
	inline constexpr int32 Rotate = 2;
	inline constexpr int32 Root = 3;
}

namespace KspEditorScreen
{
	inline constexpr int32 Parts = 0;
	inline constexpr int32 Actions = 1;
	inline constexpr int32 Crew = 2;
	inline constexpr int32 Cargo = 3;
}

/** kspcore_editor_* commands (KSPCORE_CMD_EDITOR_*). */
namespace KspEditorCmd
{
	inline constexpr int32 PartIcon = 128;
	inline constexpr int32 ListClick = 129;
	inline constexpr int32 Mode = 130;
	inline constexpr int32 Symmetry = 131;
	inline constexpr int32 SymmetrySpace = 132;
	inline constexpr int32 AngleSnap = 133;
	inline constexpr int32 Undo = 134;
	inline constexpr int32 Redo = 135;
	inline constexpr int32 ShipName = 136;
	inline constexpr int32 Description = 137;
	inline constexpr int32 Screen = 139;
	inline constexpr int32 LaunchSite = 140;
	inline constexpr int32 TextFocus = 141;
	inline constexpr int32 StageAdd = 142;
	inline constexpr int32 StageRemove = 143;
	inline constexpr int32 StageMovePart = 144;
	/** Action groups (only on the screen KspEditorScreen::Actions). */
	inline constexpr int32 ActionPart = 170;
	inline constexpr int32 ActionGroup = 171;
	inline constexpr int32 ActionAdd = 172;
	inline constexpr int32 ActionRemove = 173;
	inline constexpr int32 ActionReset = 174;
	/** The part window. */
	inline constexpr int32 ResourceAmount = 181;
	inline constexpr int32 Variant = 182;
	/** The centre of mass overlay button (needs a part). */
	inline constexpr int32 ComMarker = 184;
}

/** kspcore_editor_part.flags. */
namespace KspEditorPartFlag
{
	inline constexpr uint32 InShip = 0x1;
	inline constexpr uint32 Root = 0x2;
	inline constexpr uint32 Held = 0x4;
	inline constexpr uint32 Selected = 0x8;
	inline constexpr uint32 Detached = 0x10;
	inline constexpr uint32 SymmetryCopy = 0x20;
	inline constexpr uint32 RootCandidate = 0x40;
	inline constexpr uint32 Hovered = 0x80;
	inline constexpr uint32 FixtureCollider = 0x100;
}

struct FKspEditorPart
{
	uint32 Id = 0;
	uint32 ParentId = 0;
	uint32 Flags = 0;
	FString Name;
	/** a = 0: no highlight. */
	FLinearColor Highlight = FLinearColor::Transparent;
	float Opacity = 1.0f;
	int32 Stage = 0;
	float Mass = 0.0f, Cost = 0.0f;
	int32 SymmetryCount = 0;
};

struct FKspEditorNode
{
	uint32 PartId = 0;
	FString NodeId;
	int32 Kind = 0;
	FVector Position = FVector::ZeroVector;
	FVector Direction = FVector::UpVector;
	/** localScale of the marker mesh (metres for a mesh of radius 1 m). */
	float Scale = 1.0f;
	FLinearColor Color = FLinearColor::Green;
};

struct FKspEditorHandle
{
	int32 Axis = 0;
	FVector Direction = FVector::ForwardVector;
	FVector Position = FVector::ZeroVector;
	/** cm. */
	double Radius = 0.0;
	bool bVisible = false, bHovered = false, bDragged = false;
};

struct FKspEditorLaunchSite
{
	FString Name, Title;
};

struct FKspEditorView
{
	bool bValid = false;
	int32 Facility = 1;
	int32 Screen = 0;
	int32 Mode = 0;
	FString State;
	FString ShipName, Description;
	int32 PartCount = 0;
	uint32 RootId = 0, SelectedId = 0, HoveredId = 0;
	bool bHeld = false, bAttachPossible = false;
	uint32 AttachParentId = 0;
	int32 AttachMode = 0;
	int32 SymmetryCount = 1, SymmetryMethod = 0, SymmetrySpace = 0;
	bool bAngleSnap = false;
	float SnapAngle = 0.0f;
	bool bCanUndo = false, bCanRedo = false, bUnsaved = false;
	bool bCanSave = false, bCanLaunch = false, bCanNew = false, bCanLoad = false, bCanExit = false;
	double Mass = 0.0, MassDry = 0.0, MassFuel = 0.0, MassLimit = 0.0;
	double Cost = 0.0, CostDry = 0.0, CostFuel = 0.0, Funds = -1.0;
	int32 PartLimit = 0;
	/** m: x width, y height, z length. */
	FVector Size = FVector::ZeroVector, SizeLimit = FVector::ZeroVector;
	bool bLimitsOk = true;
	/** One per snapshot part, same order. */
	TArray<FKspEditorPart> Parts;
	TArray<FKspEditorNode> Nodes;
	/** 0 none, 1 offset, 2 rotate. */
	int32 Gizmo = 0, GizmoSpace = 0;
	FVector GizmoPosition = FVector::ZeroVector;
	FQuat GizmoRotation = FQuat::Identity;
	TArray<FKspEditorHandle> Handles;
	FString LaunchSite;
	TArray<FKspEditorLaunchSite> LaunchSites;
	/** The centre of mass marker is on (core's, KspEditorCmd::ComMarker). */
	bool bComShown = false;
	bool bCom = false, bCot = false, bCol = false;
	FVector Com = FVector::ZeroVector, Cot = FVector::ZeroVector, CotDirection = FVector::UpVector;
	FVector Col = FVector::ZeroVector, ColDirection = FVector::UpVector;
	FVector SpawnPoint = FVector::ZeroVector;
};

struct FKspEditorCategory
{
	int32 Group = 0, Index = 0;
	FString Name, Title, Icon;
	int32 PartCount = 0;
};

struct FKspEditorPartResourceInfo
{
	FString Name, Title;
	double Amount = 0.0, MaxAmount = 0.0;
};

struct FKspEditorPartInfo
{
	uint32 ModelId = 0;
	FString Name, Title, Manufacturer, Description, ModuleInfo, Tags, TechRequired, BulkheadProfiles;
	int32 Category = 0;
	float Cost = 0.0f, Mass = 0.0f, MassDry = 0.0f;
	int32 CrewCapacity = 0;
	float MaxTemperature = 0.0f, CrashTolerance = 0.0f;
	bool bGreyed = false;
	FString GreyedReason;
	TArray<FKspEditorPartResourceInfo> Resources;
};

struct FKspEditorPartQuery
{
	/** -1: every part with a category. */
	int32 Group = 0;
	int32 Category = 0;
	FString Search;
	/** 0 name, 1 mass, 2 cost, 3 size. */
	int32 Sort = 0;
	bool bDescending = false;
};

struct FKspEditorCraft
{
	FString Path, Name, Description, Error;
	int32 PartCount = 0, StageCount = 0;
	bool bStock = false, bCompatible = true;
	/** Cost with resources and modules, mass in t (read from the file). */
	double TotalCost = 0.0, TotalMass = 0.0;
	/** The editor's Load and Merge, and the launch dialog's Launch, can be pressed. */
	bool bCanLoad = true, bCanLaunch = true;
	/** The row's message, empty without one, and one line per missing part or module. */
	FString Warning, Details;
};

struct FKspEditorActionGroup
{
	/** 0 action group, 1 axis group; Group is its flag. */
	int32 Type = 0, Group = 0;
	FString Name, Title;
	/** Something of the selected parts is in it; it is the group the columns show. */
	bool bUsed = false, bSelected = false;
};

struct FKspEditorActionItem
{
	/** 0 a part's heading, 1 action, 2 axis, 3 reset row (PartId 0: all). */
	int32 Kind = 0;
	uint32 PartId = 0;
	int32 ModuleIndex = -1;
	FString Name, Label;
};

struct FKspEditorActions
{
	/** The building's level allows action groups. */
	bool bUnlocked = false;
	TArray<uint32> Selected;
	TArray<FKspEditorActionGroup> Groups;
	/** What the selected group holds, and what of the selected parts is not in it. */
	TArray<FKspEditorActionItem> InGroup, OfParts;
};

struct FKspEditorVariant
{
	int32 Index = 0;
	FString Name, Title;
	FLinearColor Color = FLinearColor::White;
	bool bSelected = false;
};

struct FKspEditorSeat
{
	uint32 PartId = 0;
	FString PartTitle;
	int32 Seat = 0;
	FString Kerbal, Trait;
	bool bAttached = true;
};

struct FKspEditorKerbal
{
	FString Name, Trait;
	int32 Level = 0;
	bool bVeteran = false;
};

struct FKspEditorConcern
{
	FString Type;
	int32 Severity = 0;
	FString Title, Description;
	TArray<uint32> PartIds;
};

struct FKspEditorCheck
{
	FString Type, Title, Description, Proceed, Abort;
};

struct KSPCOREBRIDGE_API FKspEditor
{
	/** Facility 1 VAB, 2 SPH; Startup -1 as the click on the building, 0 clean, 1 restore, 2 the craft file. */
	static bool Open(FKspSim& Sim, int32 Facility, int32 Startup, const FString& CraftPath = FString());
	static bool Revert(FKspSim& Sim);
	static bool CanRevert(FKspSim& Sim, int32& OutFacility);
	/** 1 leaving, 2 unsaved changes (call again with bDiscard or save first), 0 failed. */
	static int32 Exit(FKspSim& Sim, bool bDiscard);
	static int32 NewShip(FKspSim& Sim, bool bDiscard);
	static bool LoadCraft(FKspSim& Sim, const FString& Path, bool bMerge);
	/** 1 saved, 2 the name exists (call again with bOverwrite), 0 failed. */
	static int32 Save(FKspSim& Sim, bool bOverwrite);
	static FString SavedPath(FKspSim& Sim);
	static void Crafts(FKspSim& Sim, int32 Facility, TArray<FKspEditorCraft>& Out);
	/** The save's subassemblies (name, description, parts, mass, cost and path). */
	static void Subassemblies(FKspSim& Sim, TArray<FKspEditorCraft>& Out);
	/** Saves the held branch. 1 saved, 2 the name exists (call again with bOverwrite), 0 failed. */
	static int32 SaveSubassembly(FKspSim& Sim, const FString& Name, const FString& Description, bool bOverwrite);
	/** A click on an entry: it comes into the hand. 1 done, 2 a part is selected (KSP offers to overwrite the entry), 0 failed. */
	static int32 LoadSubassembly(FKspSim& Sim, const FString& Path);
	static bool DeleteSubassembly(FKspSim& Sim, const FString& Path);
	/** The action group panel's state; the lists fill only while the screen is Actions. */
	static void Actions(FKspSim& Sim, bool bOpen, FKspEditorActions& Out);
	static void Variants(FKspSim& Sim, uint32 PartId, TArray<FKspEditorVariant>& Out);

	/** The camera of the next frame, UE pose (cm), vertical field of view in degrees, near clip in cm. */
	static bool SetCamera(FKspSim& Sim, const FVector& Location, const FQuat& Rotation, double VerticalFov, double NearClipCm);
	/** Queues a command of KspEditorCmd for the next frame. */
	static bool Command(FKspSim& Sim, int32 Kind, int32 I0 = 0, int32 I1 = 0, const FString& Text = FString(), double D0 = 0.0);
	static bool Get(FKspSim& Sim, FKspEditorView& Out);
	static void Staging(FKspSim& Sim, FKspStagingView& Out);
	static void Messages(FKspSim& Sim, TArray<FString>& Out);

	static void Categories(FKspSim& Sim, int32 Group, TArray<FKspEditorCategory>& Out);
	static void Parts(FKspSim& Sim, const FKspEditorPartQuery& Query, TArray<FKspEditorPartInfo>& Out);

	static void Crew(FKspSim& Sim, TArray<FKspEditorSeat>& Out);
	static void CrewAvailable(FKspSim& Sim, TArray<FKspEditorKerbal>& Out);
	static bool CrewAssign(FKspSim& Sim, uint32 PartId, int32 Seat, const FString& Kerbal);
	/** 0 reset, 1 fill, 2 clear. */
	static bool CrewAction(FKspSim& Sim, int32 Action);
	static void Report(FKspSim& Sim, TArray<FKspEditorConcern>& Out);

	/** 1 launching, 2 a check asks, 0 failed. */
	static int32 Launch(FKspSim& Sim, const FString& Site = FString());
	static bool Check(FKspSim& Sim, FKspEditorCheck& Out);
	static int32 CheckAnswer(FKspSim& Sim, bool bProceed);
};
