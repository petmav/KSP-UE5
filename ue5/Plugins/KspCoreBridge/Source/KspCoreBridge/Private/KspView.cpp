#include "KspView.h"

#include "KspCoreBridge.h"
#include "KspSim.h"
#include "KspCareer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "kspcore/kspcore_camera.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_lamps.h"
#include "kspcore/kspcore_part_transfer.h"
#include "kspcore/kspcore_view.h"

static_assert(KspMarker::Count == KSPCORE_MARKER_COUNT && KspMarker::Prograde == KSPCORE_MARKER_PROGRADE &&
	KspMarker::Retrograde == KSPCORE_MARKER_RETROGRADE && KspMarker::Normal == KSPCORE_MARKER_NORMAL &&
	KspMarker::AntiNormal == KSPCORE_MARKER_ANTINORMAL && KspMarker::RadialIn == KSPCORE_MARKER_RADIAL_IN &&
	KspMarker::RadialOut == KSPCORE_MARKER_RADIAL_OUT && KspMarker::Target == KSPCORE_MARKER_TARGET &&
	KspMarker::AntiTarget == KSPCORE_MARKER_ANTITARGET, "KspMarker mirrors KSPCORE_MARKER_*");
static_assert(KspCommand::CycleSpeedMode == KSPCORE_CMD_CYCLE_SPEED_MODE && KspCommand::AltimeterMode == KSPCORE_CMD_ALTIMETER_MODE &&
	KspCommand::ResourceMode == KSPCORE_CMD_RESOURCE_MODE && KspCommand::ManeuverAdd == KSPCORE_CMD_MANEUVER_ADD &&
	KspCommand::ManeuverSetDv == KSPCORE_CMD_MANEUVER_SET_DV && KspCommand::ManeuverRemove == KSPCORE_CMD_MANEUVER_REMOVE,
	"KspCommand mirrors KSPCORE_CMD_* of the view domain");
static_assert(KspCommand::SasMode == KSPCORE_CMD_SAS_MODE && KspCommand::MapSetTarget == KSPCORE_CMD_MAP_SET_TARGET,
	"KspCommand mirrors KSPCORE_CMD_* of the frame and camera domains");
static_assert(KspCommand::SetActiveVessel == KSPCORE_CMD_SET_ACTIVE_VESSEL && KspCommand::SetTargetVessel == KSPCORE_CMD_SET_TARGET_VESSEL &&
	KspCommand::SetTargetBody == KSPCORE_CMD_SET_TARGET_BODY && KspCommand::ClearTarget == KSPCORE_CMD_CLEAR_TARGET &&
	KspCommand::BurnPercent == KSPCORE_CMD_BURN_PERCENT && KspCommand::BurnExtended == KSPCORE_CMD_BURN_EXTENDED &&
	KspCommand::BurnDismiss == KSPCORE_CMD_BURN_DISMISS && KspCommand::WarpToManeuver == KSPCORE_CMD_WARP_TO_MANEUVER &&
	KspCommand::MapFilterToggle == KSPCORE_CMD_MAP_FILTER_TOGGLE && KspCommand::MapFilterSolo == KSPCORE_CMD_MAP_FILTER_SOLO,
	"KspCommand mirrors KSPCORE_CMD_* (WP-UE-04c, WP-UE-02d)");
static_assert(KspMapFilter::Debris == KSPCORE_FILTER_DEBRIS && KspMapFilter::Unknown == KSPCORE_FILTER_UNKNOWN &&
	KspMapFilter::SpaceObjects == KSPCORE_FILTER_SPACE_OBJECTS && KspMapFilter::Probes == KSPCORE_FILTER_PROBES &&
	KspMapFilter::Rovers == KSPCORE_FILTER_ROVERS && KspMapFilter::Landers == KSPCORE_FILTER_LANDERS && KspMapFilter::Ships == KSPCORE_FILTER_SHIPS &&
	KspMapFilter::Stations == KSPCORE_FILTER_STATIONS && KspMapFilter::Bases == KSPCORE_FILTER_BASES && KspMapFilter::Evas == KSPCORE_FILTER_EVAS &&
	KspMapFilter::Flags == KSPCORE_FILTER_FLAGS && KspMapFilter::Planes == KSPCORE_FILTER_PLANES && KspMapFilter::Relays == KSPCORE_FILTER_RELAYS &&
	KspMapFilter::DeployedScience == KSPCORE_FILTER_DEPLOYED_SCIENCE, "KspMapFilter mirrors KSPCORE_FILTER_*");
