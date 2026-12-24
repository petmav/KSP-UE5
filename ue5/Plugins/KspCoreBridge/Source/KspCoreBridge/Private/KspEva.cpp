#include "KspEva.h"

#include "KspCoreBridge.h"
#include "KspSim.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_eva.h"

static_assert(KspEvaFlag::Ready == KSPCORE_EVA_READY && KspEvaFlag::OnLadder == KSPCORE_EVA_ON_LADDER && KspEvaFlag::LadderInReach == KSPCORE_EVA_LADDER_IN_REACH &&
	KspEvaFlag::AirlockInReach == KSPCORE_EVA_AIRLOCK_IN_REACH && KspEvaFlag::HasJetpack == KSPCORE_EVA_HAS_JETPACK &&
	KspEvaFlag::JetpackDeployed == KSPCORE_EVA_JETPACK_DEPLOYED && KspEvaFlag::JetpackThrusting == KSPCORE_EVA_JETPACK_THRUSTING &&
	KspEvaFlag::Helmet == KSPCORE_EVA_HELMET && KspEvaFlag::NeckRing == KSPCORE_EVA_NECK_RING && KspEvaFlag::Lamp == KSPCORE_EVA_LAMP &&
	KspEvaFlag::Ragdoll == KSPCORE_EVA_RAGDOLL && KspEvaFlag::HasParachute == KSPCORE_EVA_HAS_PARACHUTE && KspEvaFlag::VisorDown == KSPCORE_EVA_VISOR_DOWN &&
	KspEvaFlag::SyntheticData == KSPCORE_EVA_SYNTHETIC_DATA && KspEvaFlag::BoardQuestion == KSPCORE_EVA_BOARD_QUESTION, "KspEvaFlag mirrors KSPCORE_EVA_*");
static_assert(KspEvaPack::Jetpack == KSPCORE_EVA_PACK_JETPACK && KspEvaPack::Backpack == KSPCORE_EVA_PACK_BACKPACK &&
	KspEvaPack::BackpackAlone == KSPCORE_EVA_PACK_BACKPACK_ALONE && KspEvaPack::Storage == KSPCORE_EVA_PACK_STORAGE &&
	KspEvaPack::StorageSlim == KSPCORE_EVA_PACK_STORAGE_SLIM && KspEvaPack::ChuteJetpack == KSPCORE_EVA_PACK_CHUTE_JETPACK &&
	KspEvaPack::ChuteAlone == KSPCORE_EVA_PACK_CHUTE_ALONE && KspEvaPack::ChuteContainer == KSPCORE_EVA_PACK_CHUTE_CONTAINER, "KspEvaPack mirrors KSPCORE_EVA_PACK_*");
static_assert(FKspEva::AnyHatch == KSPCORE_EVA_ANY_HATCH, "FKspEva::AnyHatch mirrors KSPCORE_EVA_ANY_HATCH");

namespace KspEvaBridge
{
	static FString Text(const char* In)
	{
		return In ? FString(UTF8_TO_TCHAR(In)) : FString();
	}
}

void FKspEva::ReadCrew(const FKspSim& Sim, uint32 PartId, TArray<FKspEvaCrew>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_eva_crew_member Members[32];
	const int32 Count = FMath::Min(int32(kspcore_eva_crew(Sim.Handle, PartId, Members, UE_ARRAY_COUNT(Members))), int32(UE_ARRAY_COUNT(Members)));
	for (int32 I = 0; I < Count; ++I)
	{
		FKspEvaCrew& Row = Out.AddDefaulted_GetRef();
		Row.Name = KspEvaBridge::Text(Members[I].name);
		Row.PartName = KspEvaBridge::Text(Members[I].part_name);
		Row.Trait = KspEvaBridge::Text(Members[I].trait);
		Row.Level = Members[I].level;
		Row.Seat = Members[I].seat;
	}
}

int32 FKspEva::Start(FKspSim& Sim, uint32 PartId, int32 CrewIndex, int32 Hatch, FString& OutRefusal)
{
	OutRefusal.Reset();
	if (!Sim.Handle)
	{
		return 0;
	}
	FKspFpGuard Guard;
	const uint32 Id = kspcore_eva_start(Sim.Handle, PartId, CrewIndex, Hatch);
	if (Id == 0)
	{
		OutRefusal = KspEvaBridge::Text(kspcore_eva_refusal(Sim.Handle));
		if (OutRefusal.IsEmpty())
		{
			OutRefusal = FKspSim::LastError();
		}
	}
	return int32(Id);
}

