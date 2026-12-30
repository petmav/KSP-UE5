#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/** KSPCORE_ROW_* and the rest of kspcore_settings_screen.h. */
namespace KspRow
{
	inline constexpr int32 Toggle = 0, BitToggle = 1, PpfxToggle = 2, TrackIRToggle = 3, FloatSlider = 4, IntSlider = 5, ChoiceSlider = 6,
		ChoiceButtons = 7, AxisScale = 8, Label = 9, GroupTitle = 10, KeyBinding = 11, AxisBinding = 12, LayoutOs = 13, LayoutSelect = 14,
		LayoutApply = 15, Button = 16;
}

struct FKspSettingsPage
{
	int32 Tab = 0, SubTab = -1;
	FString TabTitle, SubTabTitle, Window;
	int32 Columns = 1, Sections = 0, Rows = 0;
};

struct FKspSettingsSection
{
	FString Title;
	int32 Column = 0;
};

struct FKspSettingsRow
{
	int32 Index = 0, Kind = 0, Section = 0, Column = 0;
	/** The GameSettings field behind the row, "" none. */
	FString Title, Setting, ValueText, SecondText;
	double Value = 0.0, Min = 0.0, Max = 0.0, Step = 0.0;
	int32 Choices = 0;
	bool bEnabled = false, bHighlighted = false;
	bool bInverted[2] = { false, false };
	float Sensitivity[2] = { 0.0f, 0.0f }, Deadzone[2] = { 0.0f, 0.0f };
	FString SensitivityText[2], DeadzoneText[2];
	/** Labels: "#RRGGBB" or "". */
	FString Color;
	int32 FontSize = 0;
};

struct FKspSettingsBinding
{
	bool bActive = false, bAxis = false, bSecondary = false, bModes = false;
	/** InputBindingModes: 1 staging, 2 docking translation, 4 docking rotation, -1 any. */
	int32 Mode = 0;
	FString Title, Description, Current;
};

struct FKspSettingsChange
{
	FString Name, Value;
	/** GameSettings.ApplySettings hands it to the engine. */
	bool bEngine = false;
};

struct FKspSettingsParams
{
	/** The pause menu's MiniSettings instead of the main menu's screen. */
	bool bMini = false;
	FString SettingsFile;
	TArray<FIntPoint> Resolutions;
	FIntPoint Screen = FIntPoint::ZeroValue;
	bool bInFlight = false;
};

/** The settings domain of core's C ABI (kspcore_settings_screen.h, WP-50b). One screen at a time per sim. */
struct KSPCOREBRIDGE_API FKspSettings
{
	/** The settings.cfg the shell owns: read when a game is up and at every game start, and where the screens write. */
	static bool UseFile(const FString& Path);
	/** AudioSystem.ApplyVolumes with the settings' own volumes: the listener and the music take what was applied. */
	static void ReapplyVolumes(FKspSim& Sim);
	/** The KeyCodes of a key binding by its GameSettings name, without "None"; false: no such binding or no game is up. */
	static bool KeyCodes(const TCHAR* Name, TArray<int32, TInlineAllocator<2>>& Out);

	static bool Open(FKspSim& Sim, const FKspSettingsParams& Params);
	static void Close(FKspSim& Sim);
	/** True when no screen is open, or accept, cancel or reset closed it. */
	static bool IsClosed(FKspSim& Sim);
	static void Pages(FKspSim& Sim, TArray<FKspSettingsPage>& Out);
	static bool ShowPage(FKspSim& Sim, int32 Page);
	static void Sections(FKspSim& Sim, int32 Page, TArray<FKspSettingsSection>& Out);
	static void PageRows(FKspSim& Sim, int32 Page, TArray<FKspSettingsRow>& Out);

	static bool SetValue(FKspSim& Sim, int32 Row, double Value);
	static bool Press(FKspSim& Sim, int32 Row, int32 Direction);
	static bool AxisInvert(FKspSim& Sim, int32 Row, int32 Variant, bool bInverted);
	static bool AxisSensitivity(FKspSim& Sim, int32 Row, int32 Variant, float Position);
	static bool AxisDeadzone(FKspSim& Sim, int32 Row, int32 Variant, float Position);

	static bool BindBegin(FKspSim& Sim, int32 Row, int32 Variant);
	static FKspSettingsBinding Binding(FKspSim& Sim);
	static bool BindMode(FKspSim& Sim, int32 ModeBit);
	/** One frame of the dialog; true when the assignment changed. */
	static bool BindUpdate(FKspSim& Sim, const FKspInputFrame& Input);
	static bool BindClear(FKspSim& Sim);
	static bool BindAccept(FKspSim& Sim);
	static bool BindCancel(FKspSim& Sim);
	/** KSPCORE_SETTINGS_POPUP_*; 0 none. */
	static int32 Popup(FKspSim& Sim, FString& OutText);
	static bool PopupAnswer(FKspSim& Sim, bool bYes);

	static bool Apply(FKspSim& Sim);
	static bool Accept(FKspSim& Sim);
	static bool Revert(FKspSim& Sim);
	static bool Cancel(FKspSim& Sim);
	static bool Reset(FKspSim& Sim);
	/** What the last apply, accept or reset changed. */
	static void Changes(FKspSim& Sim, TArray<FKspSettingsChange>& Out);
};
