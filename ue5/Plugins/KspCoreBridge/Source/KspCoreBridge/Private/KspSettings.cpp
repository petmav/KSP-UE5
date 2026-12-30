#include "KspSettings.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_audio.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_settings_screen.h"

static_assert(KspRow::Toggle == KSPCORE_ROW_TOGGLE && KspRow::FloatSlider == KSPCORE_ROW_FLOAT_SLIDER && KspRow::ChoiceButtons == KSPCORE_ROW_CHOICE_BUTTONS &&
	KspRow::Label == KSPCORE_ROW_LABEL && KspRow::KeyBinding == KSPCORE_ROW_KEY_BINDING && KspRow::AxisBinding == KSPCORE_ROW_AXIS_BINDING &&
	KspRow::Button == KSPCORE_ROW_BUTTON);

namespace
{
	FString Utf(const char* Text)
	{
		return Text ? FString(UTF8_TO_TCHAR(Text)) : FString();
	}

	template <class T>
	T Sized()
	{
		T Value;
		FMemory::Memzero(Value);
		Value.struct_size = sizeof(T);
		return Value;
	}
}

bool FKspSettings::UseFile(const FString& Path)
{
	FKspFpGuard Guard;
	return kspcore_settings_use_file(TCHAR_TO_UTF8(*Path)) == 1;
}

void FKspSettings::ReapplyVolumes(FKspSim& Sim)
{
	FKspFpGuard Guard;
	kspcore_audio_volumes Volumes = Sized<kspcore_audio_volumes>();
	// without a loaded audio map core has no listener to set
	if (Sim.Handle && kspcore_audio_view_get(Sim.Handle) && kspcore_audio_volumes_get(Sim.Handle, &Volumes) == 1)
	{
		kspcore_audio_volumes_set(Sim.Handle, &Volumes);
	}
}

bool FKspSettings::KeyCodes(const TCHAR* Name, TArray<int32, TInlineAllocator<2>>& Out)
{
	FKspFpGuard Guard;
	Out.Reset();
	int32_t Primary = 0, Secondary = 0;
	if (!FKspGame::IsInitialised() || kspcore_settings_key_codes(TCHAR_TO_UTF8(Name), &Primary, &Secondary) != 1)
	{
		return false;
	}
	for (const int32_t Code : { Primary, Secondary })
	{
		if (Code != 0)
		{
			Out.Add(Code);
		}
	}
	return true;
}

bool FKspSettings::Open(FKspSim& Sim, const FKspSettingsParams& Params)
{
	FKspFpGuard Guard;
	TArray<int32_t> Resolutions;
	for (const FIntPoint& R : Params.Resolutions)
	{
		Resolutions.Add(R.X);
		Resolutions.Add(R.Y);
	}
	const FTCHARToUTF8 Path(*Params.SettingsFile);
	kspcore_settings_screen_params P = Sized<kspcore_settings_screen_params>();
	P.kind = Params.bMini ? KSPCORE_SETTINGS_SCREEN_MINI : KSPCORE_SETTINGS_SCREEN_MAIN;
	P.settings_cfg_path = Path.Get();
	P.resolutions = Resolutions.GetData();
	P.resolution_count = uint32_t(Params.Resolutions.Num());
	P.screen_width = Params.Screen.X;
	P.screen_height = Params.Screen.Y;
	P.in_flight = Params.bInFlight ? 1 : 0;
	return Sim.Handle && kspcore_settings_screen_open(Sim.Handle, &P) == 1;
}

void FKspSettings::Close(FKspSim& Sim)
{
	FKspFpGuard Guard;
	if (Sim.Handle)
	{
		kspcore_settings_screen_close(Sim.Handle);
	}
}

bool FKspSettings::IsClosed(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return !Sim.Handle || kspcore_settings_screen_closed(Sim.Handle) != 0;
}