bool FKspEva::PickHatch(const FKspSim& Sim, const FVector& Origin, const FVector& Direction, uint32& OutPartId, int32& OutHatch)
{
	OutPartId = 0;
	OutHatch = AnyHatch;
	if (!Sim.Handle)
	{
		return false;
	}
	const FVector From = FKspAxis::PositionToUnity(Origin), Along = FKspAxis::DirectionToUnity(Direction);
	const double O[3] = { From.X, From.Y, From.Z }, D[3] = { Along.X, Along.Y, Along.Z };
	FKspFpGuard Guard;
	uint32_t Part = 0;
	int Hatch = 0;
	if (kspcore_eva_pick_hatch(Sim.Handle, O, D, &Part, &Hatch) != 1)
	{
		return false;
	}
	OutPartId = Part;
	OutHatch = Hatch;
	return true;
}

bool FKspEva::Board(FKspSim& Sim, int32 VesselId, FString& OutRefusal)
{
	OutRefusal.Reset();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	const int Result = kspcore_eva_board(Sim.Handle, uint32(VesselId));
	if (Result != 1)
	{
		OutRefusal = Result == 0 ? KspEvaBridge::Text(kspcore_eva_refusal(Sim.Handle)) : FKspSim::LastError();
	}
	return Result == 1;
}

bool FKspEva::DeclineBoard(FKspSim& Sim, int32 VesselId)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_eva_board_decline(Sim.Handle, uint32(VesselId)) == 1;
}

bool FKspEva::ReadState(const FKspSim& Sim, int32 VesselId, FKspEvaState& Out)
{
	Out = FKspEvaState();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_eva_state State;
	FMemory::Memzero(State);
	State.struct_size = sizeof(State);
	if (kspcore_eva_get_state(Sim.Handle, uint32(VesselId), &State) != 1)
	{
		return false;
	}
	Out.Flags = State.flags;
	Out.VesselId = int32(State.vessel_id);
	Out.PartId = State.part_id;
	Out.AirlockPartId = State.airlock_part_id;
	Out.LadderPartId = State.ladder_part_id;
	Out.CrewName = KspEvaBridge::Text(State.crew_name);
	Out.PartName = KspEvaBridge::Text(State.part_name);
	Out.FsmState = KspEvaBridge::Text(State.fsm_state);
	Out.Animation = KspEvaBridge::Text(State.animation);
	Out.Prompts = KspEvaBridge::Text(State.prompts);
	Out.StateTime = State.state_time;
	Out.Propellant = State.propellant;
	Out.PropellantMax = State.propellant_max;
	Out.Speed = State.speed;
	Out.HeightFromGround = State.height_from_ground;
	Out.VisorOffset = State.visor_offset;
	return true;
}

bool FKspEva::ReadLook(const FKspSim& Sim, int32 VesselId, FKspEvaLook& Out)
{
	Out = FKspEvaLook();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_eva_look Look;
	FMemory::Memzero(Look);
	Look.struct_size = sizeof(Look);
	if (kspcore_eva_get_look(Sim.Handle, uint32(VesselId), &Look) != 1)
	{
		return false;
	}
	Out.Packs = Look.packs;
	Out.SuitCombo = KspEvaBridge::Text(Look.suit_combo);
	Out.SuitTexture = KspEvaBridge::Text(Look.suit_texture);
	Out.NormalTexture = KspEvaBridge::Text(Look.normal_texture);
	Out.FlagUrl = KspEvaBridge::Text(Look.flag_url);
	Out.ChuteState = Look.chute_state;
	Out.ChuteSemiSpeed = Look.chute_semi_speed;
	Out.ChuteFullSpeed = Look.chute_full_speed;
	Out.ChuteSemiPitch = Look.chute_semi_pitch;
	return true;
}

void FKspEva::ReadClips(const FKspSim& Sim, int32 VesselId, TArray<FKspEvaClip>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_eva_animation Rows[32];
	const int32 Count = FMath::Min(int32(kspcore_eva_animations(Sim.Handle, uint32(VesselId), Rows, UE_ARRAY_COUNT(Rows))), int32(UE_ARRAY_COUNT(Rows)));
	for (int32 I = 0; I < Count; ++I)
	{
		FKspEvaClip& Row = Out.AddDefaulted_GetRef();
		Row.Name = KspEvaBridge::Text(Rows[I].name);
		Row.Weight = Rows[I].weight;
		Row.Time = Rows[I].time;
		Row.Length = Rows[I].length;
		Row.Speed = Rows[I].speed;
		Row.Layer = Rows[I].layer;
	}
}

void FKspEva::ReadJets(const FKspSim& Sim, int32 VesselId, TArray<FKspEvaJets>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_eva_jets Rows[16];
	const int32 Count = FMath::Min(int32(kspcore_eva_jet_groups(Sim.Handle, uint32(VesselId), Rows, UE_ARRAY_COUNT(Rows))), int32(UE_ARRAY_COUNT(Rows)));
	for (int32 I = 0; I < Count; ++I)
	{
		FKspEvaJets& Row = Out.AddDefaulted_GetRef();
		Row.Group = KspEvaBridge::Text(Rows[I].group);
		Row.bOn = Rows[I].on != 0;
		Row.Power = Rows[I].power;
	}
}
