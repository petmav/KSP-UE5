#include "KspTools.h"
#include "KspSceneFlow.h"

#include "KspCoreBridge.h"
#include "KspSim.h"
#include "KspView.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_inventory.h"
#include "kspcore/kspcore_transfer.h"

static_assert(KspTransferCmd::Open == KSPCORE_CMD_TRANSFER_OPEN && KspTransferCmd::Target == KSPCORE_CMD_TRANSFER_TARGET &&
	KspTransferCmd::Position == KSPCORE_CMD_TRANSFER_POSITION && KspTransferCmd::Cancel == KSPCORE_CMD_TRANSFER_CANCEL &&
	KspTransferCmd::Recalculate == KSPCORE_CMD_TRANSFER_RECALCULATE && KspTransferCmd::Create == KSPCORE_CMD_TRANSFER_CREATE &&
	KspTransferCmd::Answer == KSPCORE_CMD_TRANSFER_ANSWER && KspTransferCmd::Warp == KSPCORE_CMD_TRANSFER_WARP, "KspTransferCmd mirrors KSPCORE_CMD_TRANSFER_*");
static_assert(KspTransferState::Calculating == KSPCORE_TRANSFER_CALCULATING && KspTransferState::Complete == KSPCORE_TRANSFER_COMPLETE, "KspTransferState");
static_assert(KspInventory::Kerbal == KSPCORE_INVENTORY_KERBAL && KspInventory::InReach == KSPCORE_INVENTORY_IN_REACH &&
	KspInventory::ActiveVessel == KSPCORE_INVENTORY_ACTIVE_VESSEL && KspInventory::VolumeLimit == KSPCORE_INVENTORY_VOLUME_LIMIT &&
	KspInventory::MassLimit == KSPCORE_INVENTORY_MASS_LIMIT && KspInventory::Modifier == KSPCORE_INVENTORY_MODIFIER, "KspInventory");

namespace
{
	FString Text(const char* In)
	{
		return In ? FString(UTF8_TO_TCHAR(In)) : FString();
	}
}

bool FKspTransferView::operator==(const FKspTransferView& O) const
{
	return bValid == O.bValid && bAvailable == O.bAvailable && bOpen == O.bOpen && bRunning == O.bRunning && bErrorState == O.bErrorState &&
		bFoundIntercept == O.bFoundIntercept && bCreateEnabled == O.bCreateEnabled && bNodeCreated == O.bNodeCreated && State == O.State &&
		Progress == O.Progress && Question == O.Question && PositionIndex == O.PositionIndex && TargetBody == O.TargetBody && Targets == O.Targets &&
		Positions == O.Positions && ErrorText == O.ErrorText && HelpText == O.HelpText && QuestionMessage == O.QuestionMessage &&
		DepartureText == O.DepartureText && ArrivalText == O.ArrivalText && DurationText == O.DurationText && DepartureOffsetText == O.DepartureOffsetText &&
		ArrivalOffsetText == O.ArrivalOffsetText && DepartureDvText == O.DepartureDvText && LowOrbitText == O.LowOrbitText && HighOrbitText == O.HighOrbitText;
}

/** A target's label: core marks a moon with "* " and gives the body's name as its localization tag, with the grammar mark KSP cuts off. */
static FString BodyLabel(const FString& Label)
{
	const int32 At = Label.Find(TEXT("#autoLOC_"));
	if (At == INDEX_NONE)
	{
		return Label;
	}
	FString Name = FKspSceneFlow::Localize(*Label.Mid(At));
	int32 Mark = INDEX_NONE;
	if (Name.FindLastChar(TEXT('^'), Mark))
	{
		Name.LeftInline(Mark);
	}
	return Label.Left(At) + Name;
}