static_assert(KspTargetMarker::AscendingNode == KSPCORE_TARGET_ASCENDING_NODE && KspTargetMarker::DescendingNode == KSPCORE_TARGET_DESCENDING_NODE &&
	KspTargetMarker::Intersect1Own == KSPCORE_TARGET_INTERSECT1_OWN && KspTargetMarker::Intersect1Target == KSPCORE_TARGET_INTERSECT1_TARGET &&
	KspTargetMarker::Intersect2Own == KSPCORE_TARGET_INTERSECT2_OWN && KspTargetMarker::Intersect2Target == KSPCORE_TARGET_INTERSECT2_TARGET &&
	KspTargetMarker::ApproachOwn == KSPCORE_TARGET_APPROACH_OWN && KspTargetMarker::ApproachTarget == KSPCORE_TARGET_APPROACH_TARGET,
	"KspTargetMarker mirrors KSPCORE_TARGET_*");
static_assert(KspPartItem::Event == KSPCORE_PART_ITEM_EVENT && KspPartItem::Field == KSPCORE_PART_ITEM_FIELD, "KspPartItem mirrors KSPCORE_PART_ITEM_*");
static_assert(KspPatchNode::Ap == KSPCORE_PATCH_NODE_AP && KspPatchNode::Pe == KSPCORE_PATCH_NODE_PE && KspPatchNode::End == KSPCORE_PATCH_NODE_END &&
	KspPatchNode::RefBody == KSPCORE_PATCH_NODE_REF_BODY, "KspPatchNode mirrors KSPCORE_PATCH_NODE_*");

namespace
{
	FString Utf8(const char* Text) { return Text ? FString(UTF8_TO_TCHAR(Text)) : FString(); }
	FVector3f Vec(const float* V) { return FVector3f(V[0], V[1], V[2]); }
	FQuat4f Quat(const float* Q) { return FQuat4f(Q[0], Q[1], Q[2], Q[3]); }

	void CopyPoints(TArray<FVector>& Out, const double* Points, uint32 Count)
	{
		Out.Reserve(Count);
		for (uint32 I = 0; I < Count; ++I)
		{
			Out.Emplace(Points[3 * I], Points[3 * I + 1], Points[3 * I + 2]);
		}
	}
	FVector Vec3(const double* V) { return FVector(V[0], V[1], V[2]); }

	// struct_size rule: the elements of an array are as large as the producer's version of them
	template <typename T>
	const T& Element(const T* Array, uint32 Index)
	{
		return *reinterpret_cast<const T*>(reinterpret_cast<const uint8*>(Array) + size_t(Index) * Array->struct_size);
	}
}

static_assert(KspVesselType::Debris == KSPCORE_VESSELTYPE_DEBRIS && KspVesselType::Ship == KSPCORE_VESSELTYPE_SHIP &&
	KspVesselType::DeployedGroundPart == KSPCORE_VESSELTYPE_DEPLOYED_GROUND_PART);
static_assert(KspPartControl::Toggle == KSPCORE_PART_CONTROL_TOGGLE && KspPartControl::FloatRange == KSPCORE_PART_CONTROL_FLOAT_RANGE &&
	KspPartControl::Choose == KSPCORE_PART_CONTROL_CHOOSE && KspPartControl::Color == KSPCORE_PART_CONTROL_COLOR);

namespace
{
	void ReadMission(kspcore_sim* Handle, FKspMissionView& Out)
	{
		Out = FKspMissionView();
		kspcore_mission_state State;
		FMemory::Memzero(State);
		State.struct_size = sizeof(State);
		if (kspcore_mission_get_state(Handle, &State) != 1)
		{
			return;
		}
		Out.bValid = true;
		Out.State = State.state;
		Out.Title = Utf8(State.title);
		Out.bScoreEnabled = State.score_enabled != 0;
		Out.Score = State.score;
		Out.MaxScore = State.max_score;
		Out.EndMessage = Utf8(State.end_message);
		Out.EndScoreText = Utf8(State.end_score_text);
		Out.EndSerial = State.end_serial;
		Out.DialogCount = State.dialog_count;
		Out.DialogHeading = Utf8(State.dialog_heading);
		Out.DialogMessage = Utf8(State.dialog_message);
		Out.DialogButton = Utf8(State.dialog_button);
		for (int32 I = 0; I < State.objective_count; ++I)
		{
			kspcore_mission_objective Objective;
			FMemory::Memzero(Objective);
			Objective.struct_size = sizeof(Objective);
			if (kspcore_mission_get_objective(Handle, I, &Objective) == 1)
			{
				FKspMissionObjective& D = Out.Objectives.AddDefaulted_GetRef();
				D.Title = Utf8(Objective.title);
				D.Description = Utf8(Objective.description);
				D.bReached = Objective.reached != 0;
				D.bActive = Objective.active != 0;
				D.bNext = Objective.next != 0;
			}
		}
	}
}

