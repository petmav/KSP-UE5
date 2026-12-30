// The audio half of WP-UE-16b. Clips are the game's files read at run time; loops and one-shots are USoundWaveProcedural fed from
// them. Volume, pitch and whether a source plays are core's. The distance attenuation is Unity's logarithmic rolloff (AudioFX.cs,
// Part.cs:1698), computed here against the camera, which is the game's listener; UE only places the sound in the stereo field.
#include "KspEffectsView.h"

#include "Components/AudioComponent.h"
#include "AudioDecompress.h"
#include "Decoders/VorbisAudioInfo.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Interfaces/IAudioFormat.h"   // FSoundQualityInfo
#include "KspShell.h"
#include "KspSim.h"
#include "Misc/FileHelper.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWaveProcedural.h"

namespace
{
	uint32 Little32(const uint8* P) { return uint32(P[0]) | uint32(P[1]) << 8 | uint32(P[2]) << 16 | uint32(P[3]) << 24; }
	uint16 Little16(const uint8* P) { return uint16(P[0] | P[1] << 8); }

	bool LoadWave(const TArray<uint8>& Bytes, FKspClip& Out, FString& OutError)
	{
		if (Bytes.Num() < 12 || FMemory::Memcmp(Bytes.GetData() + 8, "WAVE", 4) != 0)
		{
			OutError = TEXT("not a RIFF WAVE file");
			return false;
		}
		int32 Format = 0, Bits = 0;
		for (int64 At = 12; At + 8 <= Bytes.Num();)
		{
			const uint8* Chunk = Bytes.GetData() + At;
			const int64 Size = Little32(Chunk + 4);
			const int64 Have = FMath::Min<int64>(Size, Bytes.Num() - At - 8);
			if (FMemory::Memcmp(Chunk, "fmt ", 4) == 0 && Have >= 16)
			{
				Format = Little16(Chunk + 8);
				Out.Channels = Little16(Chunk + 10);
				Out.SampleRate = int32(Little32(Chunk + 12));
				Bits = Little16(Chunk + 22);
				if (Format == 0xFFFE && Have >= 26)
				{
					Format = Little16(Chunk + 32);   // WAVE_FORMAT_EXTENSIBLE: the sub-format's first two bytes
				}
			}
			else if (FMemory::Memcmp(Chunk, "data", 4) == 0 && Bits > 0)
			{
				const int32 Step = Bits / 8;
				const bool bFloat = Format == 3 && Bits == 32;
				if (!(bFloat || (Format == 1 && (Bits == 8 || Bits == 16 || Bits == 24))))
				{
					OutError = FString::Printf(TEXT("WAVE format %d with %d bits"), Format, Bits);
					return false;
				}
				const int64 Samples = Have / Step;
				Out.Pcm.SetNumUninitialized(Samples * 2);
				for (int64 S = 0; S < Samples; ++S)
				{
					const uint8* In = Chunk + 8 + S * Step;
					int16 Value = 0;
					if (bFloat)
					{
						float F;
						FMemory::Memcpy(&F, In, 4);
						Value = int16(FMath::Clamp(F, -1.0f, 1.0f) * 32767.0f);
					}
					else if (Bits == 8)
					{
						Value = int16((int32(In[0]) - 128) * 256);
					}
					else
					{
						Value = int16(Little16(In + Step - 2));
					}
					FMemory::Memcpy(Out.Pcm.GetData() + 2 * S, &Value, 2);
				}
				return Out.Channels > 0 && Out.SampleRate > 0 && Samples > 0;
			}
			At += 8 + Size + (Size & 1);
		}
		OutError = TEXT("no sample data");
		return false;
	}

	/** Unity's logarithmic rolloff: full volume inside minDistance, minDistance / d beyond it, no further falloff past maxDistance. */
	float Rolloff(double Metres, float Min, float Max)
	{
		const double D = FMath::Clamp(Metres, double(Min), double(FMath::Max(Min, Max)));
		return D > 0.0 ? float(Min / D) : 1.0f;
	}
}