void FKspSettings::Pages(FKspSim& Sim, TArray<FKspSettingsPage>& Out)
{
	FKspFpGuard Guard;
	Out.Reset();
	const uint32 Count = Sim.Handle ? kspcore_settings_screen_page_count(Sim.Handle) : 0;
	for (uint32 I = 0; I < Count; ++I)
	{
		kspcore_settings_page In = Sized<kspcore_settings_page>();
		if (kspcore_settings_screen_page_get(Sim.Handle, I, &In) != 1)
		{
			continue;
		}
		Out.Add({ In.tab, In.sub_tab, Utf(In.tab_title), Utf(In.sub_tab_title), Utf(In.window), In.columns, In.section_count, In.row_count });
	}
}

bool FKspSettings::ShowPage(FKspSim& Sim, int32 Page)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_settings_screen_page_show(Sim.Handle, uint32(Page)) == 1;
}

void FKspSettings::Sections(FKspSim& Sim, int32 Page, TArray<FKspSettingsSection>& Out)
{
	FKspFpGuard Guard;
	Out.Reset();
	kspcore_settings_section In = Sized<kspcore_settings_section>();
	for (uint32 I = 0; Sim.Handle && kspcore_settings_screen_section_get(Sim.Handle, uint32(Page), I, &In) == 1; ++I)
	{
		Out.Add({ Utf(In.title), In.column });
		kspcore_settings_page P = Sized<kspcore_settings_page>();
		if (kspcore_settings_screen_page_get(Sim.Handle, uint32(Page), &P) != 1 || I + 1 >= uint32(P.section_count))
		{
			break;
		}
	}
}

void FKspSettings::PageRows(FKspSim& Sim, int32 Page, TArray<FKspSettingsRow>& Out)
{
	FKspFpGuard Guard;
	Out.Reset();
	kspcore_settings_page P = Sized<kspcore_settings_page>();
	if (!Sim.Handle || kspcore_settings_screen_page_get(Sim.Handle, uint32(Page), &P) != 1)
	{
		return;
	}
	for (int32 I = 0; I < P.row_count; ++I)
	{
		const int32 Row = kspcore_settings_screen_page_row(Sim.Handle, uint32(Page), uint32(I));
		kspcore_settings_row In = Sized<kspcore_settings_row>();
		if (Row < 0 || kspcore_settings_screen_row_get(Sim.Handle, uint32(Row), &In) != 1)
		{
			continue;
		}
		FKspSettingsRow& R = Out.AddDefaulted_GetRef();
		R.Index = Row;
		R.Kind = In.kind;
		R.Section = In.section;
		R.Column = In.column;
		R.Title = Utf(In.title);
		R.Setting = Utf(In.setting);
		R.ValueText = Utf(In.value_text);
		R.SecondText = Utf(In.second_text);
		R.Value = In.value;
		R.Min = In.min;
		R.Max = In.max;
		R.Step = In.step;
		R.Choices = In.choice_count;
		R.bEnabled = In.enabled != 0;
		R.bHighlighted = In.highlighted != 0;
		for (int32 V = 0; V < 2; ++V)
		{
			R.bInverted[V] = In.inverted[V] != 0;
			R.Sensitivity[V] = In.sensitivity[V];
			R.Deadzone[V] = In.deadzone[V];
			R.SensitivityText[V] = Utf(In.sensitivity_text[V]);
			R.DeadzoneText[V] = Utf(In.deadzone_text[V]);
		}
		R.Color = Utf(In.color);
		R.FontSize = In.font_size;
	}
}

// each of these answers false when the screen does not take the action (greyed out, a dialog is open)
#define KSP_SETTINGS_CALL(Call) \
	FKspFpGuard Guard; \
	return Sim.Handle && (Call) == 1;

