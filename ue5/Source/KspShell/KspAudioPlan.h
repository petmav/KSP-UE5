#pragma once

#include "CoreMinimal.h"
#include "KspAudio.h"

/**
 * What the shell does with core's audio view (kspcore_audio.h), apart from doing it: which clip to start or stop between two frames, at
 * which volume and pitch, and which file a clip is. No world and no audio device.
 */
enum class EKspAudioOp : uint8
{
	/** Start the clip at Position (a source that plays is stopped first). */
	Start,
	Stop,
	/** Volume, pitch and pause of a source that plays. */
	Set
};

struct FKspAudioOp
{
	EKspAudioOp Kind = EKspAudioOp::Stop;
	int32 Source = 0;
	/** Start: the clip's name, and the file when core names one (the alarm). */
	FString Clip, File;
	bool bLoop = false;
	double Position = 0.0;
	float Volume = 0.0f, Pitch = 1.0f;
	bool bPaused = false;
};

struct FKspAudioPlan
{
	TArray<FKspAudioOp> Ops;
	TArray<FKspAudioShot> Shots;
	/** The master gain over everything heard, AudioListener.volume, 0 while muted. */
	float Gain = 1.0f;
};

/** Keeps what was asked of each source and gives the difference to the next view. */
class KSPSHELL_API FKspAudioMixer
{
public:
	FKspAudioPlan Step(const FKspAudioFrame& Frame);
	/** Forgets every source: the next step starts what plays. */
	void Forget();

private:
	struct FSource
	{
		bool bOn = false;
		bool bLoop = false;
		bool bPaused = false;
		FString Clip, File;
		uint32 Plays = 0;
		float Volume = 0.0f, Pitch = 1.0f;
	};
	FSource Sources[KspAudioSource::Count];
};

namespace KspAudioFiles
{
	/** The file of a clip: File when core names one, else <Sounds>/<Clip>.wav or .ogg. Empty when there is none. */
	KSPSHELL_API FString Resolve(const FString& Sounds, const FString& Clip, const FString& File, TFunctionRef<bool(const FString&)> Exists);
	/** The first byte of a 16 bit clip to queue for a start at Seconds: whole sample frames, a looped clip wraps around. */
	KSPSHELL_API int32 StartByte(int32 PcmBytes, int32 SampleRate, int32 Channels, double Seconds, bool bLoop);
}