bool KspClips::Load(const FString& File, FKspClip& Out, FString& OutError)
{
	Out = FKspClip();
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *File) || Bytes.Num() < 12)
	{
		OutError = TEXT("cannot read the file");
		return false;
	}
	// a wave is queued in whole sample frames
	auto Trim = [&Out]() { Out.Pcm.SetNum(Out.Pcm.Num() - Out.Pcm.Num() % (2 * Out.Channels)); return Out.Pcm.Num() > 0; };
	if (FMemory::Memcmp(Bytes.GetData(), "RIFF", 4) == 0)
	{
		return LoadWave(Bytes, Out, OutError) && Trim();
	}
	if (FMemory::Memcmp(Bytes.GetData(), "OggS", 4) == 0)
	{
		FVorbisAudioInfo Vorbis;
		FSoundQualityInfo Info = {};
		if (!Vorbis.ReadCompressedInfo(Bytes.GetData(), Bytes.Num(), &Info) || Info.SampleDataSize == 0)
		{
			OutError = TEXT("not an Ogg Vorbis stream");
			return false;
		}
		Out.Pcm.SetNumZeroed(Info.SampleDataSize);
		Vorbis.ExpandFile(Out.Pcm.GetData(), &Info);
		Out.SampleRate = Info.SampleRate;
		Out.Channels = Info.NumChannels;
		return Out.Channels > 0 && Out.SampleRate > 0 && Trim();
	}
	OutError = TEXT("neither WAVE nor Ogg");
	return false;
}

const FKspClip* UKspEffectsView::GetClip(const FString& Clip, const FString& ClipFile)
{
	if (const TUniquePtr<FKspClip>* Found = Clips.Find(Clip))
	{
		return Found->Get();
	}
	TUniquePtr<FKspClip>& Slot = Clips.Add(Clip);
	FString File = ClipFile;
	if (File.IsEmpty())
	{
		// a clip of the game's Resources: Tools/extract_fx_sounds.py writes those the user extracts
		File = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("sounds"), Clip + TEXT(".wav")));
		if (!FPaths::FileExists(File))
		{
			if (StandInClip)
			{
				Slot = MakeUnique<FKspClip>(*StandInClip);
				return Slot.Get();
			}
			Warn(Clip, FString::Printf(TEXT("sound '%s' has no file (a Resources clip: run Tools/extract_fx_sounds.py): silent"), *Clip));
			return nullptr;
		}
	}
	TUniquePtr<FKspClip> Loaded = MakeUnique<FKspClip>();
	FString Error;
	if (!KspClips::Load(File, *Loaded, Error))
	{
		if (StandInClip)
		{
			Slot = MakeUnique<FKspClip>(*StandInClip);
			return Slot.Get();
		}
		Warn(Clip, FString::Printf(TEXT("sound %s: %s: silent"), *File, *Error));
		return nullptr;
	}
	Slot = MoveTemp(Loaded);
	return Slot.Get();
}

UAudioComponent* UKspEffectsView::MakeAudio(UWorld* World, USoundWaveProcedural*& OutWave, const FKspClip& Clip, bool bLoop, float SpatialBlend)
{
	OutWave = NewObject<USoundWaveProcedural>(this);
	OutWave->SetSampleRate(Clip.SampleRate);
	OutWave->NumChannels = Clip.Channels;
	OutWave->Duration = bLoop ? INDEFINITELY_LOOPING_DURATION : float(Clip.Seconds());
	OutWave->bLooping = false;
	if (bLoop)
	{
		// runs on the audio thread: queues the whole clip again each time it has been consumed
		const TSharedRef<TArray<uint8>> Pcm = MakeShared<TArray<uint8>>(Clip.Pcm);
		OutWave->OnSoundWaveProceduralUnderflow = FOnSoundWaveProceduralUnderflow::CreateLambda(
			[Pcm](USoundWaveProcedural* Wave, int32) { Wave->QueueAudio(Pcm->GetData(), Pcm->Num()); });
	}
	OutWave->QueueAudio(Clip.Pcm.GetData(), Clip.Pcm.Num());

	AActor* Actor = GetHost(World);
	UAudioComponent* Component = NewObject<UAudioComponent>(Actor);
	Component->SetMobility(EComponentMobility::Movable);
	Component->bAutoActivate = false;
	Component->bAutoDestroy = false;
	Component->SetSound(OutWave);
	// spatialBlend 0 is Unity's 2D source
	Component->bAllowSpatialization = SpatialBlend > 0.0f;
	if (SpatialBlend > 0.0f)
	{
		if (!Attenuation)
		{
			Attenuation = NewObject<USoundAttenuation>(this);
			Attenuation->Attenuation.bAttenuate = false;
			Attenuation->Attenuation.bSpatialize = true;
		}
		Component->AttenuationSettings = Attenuation;
	}
	Component->SetupAttachment(Actor->GetRootComponent());
	Component->RegisterComponent();
	return Component;
}