bool FKspSettings::SetValue(FKspSim& Sim, int32 Row, double Value) { KSP_SETTINGS_CALL(kspcore_settings_screen_set_value(Sim.Handle, uint32(Row), Value)) }
bool FKspSettings::Press(FKspSim& Sim, int32 Row, int32 Direction) { KSP_SETTINGS_CALL(kspcore_settings_screen_press(Sim.Handle, uint32(Row), Direction)) }
bool FKspSettings::AxisInvert(FKspSim& Sim, int32 Row, int32 Variant, bool bInverted)
{
	KSP_SETTINGS_CALL(kspcore_settings_screen_axis_invert(Sim.Handle, uint32(Row), Variant, bInverted ? 1 : 0))
}
bool FKspSettings::AxisSensitivity(FKspSim& Sim, int32 Row, int32 Variant, float Position)
{
	KSP_SETTINGS_CALL(kspcore_settings_screen_axis_sensitivity(Sim.Handle, uint32(Row), Variant, Position))
}
bool FKspSettings::AxisDeadzone(FKspSim& Sim, int32 Row, int32 Variant, float Position)
{
	KSP_SETTINGS_CALL(kspcore_settings_screen_axis_deadzone(Sim.Handle, uint32(Row), Variant, Position))
}
bool FKspSettings::BindBegin(FKspSim& Sim, int32 Row, int32 Variant) { KSP_SETTINGS_CALL(kspcore_settings_screen_bind_begin(Sim.Handle, uint32(Row), Variant)) }
bool FKspSettings::BindMode(FKspSim& Sim, int32 ModeBit) { KSP_SETTINGS_CALL(kspcore_settings_screen_bind_mode(Sim.Handle, ModeBit)) }
bool FKspSettings::BindClear(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_bind_clear(Sim.Handle)) }
bool FKspSettings::BindAccept(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_bind_accept(Sim.Handle)) }
bool FKspSettings::BindCancel(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_bind_cancel(Sim.Handle)) }
bool FKspSettings::PopupAnswer(FKspSim& Sim, bool bYes) { KSP_SETTINGS_CALL(kspcore_settings_screen_popup_answer(Sim.Handle, bYes ? 1 : 0)) }
bool FKspSettings::Apply(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_apply(Sim.Handle)) }
bool FKspSettings::Accept(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_accept(Sim.Handle)) }
bool FKspSettings::Revert(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_revert(Sim.Handle)) }
bool FKspSettings::Cancel(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_cancel(Sim.Handle)) }
bool FKspSettings::Reset(FKspSim& Sim) { KSP_SETTINGS_CALL(kspcore_settings_screen_reset(Sim.Handle)) }
#undef KSP_SETTINGS_CALL

FKspSettingsBinding FKspSettings::Binding(FKspSim& Sim)
{
	FKspFpGuard Guard;
	FKspSettingsBinding Out;
	kspcore_settings_binding In = Sized<kspcore_settings_binding>();
	if (Sim.Handle && kspcore_settings_screen_bind_get(Sim.Handle, &In) == 1)
	{
		Out.bActive = In.active != 0;
		Out.bAxis = In.axis_type != 0;
		Out.bSecondary = In.secondary != 0;
		Out.bModes = In.modes_shown != 0;
		Out.Mode = In.mode;
		Out.Title = Utf(In.title);
		Out.Description = Utf(In.description);
		Out.Current = Utf(In.current);
	}
	return Out;
}

bool FKspSettings::BindUpdate(FKspSim& Sim, const FKspInputFrame& Input)
{
	FKspFpGuard Guard;
	kspcore_input_frame In = Sized<kspcore_input_frame>();
	In.keys_down = Input.KeysDown.GetData();
	In.keys_down_count = uint32(Input.KeysDown.Num());
	In.keys_held = Input.KeysHeld.GetData();
	In.keys_held_count = uint32(Input.KeysHeld.Num());
	return Sim.Handle && kspcore_settings_screen_bind_update(Sim.Handle, &In) == 1;
}

int32 FKspSettings::Popup(FKspSim& Sim, FString& OutText)
{
	FKspFpGuard Guard;
	const char* Text = nullptr;
	const int32 Kind = Sim.Handle && !IsClosed(Sim) ? kspcore_settings_screen_popup(Sim.Handle, &Text) : 0;
	OutText = Utf(Text);
	return Kind;
}

void FKspSettings::Changes(FKspSim& Sim, TArray<FKspSettingsChange>& Out)
{
	FKspFpGuard Guard;
	Out.Reset();
	const uint32 Count = Sim.Handle ? kspcore_settings_screen_change_count(Sim.Handle) : 0;
	for (uint32 I = 0; I < Count; ++I)
	{
		kspcore_settings_change In = Sized<kspcore_settings_change>();
		if (kspcore_settings_screen_change_get(Sim.Handle, I, &In) == 1)
		{
			Out.Add({ Utf(In.name), Utf(In.value), In.engine != 0 });
		}
	}
}
