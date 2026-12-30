#include "KspPanels.h"

#include "KspCoreBridge.h"
#include "KspSim.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_interior.h"
#include "kspcore/kspcore_panels.h"

static_assert(KspPanelCmd::KbResourceTab == KSPCORE_CMD_KB_RESOURCE_TAB && KspPanelCmd::KbResourceSort == KSPCORE_CMD_KB_RESOURCE_SORT &&
	KspPanelCmd::ActionSetSelect == KSPCORE_CMD_ACTION_SET_SELECT && KspPanelCmd::ActionSetStep == KSPCORE_CMD_ACTION_SET_STEP &&
	KspPanelCmd::ActionEditor == KSPCORE_CMD_ACTION_EDITOR && KspPanelCmd::TemperatureGauges == KSPCORE_CMD_TEMPERATURE_GAUGES &&
	KspPanelCmd::TemperatureOverlay == KSPCORE_CMD_TEMPERATURE_OVERLAY && KspPanelCmd::PortraitScroll == KSPCORE_CMD_PORTRAIT_SCROLL &&
	KspPanelCmd::PortraitSlots == KSPCORE_CMD_PORTRAIT_SLOTS && KspPanelCmd::TimeWarpButton == KSPCORE_CMD_TIME_WARP_BUTTON &&
	KspPanelCmd::ClockMode == KSPCORE_CMD_CLOCK_MODE, "KspPanelCmd mirrors KSPCORE_CMD_*");
static_assert(KspKbRow::Name == KSPCORE_KB_ROW_NAME && KspKbRow::Section == KSPCORE_KB_ROW_SECTION && KspKbRow::Pair == KSPCORE_KB_ROW_PAIR &&
	KspKbRow::Text == KSPCORE_KB_ROW_TEXT && KspKbRow::Box == KSPCORE_KB_ROW_BOX && KspKbRow::Flag == KSPCORE_KB_ROW_FLAG &&
	KspKbRow::Crew == KSPCORE_KB_ROW_CREW && KspKbRow::Signal == KSPCORE_KB_ROW_SIGNAL && KspKbRow::Resource == KSPCORE_KB_ROW_RESOURCE, "KspKbRow");
static_assert(KspKbApp::PlanetInfo == KSPCORE_KB_APP_PLANET_INFO && KspKbApp::PlanetResources == KSPCORE_KB_APP_PLANET_RESOURCES &&
	KspKbApp::VesselInfo == KSPCORE_KB_APP_VESSEL_INFO && KspKbApp::UnownedInfo == KSPCORE_KB_APP_UNOWNED_INFO, "KspKbApp");
static_assert(KspKerbalState::Dead == KSPCORE_KERBAL_DEAD && KspKerbalState::NoSignal == KSPCORE_KERBAL_NO_SIGNAL && KspKerbalState::Alive == KSPCORE_KERBAL_ALIVE, "KspKerbalState");

namespace
{
	FString Utf8(const char* In)
	{
		return In ? FString(UTF8_TO_TCHAR(In)) : FString();
	}

	template <typename T>
	void Start(T& Out)
	{
		FMemory::Memzero(Out);
		Out.struct_size = sizeof(T);
	}

	/** Core's rows say their own size (struct_size): the step from one to the next. */
	template <typename T>
	const T& At(const T* Items, size_t Index)
	{
		return *reinterpret_cast<const T*>(reinterpret_cast<const uint8*>(Items) + Index * Items->struct_size);
	}
}

bool FKspPanels::Apps(const FKspSim& Sim, TArray<FKspKbApp>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_kb_view View;
	Start(View);
	if (kspcore_kb(Sim.Handle, &View) != 1 || !View.shown)
	{
		return false;
	}
	for (uint32 I = 0; I < View.app_count; ++I)
	{
		const kspcore_kb_app& A = At(View.apps, I);
		Out.Add({ A.id, Utf8(A.name), Utf8(A.title) });
	}
	return true;
}

void FKspPanels::Panel(const FKspSim& Sim, int32 AppId, TArray<FKspKbRowData>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_kb_row* Rows = nullptr;
	const size_t Count = kspcore_kb_panel(Sim.Handle, AppId, &Rows);
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_kb_row& R = At(Rows, I);
		Out.Add({ R.kind, Utf8(R.label), Utf8(R.value), Utf8(R.extra), Utf8(R.icon), R.number, R.share });
	}
}

