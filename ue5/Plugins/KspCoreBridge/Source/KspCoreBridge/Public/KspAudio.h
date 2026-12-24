#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/** KSPCORE_AUDIO_SOURCE_* and KSPCORE_AUDIO_FACILITY_* (kspcore_audio.h). */
namespace KspAudioSource
{
	inline constexpr int32 Music1 = 0;
	inline constexpr int32 Music2 = 1;
	inline constexpr int32 Editor = 2;
	inline constexpr int32 FlightHigh = 3;
	inline constexpr int32 FlightLow = 4;
	inline constexpr int32 Airspeed = 5;
	inline constexpr int32 GForce = 6;
	inline constexpr int32 Alarm = 7;
	inline constexpr int32 Count = 8;
}

/** kspcore_audio_source. */
struct FKspAudioSourceState
{
	/** "" = none. */
	FString Clip;
	/** The alarm source: the file to read. */
	FString File;
	bool bPlaying = false, bPaused = false, bLoop = false;
	float Volume = 0.0f, Pitch = 1.0f;
	/** Seconds into the clip. */
	double Position = 0.0;
	/** Play() calls that started the clip. */
	uint32 Plays = 0;
};

/** kspcore_audio_one_shot. */
struct FKspAudioShot
{
	FString Cue, Clip;
	float Volume = 1.0f, Pitch = 1.0f;
};

/** kspcore_audio_view. */
struct FKspAudioFrame
{
	FKspAudioSourceState Sources[KspAudioSource::Count];
	TArray<FKspAudioShot> Shots;
	float ListenerVolume = 1.0f;
	bool bMuted = false;
	bool bAlarmPlaying = false;
};

/** The audio domain of core's C ABI (kspcore_audio.h, WP-49b). */
struct KSPCOREBRIDGE_API FKspAudio
{
	/** kspcore_audio_load; OutError on failure. */
	static bool Load(FKspSim& Sim, const FString& MapPath, FString& OutError);
	static bool IsLoaded(FKspSim& Sim);
	/** kspcore_audio_update and kspcore_audio_view_get. Scene -1: the core's own; EditorFacility 1 VAB, 2 SPH, 0 outside the editor. False without a loaded map. */
	static bool Update(FKspSim& Sim, float UnscaledDeltaTime, int32 Scene, int32 EditorFacility, FKspAudioFrame& Out);
	static bool Cue(FKspSim& Sim, const FString& Name);
	/** KSPCORE_AUDIO_FACILITY_* (-1 closes): the space center's building screens. */
	static bool Facility(FKspSim& Sim, int32 Theme);
};
