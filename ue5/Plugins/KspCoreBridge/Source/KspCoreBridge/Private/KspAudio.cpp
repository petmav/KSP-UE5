#include "KspAudio.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_audio.h"

static_assert(KspAudioSource::Count == KSPCORE_AUDIO_SOURCES && KspAudioSource::Music1 == KSPCORE_AUDIO_SOURCE_MUSIC1 &&
	KspAudioSource::Music2 == KSPCORE_AUDIO_SOURCE_MUSIC2 && KspAudioSource::Editor == KSPCORE_AUDIO_SOURCE_EDITOR &&
	KspAudioSource::FlightHigh == KSPCORE_AUDIO_SOURCE_FLIGHT_HIGH && KspAudioSource::FlightLow == KSPCORE_AUDIO_SOURCE_FLIGHT_LOW &&
	KspAudioSource::Airspeed == KSPCORE_AUDIO_SOURCE_AIRSPEED && KspAudioSource::GForce == KSPCORE_AUDIO_SOURCE_GFORCE &&
	KspAudioSource::Alarm == KSPCORE_AUDIO_SOURCE_ALARM);

bool FKspAudio::Load(FKspSim& Sim, const FString& MapPath, FString& OutError)
{
	FKspFpGuard Guard;
	if (Sim.Handle && kspcore_audio_load(Sim.Handle, TCHAR_TO_UTF8(*MapPath)) == 1)
	{
		return true;
	}
	OutError = Sim.Handle ? FString(UTF8_TO_TCHAR(kspcore_last_error())) : FString(TEXT("no sim"));
	return false;
}

bool FKspAudio::IsLoaded(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_audio_view_get(Sim.Handle) != nullptr;
}

bool FKspAudio::Update(FKspSim& Sim, float UnscaledDeltaTime, int32 Scene, int32 EditorFacility, FKspAudioFrame& Out)
{
	FKspFpGuard Guard;
	kspcore_audio_frame Frame;
	FMemory::Memzero(Frame);
	Frame.struct_size = sizeof(Frame);
	Frame.unscaled_delta_time = UnscaledDeltaTime;
	Frame.scene = Scene;
	Frame.editor_facility = EditorFacility;
	if (!Sim.Handle || kspcore_audio_update(Sim.Handle, &Frame) != 1)
	{
		return false;
	}
	const kspcore_audio_view* View = kspcore_audio_view_get(Sim.Handle);
	if (!View)
	{
		return false;
	}
	for (int32 I = 0; I < KspAudioSource::Count; ++I)
	{
		const kspcore_audio_source& In = View->sources[I];
		FKspAudioSourceState& State = Out.Sources[I];
		State.Clip = UTF8_TO_TCHAR(In.clip);
		State.File = UTF8_TO_TCHAR(In.file);
		State.bPlaying = In.playing != 0;
		State.bPaused = In.paused != 0;
		State.bLoop = In.loop != 0;
		State.Volume = In.volume;
		State.Pitch = In.pitch;
		State.Position = In.position;
		State.Plays = In.plays;
	}
	Out.Shots.Reset();
	for (uint32 I = 0; I < View->one_shot_count; ++I)
	{
		const kspcore_audio_one_shot& Shot = View->one_shots[I];
		Out.Shots.Add({ UTF8_TO_TCHAR(Shot.cue), UTF8_TO_TCHAR(Shot.clip), Shot.volume, Shot.pitch });
	}
	Out.ListenerVolume = View->listener_volume;
	Out.bMuted = View->muted != 0;
	Out.bAlarmPlaying = View->alarm_playing != 0;
	return true;
}

bool FKspAudio::Cue(FKspSim& Sim, const FString& Name)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_audio_view_get(Sim.Handle) && kspcore_audio_cue(Sim.Handle, TCHAR_TO_UTF8(*Name)) == 1;
}

bool FKspAudio::Facility(FKspSim& Sim, int32 Theme)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_audio_view_get(Sim.Handle) && kspcore_audio_facility(Sim.Handle, Theme) == 1;
}
