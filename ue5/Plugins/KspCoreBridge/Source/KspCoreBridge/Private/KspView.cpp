#include "KspSim.h"

#include "KspCoreBridge.h"
#include "KspView.h"

#include "kspcore/kspcore_view.h"

static_assert(KspMarker::Count == KSPCORE_MARKER_COUNT && KspMarker::Prograde == KSPCORE_MARKER_PROGRADE &&
	KspMarker::Retrograde == KSPCORE_MARKER_RETROGRADE && KspMarker::Normal == KSPCORE_MARKER_NORMAL &&
	KspMarker::AntiNormal == KSPCORE_MARKER_ANTINORMAL && KspMarker::RadialIn == KSPCORE_MARKER_RADIAL_IN &&
	KspMarker::RadialOut == KSPCORE_MARKER_RADIAL_OUT && KspMarker::Target == KSPCORE_MARKER_TARGET &&
	KspMarker::AntiTarget == KSPCORE_MARKER_ANTITARGET, "KspMarker mirrors KSPCORE_MARKER_*");
static_assert(KspCommand::CycleSpeedMode == KSPCORE_CMD_CYCLE_SPEED_MODE && KspCommand::AltimeterMode == KSPCORE_CMD_ALTIMETER_MODE &&
	KspCommand::ResourceMode == KSPCORE_CMD_RESOURCE_MODE, "KspCommand mirrors KSPCORE_CMD_* of the view domain");

namespace
{
	FString Utf8(const char* Text) { return Text ? FString(UTF8_TO_TCHAR(Text)) : FString(); }
	FVector3f Vec(const float* V) { return FVector3f(V[0], V[1], V[2]); }
	FQuat4f Quat(const float* Q) { return FQuat4f(Q[0], Q[1], Q[2], Q[3]); }

	// struct_size rule: the elements of an array are as large as the producer's version of them
	template <typename T>
	const T& Element(const T* Array, uint32 Index)
	{
		return *reinterpret_cast<const T*>(reinterpret_cast<const uint8*>(Array) + size_t(Index) * Array->struct_size);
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
		for (uint32 I = 0; I < S->stage_count; ++I)
		{
			const kspcore_staging_stage& Stage = Element(S->stages, I);
			FKspStagingStage& Dst = Out.Staging.Stages.AddDefaulted_GetRef();
			Dst.InverseStage = Stage.inverse_stage;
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
}