void FKspSim::ReadHud(FKspHudData& Out) const
{
	Out = FKspHudData();
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	if (const kspcore_navball_view* N = kspcore_view_navball(Handle); N && N->valid)
	{
		FKspNavballView& V = Out.Navball;
		V.bValid = true;
		V.Rotation = Quat(N->rotation);
		V.Attitude = Quat(N->attitude);
		for (int32 I = 0; I < KspMarker::Count; ++I)
		{
			V.Markers[I].bActive = N->markers[I].active != 0;
			V.Markers[I].LocalPosition = Vec(N->markers[I].local_position);
			V.Markers[I].Opacity = N->markers[I].opacity;
		}
		V.Heading = Utf8(N->heading);
		V.bManeuver = N->maneuver_active != 0;
		V.bManeuverVector = N->maneuver_vector_active != 0;
		V.bManeuverArrow = N->maneuver_arrow_active != 0;
		V.ManeuverVector = Vec(N->maneuver_vector);
		V.ManeuverArrowPosition = Vec(N->maneuver_arrow_position);
		V.ManeuverArrowRotation = Quat(N->maneuver_arrow_rotation);
		V.ManeuverDvRemaining = N->maneuver_dv_remaining;
		V.ManeuverReadout = Utf8(N->maneuver_readout);
	}
	if (const kspcore_readouts_view* R = kspcore_view_readouts(Handle); R && R->valid)
	{
		FKspReadoutsView& V = Out.Readouts;
		V.bValid = true;
		V.SpeedMode = R->speed_mode;
		V.SpeedAlignment = R->speed_alignment;
		V.SpeedTitle = Utf8(R->speed_title);
		V.SpeedText = Utf8(R->speed_text);
		V.AltimeterMode = R->altimeter_mode;
		V.bAltitudeValid = R->altitude_valid != 0;
		V.Altitude = R->altitude_value;
		for (uint32 I = 0; I < R->drum_count && I < KSPCORE_MAX_DRUMS; ++I)
		{
			V.DrumDigits.Add(R->drums[I].n);
		}
		V.bHasUnitDrum = R->has_unit_drum != 0;
		V.UnitDigit = R->unit_drum.n;
		V.UnitLabelIndex = R->unit_label_index;
		V.bNegative = R->negative != 0;
		V.VerticalSpeed = R->vertical_speed;
		V.bSinkRateLed = R->sink_rate_led != 0;
	}
	if (const kspcore_staging_view* S = kspcore_view_staging(Handle); S && S->valid)
	{
		Out.Staging.bValid = true;
		Out.Staging.CurrentStage = S->current_stage;
		Out.Staging.bDeltaVReady = S->delta_v_ready != 0;
		Out.Staging.TotalDvVac = S->total_dv_vac;
		Out.Staging.TotalDvAsl = S->total_dv_asl;
		Out.Staging.TotalDvActual = S->total_dv_actual;
		Out.Staging.TotalBurnTime = S->total_burn_time;
		for (uint32 I = 0; I < S->stage_count; ++I)
		{
			const kspcore_staging_stage& Stage = Element(S->stages, I);
			FKspStagingStage& Dst = Out.Staging.Stages.AddDefaulted_GetRef();
			Dst.InverseStage = Stage.inverse_stage;
			Dst.bHasDeltaV = Stage.has_delta_v != 0;
			Dst.DvVac = Stage.dv_vac;
			Dst.DvAsl = Stage.dv_asl;
			Dst.DvActual = Stage.dv_actual;
			Dst.TwrVac = Stage.twr_vac;
			Dst.TwrAsl = Stage.twr_asl;
			Dst.TwrActual = Stage.twr_actual;
			Dst.StartMass = Stage.start_mass;
			Dst.EndMass = Stage.end_mass;
			Dst.BurnTime = Stage.burn_time;
			for (uint32 K = 0; K < Stage.icon_count; ++K)
			{
				const kspcore_staging_icon& Icon = Element(S->icons, Stage.first_icon + K);
				FKspStagingIcon& D = Dst.Icons.AddDefaulted_GetRef();
				D.PartId = Icon.part_id;
				D.Icon = Utf8(Icon.icon);
				D.InverseStage = Icon.inverse_stage;
				D.GroupLeadId = Icon.group_lead_id;
				D.GroupedCount = Icon.grouped_count;
				D.bGrouped = Icon.grouped != 0;
				D.bExpanded = Icon.expanded != 0;
				D.bActive = Icon.active != 0;
			}
		}
	}
	if (const kspcore_flight_view* F = kspcore_view_flight(Handle); F && F->valid)
	{
		FKspFlightView& V = Out.Flight;
		V.bValid = true;
		V.Throttle = F->throttle;
		V.GForce = F->g_force;
		V.bSas = F->sas_enabled != 0;
		V.bRcs = F->rcs_enabled != 0;
		V.bSasUiVisible = F->sas_ui_visible != 0;
		V.SasMode = F->sas_mode;
		V.SasShown = F->sas_shown;
		V.SasUsable = F->sas_usable;
		V.SasLit = F->sas_lit;
		V.ControlPitch = F->ctrl_pitch, V.ControlYaw = F->ctrl_yaw, V.ControlRoll = F->ctrl_roll;
		V.ControlX = F->ctrl_x, V.ControlY = F->ctrl_y, V.ControlZ = F->ctrl_z;
		V.bPrecision = F->precision_mode != 0;
		V.Atmosphere = F->atmosphere;
	}
	kspcore_flight_ui_state Ui;
	FMemory::Memzero(Ui);
	Ui.struct_size = sizeof(Ui);
	if (kspcore_flight_ui(Handle, &Ui) == 1)
	{
		Out.FlightUi = { true, Ui.mode, Ui.rotation != 0, Ui.stage_stack != 0 };
	}
	if (const kspcore_burn_view* B = kspcore_view_burn(Handle); B && B->valid)
	{
		FKspBurnView& V = Out.Burn;
		V.bValid = true;
		V.bShown = B->shown != 0;
		V.GaugeValue = B->gauge_value;
		V.GaugeMax = B->gauge_max;
		V.bRedGauge = B->red_gauge_active != 0;
		V.RedGaugeValue = B->red_gauge_value;
		V.RedGaugeMax = B->red_gauge_max;
		V.bStartBurnShown = B->start_burn_shown != 0;
		V.bBurnBeforeShown = B->burn_before_shown != 0;
		V.bPercentButtonsEnabled = B->percent_buttons_enabled != 0;
		V.bAcceptShown = B->accept_shown != 0;
		V.bDismissShown = B->dismiss_shown != 0;
		V.bDismissEnabled = B->dismiss_enabled != 0;
		V.bWarpToEnabled = B->warp_to_enabled != 0;
		V.BurnBeforePercent = B->burn_before_percent;
		V.PercentText = Utf8(B->percent_text);
		V.BurnTimeText = Utf8(B->burn_time_text);
		V.NodeTimeText = Utf8(B->node_time_text);
		V.StartBurnText = Utf8(B->start_burn_text);
		for (uint32 I = 0; I < B->marker_count; ++I)
		{
			const kspcore_burn_stage_marker& M = Element(B->markers, I);
			V.Markers.Add({ M.stage, M.value, M.max_value, M.offset_marker != 0, Utf8(M.label) });
		}
	}
	if (const kspcore_target_view* T = kspcore_view_target(Handle); T && T->valid)
	{
		Out.bMapView = CameraView.bValid && CameraView.bMapValid;
		Out.MapFilter = T->map_filter;
	}
	const kspcore_resource_row* Rows = nullptr;
	const uint32 RowCount = kspcore_view_resources(Handle, &Rows);
	for (uint32 I = 0; I < RowCount; ++I)
	{
		const kspcore_resource_row& Row = Element(Rows, I);
		FKspResourceRow& D = Out.Resources.AddDefaulted_GetRef();
		D.ResourceId = Row.resource_id;
		D.bStageMode = Row.stage_mode != 0;
		D.Amount = Row.amount;
		D.MaxAmount = Row.max_amount;
		D.Bar = Row.bar;
		D.Rate = Row.rate;
		D.Name = Utf8(Row.name);
		D.AmountText = Utf8(Row.amount_text);
		D.MaxText = Utf8(Row.max_text);
		D.RateText = Utf8(Row.rate_text);
	}
	const kspcore_screen_message* Messages = nullptr;
	const uint32 MessageCount = kspcore_view_screen_messages(Handle, &Messages);
	for (uint32 I = 0; I < MessageCount; ++I)
	{
		const kspcore_screen_message& M = Element(Messages, I);
		FKspScreenMessage& D = Out.Messages.AddDefaulted_GetRef();
		D.Style = M.style;
		D.Duration = M.duration;
		D.StartTime = M.start_time;
		D.Text = Utf8(M.text);
	}
	if (Out.bMapView)
	{
		for (int32 Bit = 1; Bit <= KspMapFilter::DeployedScience; Bit <<= 1)
		{
			Out.FilterCounts.Add(Bit, kspcore_view_map_filter_count(Handle, Bit));
		}
	}
	ReadMission(Handle, Out.Mission);
}

