#pragma once

#include "CoreMinimal.h"
#include "KspSettings.h"
#include "KspSettingsWidget.h"

class FKspHudAssets;
class UKspSimSubsystem;

/**
 * The settings screen while it is open (WP-UE-50): the main menu's SettingsScreen or the pause menu's MiniSettings. Core holds the
 * model (kspcore_settings_screen.h); this reads it into the widget's view, hands the player's clicks back, feeds the binding dialog the
 * frame's input instead of the game, and carries out the engine's part of what was applied (FKspEngineSettings).
 */
class KSPSHELL_API FKspSettingsMenu
{
public:
	FKspSettingsMenu(UKspSimSubsystem& InSim, TSharedRef<FKspHudAssets> InAssets);
	~FKspSettingsMenu();

	/** False with core's reason (FKspSim::LastError) when core does not open one. */
	bool Open(bool bInMini);
	/** Removes the screen without applying anything. */
	void Close();
	bool IsOpen() const { return Widget.IsValid(); }
	bool IsMini() const { return View.bMini; }
	bool IsBinding() const { return View.Binding.bActive; }
	TSharedPtr<SKspSettings> GetWidget() const { return Widget; }

	/** The frame's input, while the binding dialog listens to it: true, and the game does not get it. */
	bool Capture(const FKspInputFrame& Input);
	/** The screen closed itself (accept, cancel, reset) or the pause key was pressed. */
	void Tick();
	/** The buttons' Cancel. */
	void Cancel();

	/** Told once, after accept, cancel or reset closed the screen. */
	TFunction<void()> Closed;

private:
	void Act(const FKspSettingsAction& Action);
	void Refresh();
	/** What the last apply or reset changed, to the engine. */
	void CarryOut();

	UKspSimSubsystem& Sim;
	TSharedRef<FKspHudAssets> Assets;
	TSharedPtr<SKspSettings> Widget;
	TSharedPtr<SWidget> InViewport;
	FKspSettingsView View;
	/** An action is running: the screen is not torn down under it. */
	bool bActing = false;
};
