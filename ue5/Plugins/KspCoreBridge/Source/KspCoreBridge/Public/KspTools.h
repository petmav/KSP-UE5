#pragma once

#include "CoreMinimal.h"

class FKspSim;

/**
 * The maneuver tool (kspcore_transfer.h) and the inventories, ground part placement and EVA construction limits (kspcore_inventory.h)
 * through the facade (WP-UE-63), as plain data. Every call is made between frames; without a running sim they return false and empty data.
 * All texts are core's.
 */

/** KSPCORE_CMD_TRANSFER_*. */
namespace KspTransferCmd
{
	inline constexpr int32 Open = 340, Target = 341, Position = 342, Cancel = 343, Recalculate = 344, Create = 345, Answer = 346, Warp = 347;
}

/** KSPCORE_TRANSFER_*. */
namespace KspTransferState
{
	inline constexpr int32 Waiting = 0, Calculating = 1, Failed = 2, Complete = 3;
}

struct FKspTransferTarget
{
	int32 BodyId = -1;
	bool bSelected = false;
	FString Label, WindowStart, WindowEnd;

	bool operator==(const FKspTransferTarget&) const = default;
};

struct KSPCOREBRIDGE_API FKspTransferView
{
	bool bValid = false, bAvailable = false, bOpen = false, bRunning = false, bErrorState = false, bFoundIntercept = false, bCreateEnabled = false,
		bNodeCreated = false;
	int32 State = 0, Progress = 0, Question = 0, PositionIndex = 0, SourceBody = -1, TargetBody = -1;
	TArray<FKspTransferTarget> Targets;
	TArray<FString> Positions;
	FString ErrorText, HelpText, StateText, QuestionTitle, QuestionMessage, QuestionOk, QuestionLeave, QuestionCancel;
	FString HeaderTarget, HeaderWindowStart, HeaderWindowEnd, LabelDeparture, LabelDepartureDv, LabelArrival, LabelArrivalDv, LabelDuration;
	double DepartureUt = 0.0, ArrivalUt = 0.0, TransferTime = 0.0, DepartureDv = 0.0, TimeToDeparture = 0.0;
	double PhaseAngleTarget = 0.0, PhaseAngleCurrent = 0.0, EjectionAngle = 0.0;
	bool bEjectionRetrograde = false;
	double NodeDv[3] = {};
	FString DepartureText, ArrivalText, DurationText, DepartureOffsetText, ArrivalOffsetText, DepartureDvText, LowOrbitText, HighOrbitText;

	bool operator==(const FKspTransferView& O) const;
};

/** KSPCORE_INVENTORY_* flags. */
namespace KspInventory
{
	inline constexpr uint32 Kerbal = 1, InReach = 2, ActiveVessel = 4, VolumeLimit = 8, MassLimit = 16;
	inline constexpr uint32 Modifier = 1;
}

struct FKspInventorySlot
{
	int32 Slot = 0;
	FString PartName, Title, Variant;
	int32 Quantity = 0, StackCapacity = 0;
	float PartMass = 0.0f, PackedVolume = 0.0f;
	bool bDeployable = false;

	bool operator==(const FKspInventorySlot&) const = default;
};

struct FKspInventory
{
	uint32 Flags = 0, PartId = 0, VesselId = 0;
	FString Kerbal, Title, PartName;
	int32 SlotCount = 0, FreeSlots = 0;
	float VolumeOccupied = 0.0f, VolumeLimit = 0.0f, MassOccupied = 0.0f, MassLimit = 0.0f, Distance = 0.0f;
	TArray<FKspInventorySlot> Slots;

	bool operator==(const FKspInventory&) const = default;
};

struct FKspHeldPart
{
	bool bHeld = false;
	int32 Quantity = 0;
	FString PartName, Title;

	bool operator==(const FKspHeldPart&) const = default;
};

struct FKspInventoryPreview
{
	bool bVolumeOver = false, bMassOver = false;
	float Volume = 0.0f, Mass = 0.0f;
};

struct FKspPlacement
{
	bool bReady = false, bOk = false;
	FString PartName;
	/** UE axes and centimetres, relative to the reference body's centre, as a part's state. */
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
};

struct FKspConstructionState
{
	bool bOpen = false;
	int32 Mode = 0, AssistingKerbals = 0;
	double WeightLimit = 0.0, Gravity = 0.0, MassLimit = 0.0;
};

struct KSPCOREBRIDGE_API FKspTools
{
	static bool Transfer(const FKspSim& Sim, FKspTransferView& Out);

	/** Every container of the loaded vessels (editor: of the ship) with its slots. */
	static void Inventories(const FKspSim& Sim, TArray<FKspInventory>& Out);
	static void Held(const FKspSim& Sim, FKspHeldPart& Out);
	/** 1: the cursor holds the part. */
	static int32 Pick(FKspSim& Sim, uint32 PartId, const FString& Kerbal, int32 Slot, uint32 Flags);
	/** 1 stored, 2 still holding, 0 refused, -1 error. */
	static int32 Put(FKspSim& Sim, uint32 PartId, const FString& Kerbal, int32 Slot, uint32 Flags);
	static bool Preview(const FKspSim& Sim, uint32 PartId, const FString& Kerbal, int32 Slot, FKspInventoryPreview& Out);
	static bool Return(FKspSim& Sim);
	static bool HoldNew(FKspSim& Sim, const FString& PartName);
	static bool Discard(FKspSim& Sim);
	/** KSP's screen message of the last refusal, or "". */
	static FString Refusal(const FKspSim& Sim);

	static bool Place(FKspSim& Sim, uint32 PartId, int32 Slot);
	static bool Placement(const FKspSim& Sim, FKspPlacement& Out);
	static bool PlaceButton(FKspSim& Sim, bool bConfirm);
	static bool ConstructionOpen(FKspSim& Sim, bool bOpen);
	static bool Construction(const FKspSim& Sim, FKspConstructionState& Out);

	/** The snapshot's model id of a part's name, 0: unknown. */
	static uint32 ModelId(const FString& PartName);
};