void FKspSim::ReadMap(FKspMapData& Out) const
{
	Out = FKspMapData();
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_orbit_view* Orbits = nullptr;
	const uint32 OrbitCount = kspcore_view_orbits(Handle, &Orbits);
	for (uint32 I = 0; I < OrbitCount; ++I)
	{
		const kspcore_orbit_view& O = Element(Orbits, I);
		FKspOrbitLine& D = Out.Orbits.AddDefaulted_GetRef();
		D.VesselId = O.vessel_id;
		D.BodyId = O.body_id;
		D.ReferenceBodyId = O.reference_body_id;
		CopyPoints(D.Points, O.points, O.point_count);
		D.DrawEnd = O.draw_end;
		D.Ap = Vec3(O.ap);
		D.Pe = Vec3(O.pe);
		D.bApVisible = O.ap_visible != 0;
		D.bPeVisible = O.pe_visible != 0;
		D.ApCaption = Utf8(O.ap_caption);
		D.PeCaption = Utf8(O.pe_caption);
		D.CaptionLine1 = Utf8(O.caption_line1);
		D.CaptionLine2 = Utf8(O.caption_line2);
		D.bLineActive = O.line_active != 0;
		D.LineOpacity = O.line_opacity;
		D.bOpacityKnown = O.opacity_known != 0;
		D.bIconVisible = O.icon_visible != 0;
		D.VesselType = O.vessel_type;
	}
	const kspcore_patch_view* Patches = nullptr;
	const uint32 PatchCount = kspcore_view_patches(Handle, &Patches);
	for (uint32 I = 0; I < PatchCount; ++I)
	{
		const kspcore_patch_view& P = Element(Patches, I);
		FKspPatch& D = Out.Patches.AddDefaulted_GetRef();
		D.Index = P.index;
		D.bFlightPlan = P.flight_plan != 0;
		D.bVisible = P.visible != 0;
		D.ColorIndex = P.color_index;
		D.ReferenceBodyId = P.reference_body_id;
		D.NextBodyId = P.next_body_id;
		D.StartTransition = P.start_transition;
		D.EndTransition = P.end_transition;
		D.StartUt = P.start_ut;
		D.EndUt = P.end_ut;
		CopyPoints(D.Points, P.points, P.point_count);
		D.Ap = Vec3(P.ap);
		D.Pe = Vec3(P.pe);
		D.Start = Vec3(P.start);
		D.End = Vec3(P.end);
		D.RefBody = Vec3(P.ref_body);
		D.NodesVisible = P.nodes_visible;
		D.ApCaption = Utf8(P.ap_caption);
		D.PeCaption = Utf8(P.pe_caption);
		D.EndCaption = Utf8(P.end_caption);
		D.RefBodyCaption = Utf8(P.ref_body_caption);
	}
	const kspcore_maneuver_view* Maneuvers = nullptr;
	const uint32 ManeuverCount = kspcore_view_maneuvers(Handle, &Maneuvers);
	for (uint32 I = 0; I < ManeuverCount; ++I)
	{
		const kspcore_maneuver_view& M = Element(Maneuvers, I);
		FKspManeuver& D = Out.Maneuvers.AddDefaulted_GetRef();
		D.Ut = M.ut;
		FMemory::Memcpy(D.DeltaV, M.delta_v, sizeof(D.DeltaV));
		D.BurnDv = M.burn_dv;
		D.TimeTo = M.time_to;
	}
	if (const kspcore_target_view* T = kspcore_view_target(Handle); T && T->valid)
	{
		Out.Target.bValid = true;
		Out.Target.VesselId = T->target_vessel_id;
		Out.Target.BodyId = T->target_body_id;
		Out.Target.MapFilter = T->map_filter;
		for (uint32 I = 0; I < T->marker_count; ++I)
		{
			const kspcore_target_marker& M = Element(T->markers, I);
			FKspTargetMarkerView& D = Out.Target.Markers.AddDefaulted_GetRef();
			D.Kind = M.kind;
			D.Position = Vec3(M.pos);
			D.LineEnd = Vec3(M.pos2);
			D.bLine = M.line != 0;
			D.Text[0] = Utf8(M.header);
			D.Text[1] = Utf8(M.line1);
			D.Text[2] = Utf8(M.line2);
			D.Text[3] = Utf8(M.line3);
		}
	}
	const char* Names[512];
	const size_t Count = FMath::Min<size_t>(kspcore_camera_map_targets(Handle, Names, UE_ARRAY_COUNT(Names)), UE_ARRAY_COUNT(Names));
	for (size_t I = 0; I < Count; ++I)
	{
		Out.TargetNames.Add(Utf8(Names[I]));
	}
	kspcore_camera_info Info;
	FMemory::Memzero(Info);
	Info.struct_size = sizeof(Info);
	if (kspcore_camera_get(Handle, &Info) == 1 && Info.valid != 0)
	{
		Out.TargetIndex = Info.map_target_index;
		Out.CameraDistance = Info.map_distance;
	}
}

