#include "KspAudioPlan.h"

#include "Misc/Paths.h"

FKspAudioPlan FKspAudioMixer::Step(const FKspAudioFrame& Frame)
{
	FKspAudioPlan Plan;
	Plan.Gain = Frame.bMuted ? 0.0f : FMath::Max(0.0f, Frame.ListenerVolume);
	for (int32 I = 0; I < KspAudioSource::Count; ++I)
	{
		const FKspAudioSourceState& State = Frame.Sources[I];
		FSource& Source = Sources[I];
		const bool bWant = State.bPlaying && !(State.Clip.IsEmpty() && State.File.IsEmpty());
		if (!bWant)
		{
			if (Source.bOn)
			{
				Plan.Ops.Add({ EKspAudioOp::Stop, I });
				Source = FSource();
			}
			continue;
		}
		const bool bStart = !Source.bOn || Source.Clip != State.Clip || Source.File != State.File || Source.Plays != State.Plays ||
			Source.bLoop != State.bLoop;
		const bool bSet = bStart || Source.Volume != State.Volume || Source.Pitch != State.Pitch || Source.bPaused != State.bPaused;
		if (bStart)
		{
			Plan.Ops.Add({ EKspAudioOp::Start, I, State.Clip, State.File, State.bLoop, State.Position, State.Volume, State.Pitch, State.bPaused });
		}
		else if (bSet)
		{
			Plan.Ops.Add({ EKspAudioOp::Set, I, State.Clip, State.File, State.bLoop, State.Position, State.Volume, State.Pitch, State.bPaused });
		}
		Source = { true, State.bLoop, State.bPaused, State.Clip, State.File, State.Plays, State.Volume, State.Pitch };
	}
	Plan.Shots = Frame.Shots;
	return Plan;
}

void FKspAudioMixer::Forget()
{
	for (FSource& Source : Sources)
	{
		Source = FSource();
	}
}

FString KspAudioFiles::Resolve(const FString& Sounds, const FString& Clip, const FString& File, TFunctionRef<bool(const FString&)> Exists)
{
	if (!File.IsEmpty())
	{
		return Exists(File) ? File : FString();
	}
	if (Clip.IsEmpty())
	{
		return FString();
	}
	for (const TCHAR* Extension : { TEXT(".wav"), TEXT(".ogg") })
	{
		const FString Path = FPaths::Combine(Sounds, Clip + Extension);
		if (Exists(Path))
		{
			return Path;
		}
	}
	return FString();
}

int32 KspAudioFiles::StartByte(int32 PcmBytes, int32 SampleRate, int32 Channels, double Seconds, bool bLoop)
{
	const int32 Block = 2 * Channels;
	if (Block <= 0 || SampleRate <= 0 || PcmBytes < Block)
	{
		return 0;
	}
	const int64 Blocks = PcmBytes / Block;
	int64 At = FMath::Max<int64>(0, int64(Seconds * SampleRate));
	At = bLoop ? At % Blocks : FMath::Min(At, Blocks);
	return int32(At * Block);
}
