#pragma once

#include "CoreMinimal.h"

class FKspSim;

/**
 * Kerbals outside their ship through the facade (WP-UE-32): kspcore_eva.h. Every call is for a running flight, between frames; without one
 * they return nothing. A kerbal outside is a vessel of type KspVesselType::Eva; its id here is FKspVesselState::Id.
 */

/** KSPCORE_EVA_* state flags. */
namespace KspEvaFlag
{
	inline constexpr uint32 Ready = 1;
	inline constexpr uint32 OnLadder = 2;
	inline constexpr uint32 LadderInReach = 4;
	inline constexpr uint32 AirlockInReach = 8;
	inline constexpr uint32 HasJetpack = 16;
	inline constexpr uint32 JetpackDeployed = 32;
	inline constexpr uint32 JetpackThrusting = 64;
	inline constexpr uint32 Helmet = 128;
	inline constexpr uint32 NeckRing = 256;
	inline constexpr uint32 Lamp = 512;
	inline constexpr uint32 Ragdoll = 1024;
	inline constexpr uint32 HasParachute = 2048;
	inline constexpr uint32 VisorDown = 4096;
	inline constexpr uint32 SyntheticData = 8192;
	inline constexpr uint32 BoardQuestion = 16384;
}

/** KSPCORE_EVA_PACK_*: the objects on the kerbal's back that are shown. */
namespace KspEvaPack
{
	inline constexpr uint32 Jetpack = 1;
	inline constexpr uint32 Backpack = 2;
	inline constexpr uint32 BackpackAlone = 4;
	inline constexpr uint32 Storage = 8;
	inline constexpr uint32 StorageSlim = 16;
	inline constexpr uint32 ChuteJetpack = 32;
	inline constexpr uint32 ChuteAlone = 64;
	inline constexpr uint32 ChuteContainer = 128;
}

/** ModuleParachute.deploymentStates as kspcore_eva_look sends it. */
namespace KspEvaChute
{
	inline constexpr int32 None = -1;
	inline constexpr int32 Stowed = 0;
	inline constexpr int32 Active = 1;
	inline constexpr int32 SemiDeployed = 2;
	inline constexpr int32 Deployed = 3;
	inline constexpr int32 Cut = 4;
}

/** One of a part's crew, in the part's order: its index is what Start takes. */
struct FKspEvaCrew
{
	FString Name;
	/** The part it becomes outside. */
	FString PartName;
	/** Pilot, Engineer, Scientist, Tourist. */
	FString Trait;
	int32 Level = 0;
	int32 Seat = INDEX_NONE;

	bool operator==(const FKspEvaCrew&) const = default;
};

struct FKspEvaState
{
	uint32 Flags = 0;
	int32 VesselId = 0;
	uint32 PartId = 0;
	uint32 AirlockPartId = 0;
	uint32 LadderPartId = 0;
	FString CrewName;
	/** kerbalEVA, kerbalEVAfemale ...: the model to draw. */
	FString PartName;
	/** KerbalFSM's state, by KSP's name. */
	FString FsmState;
	/** The clip with the largest weight. */
	FString Animation;
	/** KSP's key prompts of this frame, one per line. */
	FString Prompts;
	double StateTime = 0.0;
	double Propellant = 0.0, PropellantMax = 0.0;
	/** m/s along its movement direction. */
	float Speed = 0.0f;
	/** Metres; -1: nothing below. */
	float HeightFromGround = -1.0f;
	/** The visor texture's offset: 0 raised, 0.5 lowered. */
	float VisorOffset = 0.0f;

	bool Has(uint32 Flag) const { return (Flags & Flag) != 0; }
};

/** A clip that plays now. */
struct FKspEvaClip
{
	FString Name;
	float Weight = 0.0f;
	/** Seconds. */
	float Time = 0.0f;
	float Length = 0.0f;
	float Speed = 0.0f;
	int32 Layer = 0;
};

struct FKspEvaLook
{
	/** KspEvaPack bits. */
	uint32 Packs = 0;
	/** ProtoCrewMember.ComboId; empty: the prefab's own suit. */
	FString SuitCombo;
	/** GameDatabase textures of a suit of the player's own; empty: the combination's. */
	FString SuitTexture, NormalTexture;
	FString FlagUrl;
	/** KspEvaChute. */
	int32 ChuteState = -1;
	float ChuteSemiSpeed = 0.0f, ChuteFullSpeed = 0.0f;
	/** Degrees. */
	float ChuteSemiPitch = 0.0f;
};

/** One group of the jetpack's nozzles ("X+", "Pitch-" ...). */
struct FKspEvaJets
{
	FString Group;
	bool bOn = false;
	float Power = 0.0f;
};

struct KSPCOREBRIDGE_API FKspEva
{
	/** KSPCORE_EVA_ANY_HATCH: the part's own airlock, or another free one when that is obstructed. */
	static constexpr int32 AnyHatch = -1;

	/** The crew of a loaded part; empty for a part without one. */
	static void ReadCrew(const FKspSim& Sim, uint32 PartId, TArray<FKspEvaCrew>& Out);
	/** The id of the kerbal's new vessel, 0 when refused; OutRefusal is then KSP's message. */
	static int32 Start(FKspSim& Sim, uint32 PartId, int32 CrewIndex, int32 Hatch, FString& OutRefusal);
	/** The hatch under a ray (body relative, UE axes and centimetres; 300 m as KSP's CrewHatchController). */
	static bool PickHatch(const FKspSim& Sim, const FVector& Origin, const FVector& Direction, uint32& OutPartId, int32& OutHatch);
	/** The kerbal boards the part whose airlock it touches; a second call answers the board question with yes. False: refused, or a question is open. */
	static bool Board(FKspSim& Sim, int32 VesselId, FString& OutRefusal);
	/** The board question's Cancel. */
	static bool DeclineBoard(FKspSim& Sim, int32 VesselId);
	/** False when the vessel is no kerbal outside. */
	static bool ReadState(const FKspSim& Sim, int32 VesselId, FKspEvaState& Out);
	static bool ReadLook(const FKspSim& Sim, int32 VesselId, FKspEvaLook& Out);
	static void ReadClips(const FKspSim& Sim, int32 VesselId, TArray<FKspEvaClip>& Out);
	static void ReadJets(const FKspSim& Sim, int32 VesselId, TArray<FKspEvaJets>& Out);
};