bool FKspTools::Transfer(const FKspSim& Sim, FKspTransferView& Out)
{
	Out = FKspTransferView();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	const kspcore_transfer_view* V = kspcore_transfer_get(Sim.Handle);
	if (!V)
	{
		return false;
	}
	Out.bValid = V->valid != 0;
	Out.bAvailable = V->available != 0;
	Out.bOpen = V->open != 0;
	Out.bRunning = V->running != 0;
	Out.bErrorState = V->error_state != 0;
	Out.bFoundIntercept = V->found_intercept != 0;
	Out.bCreateEnabled = V->create_enabled != 0;
	Out.bNodeCreated = V->node_created != 0;
	Out.State = V->state;
	Out.Progress = V->progress;
	Out.Question = V->question;
	Out.PositionIndex = V->position_index;
	Out.SourceBody = V->source_body;
	Out.TargetBody = V->target_body;
	for (uint32 I = 0; I < V->target_count; ++I)
	{
		const kspcore_transfer_target& T = *reinterpret_cast<const kspcore_transfer_target*>(
			reinterpret_cast<const uint8*>(V->targets) + I * V->targets->struct_size);
		Out.Targets.Add({ T.body_id, T.selected != 0, BodyLabel(Text(T.label)), Text(T.window_start_text), Text(T.window_end_text) });
	}
	for (uint32 I = 0; I < V->position_count; ++I)
	{
		Out.Positions.Add(Text(V->positions[I]));
	}
	Out.ErrorText = Text(V->error_text);
	Out.HelpText = Text(V->help_text);
	Out.StateText = Text(V->state_text);
	Out.QuestionTitle = Text(V->question_title);
	Out.QuestionMessage = Text(V->question_message);
	Out.QuestionOk = Text(V->question_ok);
	Out.QuestionLeave = Text(V->question_leave);
	Out.QuestionCancel = Text(V->question_cancel);
	Out.HeaderTarget = Text(V->header_target);
	Out.HeaderWindowStart = Text(V->header_window_start);
	Out.HeaderWindowEnd = Text(V->header_window_end);
	Out.LabelDeparture = Text(V->label_departure);
	Out.LabelDepartureDv = Text(V->label_departure_dv);
	Out.LabelArrival = Text(V->label_arrival);
	Out.LabelArrivalDv = Text(V->label_arrival_dv);
	Out.LabelDuration = Text(V->label_duration);
	Out.DepartureUt = V->departure_ut;
	Out.ArrivalUt = V->arrival_ut;
	Out.TransferTime = V->transfer_time;
	Out.DepartureDv = V->departure_dv;
	Out.TimeToDeparture = V->time_to_departure;
	Out.PhaseAngleTarget = V->phase_angle_target;
	Out.PhaseAngleCurrent = V->phase_angle_current;
	Out.EjectionAngle = V->ejection_angle;
	Out.bEjectionRetrograde = V->ejection_angle_retrograde != 0;
	for (int32 I = 0; I < 3; ++I)
	{
		Out.NodeDv[I] = V->node_dv[I];
	}
	Out.DepartureText = Text(V->departure_text);
	Out.ArrivalText = Text(V->arrival_text);
	Out.DurationText = Text(V->duration_text);
	Out.DepartureOffsetText = Text(V->departure_offset_text);
	Out.ArrivalOffsetText = Text(V->arrival_offset_text);
	Out.DepartureDvText = Text(V->departure_dv_text);
	Out.LowOrbitText = Text(V->low_circularization_text);
	Out.HighOrbitText = Text(V->high_circularization_text);
	return true;
}

void FKspTools::Inventories(const FKspSim& Sim, TArray<FKspInventory>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_inventory_container Containers[64];
	const int32 Count = FMath::Min<int32>(int32(kspcore_inventory_containers(Sim.Handle, Containers, 64)), 64);
	for (int32 I = 0; I < Count; ++I)
	{
		const kspcore_inventory_container& C = Containers[I];
		FKspInventory& In = Out.AddDefaulted_GetRef();
		In.Flags = C.flags;
		In.PartId = C.part_id;
		In.VesselId = C.vessel_id;
		In.Kerbal = Text(C.kerbal);
		In.Title = Text(C.title);
		In.PartName = Text(C.part_name);
		In.SlotCount = C.slots;
		In.FreeSlots = C.free_slots;
		In.VolumeOccupied = C.volume_occupied;
		In.VolumeLimit = C.volume_limit;
		In.MassOccupied = C.mass_occupied;
		In.MassLimit = C.mass_limit;
		In.Distance = C.distance;
	}
	// a kerbal outside is a part without a title: the vessel carries the name
	if (const kspcore_snapshot_view* Snap = kspcore_snapshot(Sim.Handle))
	{
		for (uint32 I = 0; I < Snap->vessel_count; ++I)
		{
			const kspcore_vessel_state& V = Snap->vessels[I];
			if ((V.flags & KSPCORE_VESSEL_ACTIVE) != 0)
			{
				for (FKspInventory& In : Out)
				{
					if (In.Title.IsEmpty() && (In.Flags & KspInventory::ActiveVessel) != 0)
					{
						In.Title = Text(V.name);
					}
				}
			}
		}
	}
	// the slots after all containers: each call reuses core's texts
	for (FKspInventory& In : Out)
	{
		kspcore_inventory_slot Slots[128];
		const FTCHARToUTF8 Kerbal(*In.Kerbal);
		const int32 N = FMath::Min<int32>(int32(kspcore_inventory_slots(Sim.Handle, In.PartId, Kerbal.Get(), Slots, 128)), 128);
		for (int32 I = 0; I < N; ++I)
		{
			const kspcore_inventory_slot& S = Slots[I];
			In.Slots.Add({ S.slot, Text(S.part_name), Text(S.title), Text(S.variant), S.quantity, S.stack_capacity, S.part_mass, S.packed_volume,
				S.deployable != 0 });
		}
	}
}