void FKspSim::ReadPartWindow(uint32 PartId, TArray<FKspPartWindowItem>& Out) const
{
	Out.Reset();
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	TArray<kspcore_part_window_item> Items;
	Items.SetNumZeroed(int32(kspcore_part_window(Handle, PartId, nullptr, 0)));
	// the strings live until the next call: this one writes them all
	const int32 Count = Items.IsEmpty() ? 0 : FMath::Min(Items.Num(), int32(kspcore_part_window(Handle, PartId, Items.GetData(), Items.Num())));
	for (int32 I = 0; I < Count; ++I)
	{
		const kspcore_part_window_item& Item = Items[I];
		// UI_Grid is the inventory's own panel (ModuleInventoryPart.cs:14-16, UIPartActionInventory), which the shell does not have:
		// no row rather than a number
		if (FCStringAnsi::Strcmp(Item.control, "UI_Grid") == 0)
		{
			continue;
		}
		FKspPartWindowItem& D = Out.AddDefaulted_GetRef();
		D.Kind = Item.kind;
		D.ModuleIndex = Item.module_index;
		D.ModuleName = Utf8(Item.module_name);
		D.Name = Utf8(Item.name);
		D.GuiName = Utf8(Item.gui_name);
		D.GroupName = Utf8(Item.group_name);
		D.GroupTitle = Utf8(Item.group_title);
		D.bGroupCollapsed = (Item.flags & KSPCORE_PART_ITEM_GROUP_COLLAPSED) != 0;
		D.ValueText = Utf8(Item.value_text);
		D.Control = Utf8(Item.control);
	}
	// after the list: kspcore_part_field may rewrite the strings the list's items point to
	for (FKspPartWindowItem& D : Out)
	{
		if (D.Kind != KspPartItem::Field)
		{
			continue;
		}
		kspcore_part_field_control Control;
		FMemory::Memzero(Control);
		Control.struct_size = sizeof(Control);
		const FTCHARToUTF8 Name(*D.Name);
		if (kspcore_part_field(Handle, PartId, D.ModuleIndex, Name.Get(), &Control) == 1)
		{
			D.ControlKind = Control.kind;
			D.ControlValue = Control.value;
			D.ControlMin = Control.min_value;
			D.ControlMax = Control.max_value;
			D.ControlStep = Control.step;
		}
	}
}

