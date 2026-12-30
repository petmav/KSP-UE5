#pragma once

#include "CoreMinimal.h"

/**
 * GameSettings.ApplySettings' engine side (GameSettings.cs:2008-2023) in Unreal (WP-UE-50). Core reports which of its settings are the
 * engine's (kspcore_settings_change.engine); each is carried out here where Unreal has a counterpart:
 *
 *   SCREEN_RESOLUTION_WIDTH / _HEIGHT, FULLSCREEN  r.SetRes
 *   SYNC_VBL                r.VSync and rhi.SyncInterval          FRAMERATE_LIMIT  t.MaxFPS (-1: none)
 *   TEXTURE_QUALITY         r.MipMapLODBias (Unity drops the top mips)
 *   SHADOWS_QUALITY         r.Shadow.CSM.MaxCascades              ANTI_ALIASING    r.AntiAliasingMethod (off, FXAA, TAA, TSR)
 *   UI_SCALE                the application scale of Slate        SIMULATE_IN_BACKGROUND  held frames without focus
 *   MASTER_VOLUME           core's audio listener (FKspSettings::ReapplyVolumes)
 *
 * Without a counterpart: QUALITY_PRESET (Unity's quality levels), LIGHT_QUALITY (a deferred renderer has no per-pixel light count),
 * PHYSICS_FRAME_DT_LIMIT, UI_SCALE_APPS, HIGHLIGHT_FX and TERRAIN (core's own).
 */
struct KSPSHELL_API FKspEngineSettings
{
	/** What was asked of the engine last; a test reads it. Window and Slate values are only recorded, not applied, under automation. */
	FIntPoint Resolution = FIntPoint::ZeroValue;
	bool bFullscreen = false;
	float UiScale = 1.0f;
	bool bSimulateInBackground = true;
	/** The names carried out by the last call, and those without a counterpart. */
	TArray<FString> Applied, Unsupported;

	/** One change by its GameSettings name; the value is read from the loaded settings. */
	void Apply(const FString& Name);
	/** Everything at once (a session's start). Without bWindow the window is left as the command line made it. */
	void ApplyAll(bool bWindow);

private:
	void ApplyWindow();
	bool bWindowPending = false;
};