void FKspTools::Held(const FKspSim& Sim, FKspHeldPart& Out)
{
	Out = FKspHeldPart();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_inventory_held H = {};
	H.struct_size = sizeof H;
	if (kspcore_inventory_get_held(Sim.Handle, &H) == 1)
	{
		Out = { true, H.quantity, Text(H.part_name), Text(H.title) };
	}
}

int32 FKspTools::Pick(FKspSim& Sim, uint32 PartId, const FString& Kerbal, int32 Slot, uint32 Flags)
{
	if (!Sim.Handle)
	{
		return 0;
	}
	FKspFpGuard Guard;
	const FTCHARToUTF8 Name(*Kerbal);
	return kspcore_inventory_pick(Sim.Handle, PartId, Name.Get(), Slot, Flags);
}

int32 FKspTools::Put(FKspSim& Sim, uint32 PartId, const FString& Kerbal, int32 Slot, uint32 Flags)
{
	if (!Sim.Handle)
	{
		return 0;
	}
	FKspFpGuard Guard;
	const FTCHARToUTF8 Name(*Kerbal);
	return kspcore_inventory_put(Sim.Handle, PartId, Name.Get(), Slot, Flags);
}

bool FKspTools::Preview(const FKspSim& Sim, uint32 PartId, const FString& Kerbal, int32 Slot, FKspInventoryPreview& Out)
{
	Out = FKspInventoryPreview();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	const FTCHARToUTF8 Name(*Kerbal);
	kspcore_inventory_preview P = {};
	P.struct_size = sizeof P;
	if (kspcore_inventory_get_preview(Sim.Handle, PartId, Name.Get(), Slot, 0, &P) != 1)
	{
		return false;
	}
	Out = { P.volume_over != 0, P.mass_over != 0, P.volume, P.mass };
	return true;
}

bool FKspTools::Return(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_inventory_return(Sim.Handle) == 1;
}

bool FKspTools::HoldNew(FKspSim& Sim, const FString& PartName)
{
	FKspFpGuard Guard;
	const FTCHARToUTF8 Name(*PartName);
	return Sim.Handle && kspcore_inventory_hold_new(Sim.Handle, Name.Get()) == 1;
}

bool FKspTools::Discard(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_inventory_discard(Sim.Handle) == 1;
}

FString FKspTools::Refusal(const FKspSim& Sim)
{
	if (!Sim.Handle)
	{
		return FString();
	}
	FKspFpGuard Guard;
	return Text(kspcore_inventory_refusal(Sim.Handle));
}

bool FKspTools::Place(FKspSim& Sim, uint32 PartId, int32 Slot)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_inventory_place(Sim.Handle, PartId, Slot) == 1;
}

bool FKspTools::Placement(const FKspSim& Sim, FKspPlacement& Out)
{
	Out = FKspPlacement();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_inventory_placement P = {};
	P.struct_size = sizeof P;
	if (kspcore_inventory_get_placement(Sim.Handle, &P) != 1)
	{
		return false;
	}
	Out.bReady = P.ready != 0;
	Out.bOk = P.ok != 0;
	Out.PartName = Text(P.part_name);
	Out.Position = FKspAxis::PositionToUe(FVector(P.position[0], P.position[1], P.position[2]));
	Out.Rotation = FKspAxis::RotationToUe(FQuat(P.rotation[0], P.rotation[1], P.rotation[2], P.rotation[3])).GetNormalized();
	return true;
}

bool FKspTools::PlaceButton(FKspSim& Sim, bool bConfirm)
{
	FKspFpGuard Guard;
	return Sim.Handle && (bConfirm ? kspcore_inventory_place_confirm(Sim.Handle) : kspcore_inventory_place_cancel(Sim.Handle)) == 1;
}

bool FKspTools::ConstructionOpen(FKspSim& Sim, bool bOpen)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_construction_open(Sim.Handle, bOpen ? 1 : 0) == 1;
}

bool FKspTools::Construction(const FKspSim& Sim, FKspConstructionState& Out)
{
	Out = FKspConstructionState();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_construction_state S = {};
	S.struct_size = sizeof S;
	if (kspcore_construction_get_state(Sim.Handle, &S) != 1)
	{
		return false;
	}
	Out = { S.open != 0, S.mode, S.assisting_kerbals, S.weight_limit, S.gravity, S.mass_limit };
	return true;
}

uint32 FKspTools::ModelId(const FString& PartName)
{
	FKspFpGuard Guard;
	const FTCHARToUTF8 Name(*PartName);
	return kspcore_game_model_id(Name.Get());
}