void FKspSim::PressPartEvent(uint32 PartId, int32 ModuleIndex, const FString& EventName)
{
	if (!Handle)
	{
		return;
	}
	const FTCHARToUTF8 Name(*EventName);
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = KSPCORE_CMD_PART_EVENT;
	Command.i0 = int32(PartId);
	Command.i1 = ModuleIndex + 1;
	Command.text = Name.Get();
	FKspFpGuard Guard;
	kspcore_commands_submit(Handle, &Command, 1);
}

void FKspSim::ReadPartResources(uint32 PartId, TArray<FKspPartResourceRow>& Out) const
{
	Out.Reset();
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	TArray<kspcore_part_resource> Rows;
	Rows.SetNumZeroed(int32(kspcore_part_resources(Handle, PartId, nullptr, 0)));
	const int32 Count = Rows.IsEmpty() ? 0 : FMath::Min(Rows.Num(), int32(kspcore_part_resources(Handle, PartId, Rows.GetData(), Rows.Num())));
	for (int32 I = 0; I < Count; ++I)
	{
		FKspPartResourceRow& D = Out.AddDefaulted_GetRef();
		D.Name = Utf8(Rows[I].name);
		D.Title = Utf8(Rows[I].title);
		D.Label = Utf8(kspcore_part_resource_label(Rows[I].name));
		D.Amount = Rows[I].amount;
		D.MaxAmount = Rows[I].max_amount;
		D.bFlow = (Rows[I].flags & KSPCORE_PART_RESOURCE_FLOW_ON) != 0;
		D.bFlowButton = (Rows[I].flags & KSPCORE_PART_RESOURCE_FLOW_BUTTON) != 0;
	}
	// rows with transfer buttons exist only while two windows or more are open
	TArray<kspcore_resource_transfer> Moves;
	Moves.SetNumZeroed(int32(kspcore_resource_transfers(Handle, PartId, nullptr, 0)));
	const int32 MoveCount = Moves.IsEmpty() ? 0 : FMath::Min(Moves.Num(), int32(kspcore_resource_transfers(Handle, PartId, Moves.GetData(), Moves.Num())));
	for (int32 I = 0; I < MoveCount; ++I)
	{
		const FString Name = Utf8(Moves[I].name);
		if (FKspPartResourceRow* Row = Out.FindByPredicate([&Name](const FKspPartResourceRow& R) { return R.Name == Name; }))
		{
			Row->Transfer = Moves[I].state;
		}
	}
}