bool FKspPanels::Portraits(const FKspSim& Sim, FKspPortraitView& Out)
{
	Out = FKspPortraitView();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_portrait_view V;
	Start(V);
	if (kspcore_portraits(Sim.Handle, &V) != 1)
	{
		return false;
	}
	Out.Mode = V.mode;
	Out.Capacity = V.capacity;
	Out.MaxCapacity = V.max_capacity;
	Out.First = V.first;
	Out.bArrows = V.arrows_shown != 0;
	Out.bLeft = V.left_enabled != 0;
	Out.bRight = V.right_enabled != 0;
	Out.bAdd = V.add_shown != 0;
	Out.bRemove = V.remove_shown != 0;
	Out.bAddIdle = V.add_shown_idle != 0;
	Out.bRemoveIdle = V.remove_shown_idle != 0;
	Out.bAddEnabled = V.add_enabled != 0;
	Out.bRemoveEnabled = V.remove_enabled != 0;
	for (uint32 I = 0; I < V.portrait_count; ++I)
	{
		const kspcore_portrait& P = At(V.portraits, I);
		FKspPortrait& D = Out.Portraits.AddDefaulted_GetRef();
		D.PartId = P.part_id;
		D.Name = Utf8(P.name);
		D.Role = Utf8(P.role);
		D.Level = P.level;
		D.State = P.state;
		D.bVisible = P.visible != 0;
		D.bButtons = P.buttons_shown != 0;
		D.bIvaEnabled = P.iva_enabled != 0;
		D.bEvaEnabled = P.eva_enabled != 0;
		D.bGee = P.gee_shown != 0;
		D.GeeFill = P.gee_fill;
		D.IvaTooltip = Utf8(P.iva_tooltip);
		D.EvaTooltip = Utf8(P.eva_tooltip);
		D.GeeTooltip = Utf8(P.gee_tooltip);
	}
	return true;
}

bool FKspPanels::Time(const FKspSim& Sim, FKspTimeReadout& Out)
{
	Out = FKspTimeReadout();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_time_view V;
	Start(V);
	if (kspcore_time_readout(Sim.Handle, &V) != 1)
	{
		return false;
	}
	Out.bValid = true;
	Out.Mode = V.mode;
	Out.RateIndex = V.rate_index;
	Out.Rate = V.rate;
	Out.bHigh = V.high_shown != 0;
	Out.MaxRailsIndex = V.max_rails_index;
	for (int32 I = 0; I < 8; ++I)
	{
		Out.Tooltips[I] = Utf8(V.tooltips[I]);
	}
	Out.ClockMode = V.met_mode;
	Out.ClockText = Utf8(V.clock_text);
	Out.ClockButton = Utf8(V.clock_button_text);
	Out.ClockColour = V.clock_color;
	Out.DateText = Utf8(V.date_text);
	return true;
}

bool FKspPanels::Actions(const FKspSim& Sim, FKspActionLauncher& Out)
{
	Out = FKspActionLauncher();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_action_app V;
	Start(V);
	if (kspcore_action_groups_app(Sim.Handle, &V) != 1)
	{
		return false;
	}
	Out.bValid = true;
	Out.bAvailable = V.available != 0;
	Out.Override = V.group_override;
	Out.OverrideText = Utf8(V.override_text);
	for (int32 I = 0; I < FMath::Min(V.button_count, 5); ++I)
	{
		Out.Buttons.Add(Utf8(V.buttons[I]));
	}
	Out.EditText = Utf8(V.edit_text);
	Out.bEditShown = V.edit_shown != 0;
	Out.bEditorOpen = V.editor_open != 0;
	return true;
}

bool FKspPanels::Temperature(const FKspSim& Sim, FKspTemperatureView& Out)
{
	Out = FKspTemperatureView();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_temperature_view V;
	Start(V);
	if (kspcore_temperature(Sim.Handle, &V) != 1)
	{
		return false;
	}
	Out.bActive = V.active != 0;
	Out.Mode = V.mode;
	Out.bOverlay = V.overlay != 0;
	for (uint32 I = 0; I < V.gauge_count; ++I)
	{
		const kspcore_temperature_gauge& G = At(V.gauges, I);
		Out.Gauges.Add({ G.part_id, G.gauge_shown != 0, G.highlight != 0, G.value,
			FLinearColor(G.color[0], G.color[1], G.color[2], G.color[3]),
			FLinearColor(G.highlight_color[0], G.highlight_color[1], G.highlight_color[2], G.highlight_color[3]) });
	}
	return true;
}

void FKspPanels::IvaCamera(FKspSim& Sim, const FString& Kerbal)
{
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const FTCHARToUTF8 Name(*Kerbal);
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = KSPCORE_CMD_IVA_CAMERA;
	Command.text = Name.Get();
	kspcore_commands_submit(Sim.Handle, &Command, 1);
}