void UKspEffectsView::UpdateVoices(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, FKspNodeFinder FindNode)
{
	const FVector Eye = Frame.Camera.GetLocation();
	TSet<uint64> Seen;
	for (const FKspFxAudio& State : Fx.Audio)
	{
		const uint64 Key = KeyOf(State.PartId, State.SourceId);
		Seen.Add(Key);
		FKspVoice& Voice = VoiceMap.FindOrAdd(Key);
		Voice.State = State;
		Voice.Clip = GetClip(State.Clip, State.ClipFile);
		FTransform Where = Frame.Camera;
		bool bShown = false;
		const bool bPresent = State.bAtPlace || FindNode(State.PartId, State.Node, Where, bShown);
		if (State.bAtPlace)
		{
			Where = FTransform(State.Place - Frame.Origin);
		}
		const double Metres = FVector::Dist(Eye, Where.GetLocation()) / FKspAxis::CmPerMetre;
		Voice.Rolloff = FMath::Lerp(1.0f, Rolloff(Metres, State.MinDistance, State.MaxDistance), State.SpatialBlend);
		Voice.AppliedVolume = State.Volume * Voice.Rolloff;
		Voice.AppliedPitch = State.Pitch;
		const bool bLoop = (State.Flags & KspFxAudioFlag::Loop) != 0;
		Voice.bPlaying = bPresent && (State.Flags & KspFxAudioFlag::Playing) != 0;
		Voice.bPaused = Frame.bPaused || (State.Flags & KspFxAudioFlag::Paused) != 0;

		UAudioComponent* Component = Voice.Component.Get();
		if (!Component && World && Voice.Clip && bLoop && Voice.bPlaying)
		{
			USoundWaveProcedural* Wave = nullptr;
			Component = MakeAudio(World, Wave, *Voice.Clip, true, State.SpatialBlend);
			Voice.Component = Component;
			Voice.Wave = Wave;
			Held.Add(Component);
			Held.Add(Wave);
		}
		if (!Component)
		{
			continue;
		}
		Component->SetWorldLocation(Where.GetLocation());
		Component->SetVolumeMultiplier(Voice.AppliedVolume);
		Component->SetPitchMultiplier(Voice.AppliedPitch);
		if (Voice.bPlaying && !Component->IsPlaying())
		{
			Component->Play();
		}
		else if (!Voice.bPlaying && Component->IsPlaying())
		{
			Component->Stop();
		}
		Component->SetPaused(Voice.bPaused);
	}
	for (auto It = VoiceMap.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (UAudioComponent* Component = It.Value().Component.Get())
			{
				Component->Stop();
				Held.Remove(Component);
				Held.Remove(It.Value().Wave.Get());
				Component->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}

	// one-shots (PlayOneShot of the game's non-looping sources)
	for (const FKspFxEvent& Event : Fx.Events)
	{
		if ((Event.Kind != KspFxEventKind::AudioPlay && Event.Kind != KspFxEventKind::Burst) || Event.Clip.IsEmpty())
		{
			continue;
		}
		const FKspVoice* Source = VoiceMap.Find(KeyOf(Event.PartId, Event.SourceId));
		if (Source && (Source->State.Flags & KspFxAudioFlag::Loop) != 0 && Event.Kind == KspFxEventKind::AudioPlay)
		{
			continue;
		}
		const FKspClip* Clip = GetClip(Event.Clip, Event.ClipFile);
		if (!Clip)
		{
			continue;
		}
		++OneShotTotal;
		FTransform Where = Frame.Camera;
		bool bShown = false;
		if (!World || (!Event.bAtPlace && !FindNode(Event.PartId, Source ? Source->State.Node : INDEX_NONE, Where, bShown)))
		{
			continue;
		}
		if (Event.bAtPlace)
		{
			Where = FTransform(Event.Place - Frame.Origin);
		}
		const float Blend = Source ? Source->State.SpatialBlend : 1.0f;
		USoundWaveProcedural* Wave = nullptr;
		UAudioComponent* Component = MakeAudio(World, Wave, *Clip, false, Blend);
		Held.Add(Component);
		Held.Add(Wave);
		Component->SetWorldLocation(Where.GetLocation());
		const double Metres = FVector::Dist(Eye, Where.GetLocation()) / FKspAxis::CmPerMetre;
		Component->SetVolumeMultiplier(Event.Volume * FMath::Lerp(1.0f, Rolloff(Metres, Event.MinDistance, Event.MaxDistance), Blend));
		Component->SetPitchMultiplier(Event.Pitch);
		Component->Play();
		OneShots.Emplace(Time + Clip->Seconds() / FMath::Max(0.1f, Event.Pitch), Component);
	}
	for (int32 I = OneShots.Num() - 1; I >= 0; --I)
	{
		UAudioComponent* Component = OneShots[I].Value.Get();
		if (!Component)
		{
			OneShots.RemoveAt(I);
			continue;
		}
		Component->SetPaused(Frame.bPaused);
		if (Time > OneShots[I].Key)
		{
			Component->Stop();
			Held.Remove(Component->Sound);
			Held.Remove(Component);
			Component->DestroyComponent();
			OneShots.RemoveAt(I);
		}
	}
}