void FKspSim::SetPartWindows(TConstArrayView<uint32> PartIds)
{
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_part_windows(Handle, PartIds.GetData(), size_t(PartIds.Num()));
}

namespace
{
	void SubmitPartText(kspcore_sim* Handle, int32 Kind, uint32 PartId, int32 I1, const FString& Text)
	{
		if (!Handle)
		{
			return;
		}
		const FTCHARToUTF8 Utf8Text(*Text);
		kspcore_command Command;
		FMemory::Memzero(Command);
		Command.struct_size = sizeof(Command);
		Command.kind = Kind;
		Command.i0 = int32(PartId);
		Command.i1 = I1;
		Command.text = Utf8Text.Get();
		FKspFpGuard Guard;
		kspcore_commands_submit(Handle, &Command, 1);
	}
}

void FKspSim::TransferResource(uint32 PartId, const FString& ResourceName, int32 Direction)
{
	SubmitPartText(Handle, KSPCORE_CMD_RESOURCE_TRANSFER, PartId, Direction, ResourceName);
}

void FKspSim::StartCrewTransfer(uint32 PartId, const FString& Kerbal)
{
	SubmitPartText(Handle, KSPCORE_CMD_CREW_TRANSFER_START, PartId, 0, Kerbal);
}

void FKspSim::PickCrewTransfer(uint32 PartId)
{
	SubmitPartText(Handle, KSPCORE_CMD_CREW_TRANSFER_PICK, PartId, 0, FString());
}

void FKspSim::CancelCrewTransfer()
{
	SubmitPartText(Handle, KSPCORE_CMD_CREW_TRANSFER_CANCEL, 0, 0, FString());
}

bool FKspSim::ReadCrewTransfer(FKspCrewTransfer& Out) const
{
	Out = FKspCrewTransfer();
	if (!Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_crew_transfer State;
	FMemory::Memzero(State);
	State.struct_size = sizeof(State);
	if (kspcore_crew_transfer_state(Handle, &State) != 1)
	{
		return false;
	}
	Out.PartId = State.part_id;
	Out.CrewName = Utf8(State.crew_name);
	Out.Instruction = Utf8(State.instruction);
	Out.FreeParts.Append(State.free_parts, int32(State.free_count));
	Out.FullParts.Append(State.full_parts, int32(State.full_count));
	return true;
}

void FKspSim::SetPartResourceFlow(uint32 PartId, const FString& ResourceName, bool bOpen)
{
	if (!Handle)
	{
		return;
	}
	const FTCHARToUTF8 Name(*ResourceName);
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = KSPCORE_CMD_PART_RESOURCE_FLOW;
	Command.i0 = int32(PartId);
	Command.i1 = bOpen ? 1 : 0;
	Command.text = Name.Get();
	FKspFpGuard Guard;
	kspcore_commands_submit(Handle, &Command, 1);
}

FString FKspSim::PartTitle(uint32 PartId) const
{
	if (!Handle)
	{
		return FString();
	}
	FKspFpGuard Guard;
	return Utf8(kspcore_part_title(Handle, PartId));
}

void FKspSim::SetPartColor(uint32 PartId, int32 ModuleIndex, const FLinearColor& Color)
{
	if (!Handle)
	{
		return;
	}
	const FString Text = FString::Printf(TEXT("%.6f,%.6f,%.6f"), Color.R, Color.G, Color.B);
	const FTCHARToUTF8 Utf8(*Text);
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = KSPCORE_CMD_PART_COLOR;
	Command.i0 = int32(PartId);
	Command.i1 = ModuleIndex;
	Command.text = Utf8.Get();
	FKspFpGuard Guard;
	kspcore_commands_submit(Handle, &Command, 1);
}

void FKspSim::SetPartField(uint32 PartId, int32 ModuleIndex, const FString& Name, double Value)
{
	if (!Handle)
	{
		return;
	}
	const FTCHARToUTF8 Utf8Name(*Name);
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = KSPCORE_CMD_PART_FIELD;
	Command.i0 = int32(PartId);
	Command.i1 = ModuleIndex;
	Command.d0 = Value;
	Command.text = Utf8Name.Get();
	FKspFpGuard Guard;
	kspcore_commands_submit(Handle, &Command, 1);
}

bool FKspSim::StartMission(const FString& Folder, int32 Type, int32 Flags)
{
	if (!Handle)
	{
		return false;
	}
	// the kerbal name tables a mission's start draws from (ActionCreateKerbal.cs:14 without a name): core has them from the extraction's
	// career values, which it keeps in its game host; a sim with no game yet gets one at the main menu
	FString Values, Refused;
	const FString File = FPaths::Combine(FKspGame::GetConfig().ExtractionRoot, TEXT("career"), TEXT("career_prefab.cfg"));
	if (!FKspGame::GetConfig().ExtractionRoot.IsEmpty() && FFileHelper::LoadFileToString(Values, *File) &&
		!FKspCareer::SetPrefabData(*this, Values, Refused) && !(FKspCareer::EnsureMainMenu(*this) && FKspCareer::SetPrefabData(*this, Values, Refused)))
	{
		UE_LOG(LogTemp, Warning, TEXT("the kerbal names are not handed to core: %s"), *Refused);
	}
	const FTCHARToUTF8 Name(*Folder);
	FKspFpGuard Guard;
	return kspcore_mission_start(Handle, Name.Get(), Type, Flags) == 1;
}

void FKspSim::SetMissionExpansionInstalled(bool bInstalled)
{
	if (Handle)
	{
		kspcore_mission_set_expansion_installed(Handle, bInstalled ? 1 : 0);
	}
}

bool FKspSim::CloseMissionDialog()
{
	if (!Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	return kspcore_mission_close_dialog(Handle) == 1;
}

bool FKspSim::SetBodyOrbitRatios(const FString& BodyName, float Lower, float Upper)
{
	const kspcore_snapshot_view* Snapshot = Handle ? kspcore_snapshot(Handle) : nullptr;
	for (uint32 I = 0; Snapshot && I < Snapshot->body_count; ++I)
	{
		const kspcore_body_state& Body = Element(Snapshot->bodies, I);
		if (Utf8(Body.name) == BodyName)
		{
			FKspFpGuard Guard;
			kspcore_view_set_body_orbit_ratios(Body.id, Lower, Upper);
			return true;
		}
	}
	return false;
}
