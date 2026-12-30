#include "KspAudioSubsystem.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "KspCareerShell.h"
#include "KspEditorScreen.h"
#include "KspSceneDirector.h"
#include "KspShell.h"
#include "KspSimSubsystem.h"
#include "Misc/Paths.h"
#include "Sound/SoundWaveProcedural.h"

bool UKspAudioSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKspAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const FString Assets = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
	MapFile = FPaths::Combine(Assets, TEXT("audio"), TEXT("audio_map.json"));
	SoundsDir = FPaths::Combine(Assets, TEXT("sounds"));
	SourceComponents.SetNum(KspAudioSource::Count);
	SourceWaves.SetNum(KspAudioSource::Count);
}

void UKspAudioSubsystem::Deinitialize()
{
	Silence();
	Super::Deinitialize();
}

void UKspAudioSubsystem::Warn(const FString& Key, const FString& Message)
{
	bool bKnown = false;
	Warned.Add(Key, &bKnown);
	if (!bKnown)
	{
		++Warnings;
		UE_LOG(LogKspShell, Warning, TEXT("audio: %s"), *Message);
	}
}

void UKspAudioSubsystem::SetGain(float NewGain)
{
	Gain = NewGain;
	bGainSet = true;
	if (UWorld* World = GetWorld())
	{
		if (FAudioDeviceHandle Device = World->GetAudioDevice())
		{
			Device->SetTransientPrimaryVolume(NewGain);
		}
	}
}

void UKspAudioSubsystem::Silence()
{
	for (int32 I = 0; I < SourceComponents.Num(); ++I)
	{
		StopSource(I);
	}
	for (const TPair<double, TWeakObjectPtr<UAudioComponent>>& Shot : OneShots)
	{
		if (UAudioComponent* Component = Shot.Value.Get())
		{
			Component->Stop();
			Component->DestroyComponent();
		}
	}
	OneShots.Reset();
	Held.Reset();
	Mixer.Forget();
	HeardFrame = -1;
	if (bGainSet)
	{
		SetGain(1.0f);
		bGainSet = false;
	}
}

void UKspAudioSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UKspSimSubsystem* Subsystem = GetWorld()->GetSubsystem<UKspSimSubsystem>();
	FKspSim* Core = Subsystem ? Subsystem->MutableSim() : nullptr;
	if (!Core)
	{
		if (bGainSet)
		{
			Silence();
		}
		return;
	}
	Time += DeltaTime;
	const UKspSceneDirector* Director = GetWorld()->GetSubsystem<UKspSceneDirector>();
	const EKspShellState Shell = Director ? Director->GetState() : EKspShellState::Off;
	if (Shell == EKspShellState::Loading)
	{
		// AudioMuter: silent from the load request to the loaded scene. Core is not updated, its sources start over in the new scene
		if (bGainSet)
		{
			SetGain(0.0f);
		}
		return;
	}
	// a map that failed is not tried again (core answers every call without one with an error)
	if (Warned.Contains(MapFile))
	{
		return;
	}
	if (!FKspAudio::IsLoaded(*Core))
	{
		// a new sim: nothing of the old one keeps playing
		Silence();
		FString Error;
		if (!IFileManager::Get().FileExists(*MapFile))
		{
			Warn(MapFile, FString::Printf(TEXT("no %s (run Tools/extract_audio_map.py): no music, ambience or interface sounds"), *MapFile));
			return;
		}
		if (!FKspAudio::Load(*Core, MapFile, Error))
		{
			Warn(MapFile, FString::Printf(TEXT("%s: %s: no music, ambience or interface sounds"), *MapFile, *Error));
			return;
		}
	}
	// before the first game core has no scene of its own; a launch from the space center goes through an editor scene that is not shown
	const FKspCareerShell* Career = Director ? Director->GetCareer() : nullptr;
	const int32 Scene = Shell == EKspShellState::MainMenu ? KspScene::MainMenu
		: Career && Career->GetScreen() == EKspCareerScreen::Launch ? KspScene::SpaceCenter : -1;
	// without a new sim frame the frame's sound events are still in core's snapshot: updating again would play them twice. Core reads them only in
	// its own scene (audio_host.cpp, AudioHost::Update). In the main menu no sim frames run, and its music needs several updates to start
	if (Scene < 0 && Subsystem->GetFrameCount() == HeardFrame)
	{
		return;
	}
	HeardFrame = Subsystem->GetFrameCount();
	const FKspEditorScreen* Editor = Director ? Director->GetEditor() : nullptr;
	if (FKspAudio::Update(*Core, DeltaTime, Scene, Editor ? Editor->View().Facility : 0, Frame))
	{
		Apply(Mixer.Step(Frame));
	}
}

const FKspClip* UKspAudioSubsystem::GetClip(const FString& Clip, const FString& File)
{
	const FString Key = File.IsEmpty() ? Clip : File;
	if (const TUniquePtr<FKspClip>* Found = Clips.Find(Key))
	{
		return Found->Get();
	}
	TUniquePtr<FKspClip>& Slot = Clips.Add(Key);
	const FString Path = KspAudioFiles::Resolve(SoundsDir, Clip, File, [](const FString& Candidate) { return IFileManager::Get().FileExists(*Candidate); });
	TUniquePtr<FKspClip> Loaded = MakeUnique<FKspClip>();
	FString Error = TEXT("no such file (run Tools/extract_fx_sounds.py)");
	if (!Path.IsEmpty() && KspClips::Load(Path, *Loaded, Error))
	{
		Slot = MoveTemp(Loaded);
	}
	else if (StandInClip)
	{
		Slot = MakeUnique<FKspClip>(*StandInClip);
	}
	else
	{
		Warn(Key, FString::Printf(TEXT("sound '%s': %s: silent"), *Key, *Error));
	}
	return Slot.Get();
}

UAudioComponent* UKspAudioSubsystem::MakeAudio(const FKspClip& Clip, bool bLoop, double Position, USoundWaveProcedural*& OutWave)
{
	UWorld* World = GetWorld();
	if (!Host)
	{
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags |= RF_Transient;
		Host = World->SpawnActor<AActor>(Spawn);
	}
	const int32 Start = KspAudioFiles::StartByte(Clip.Pcm.Num(), Clip.SampleRate, Clip.Channels, Position, bLoop);
	OutWave = NewObject<USoundWaveProcedural>(this);
	OutWave->SetSampleRate(Clip.SampleRate);
	OutWave->NumChannels = Clip.Channels;
	OutWave->Duration = bLoop ? INDEFINITELY_LOOPING_DURATION : float(Clip.Seconds());
	OutWave->bLooping = false;
	// a source at volume 0 (the night loop by day) keeps running, as an AudioSource does
	OutWave->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
	if (bLoop)
	{
		// runs on the audio thread: queues the whole clip again each time it has been consumed
		const TSharedRef<TArray<uint8>> Pcm = MakeShared<TArray<uint8>>(Clip.Pcm);
		OutWave->OnSoundWaveProceduralUnderflow = FOnSoundWaveProceduralUnderflow::CreateLambda(
			[Pcm](USoundWaveProcedural* Wave, int32) { Wave->QueueAudio(Pcm->GetData(), Pcm->Num()); });
	}
	if (Start < Clip.Pcm.Num())
	{
		OutWave->QueueAudio(Clip.Pcm.GetData() + Start, Clip.Pcm.Num() - Start);
	}

	UAudioComponent* Component = NewObject<UAudioComponent>(Host);
	Component->bAutoActivate = false;
	Component->bAutoDestroy = false;
	Component->SetSound(OutWave);
	Component->bAllowSpatialization = false;
	Component->bIsUISound = true;
	Component->RegisterComponent();
	return Component;
}

void UKspAudioSubsystem::StopSource(int32 Source)
{
	if (UAudioComponent* Component = SourceComponents[Source])
	{
		Component->Stop();
		Component->DestroyComponent();
	}
	SourceComponents[Source] = nullptr;
	SourceWaves[Source] = nullptr;
}

UAudioComponent* UKspAudioSubsystem::GetSourceComponent(int32 Source) const
{
	return SourceComponents.IsValidIndex(Source) ? SourceComponents[Source].Get() : nullptr;
}

void UKspAudioSubsystem::Apply(const FKspAudioPlan& Plan)
{
	SetGain(Plan.Gain);
	for (const FKspAudioOp& Op : Plan.Ops)
	{
		if (Op.Kind != EKspAudioOp::Set)
		{
			StopSource(Op.Source);
		}
		if (Op.Kind == EKspAudioOp::Stop)
		{
			continue;
		}
		if (Op.Kind == EKspAudioOp::Start)
		{
			const FKspClip* Clip = GetClip(Op.Clip, Op.File);
			if (!Clip)
			{
				continue;
			}
			USoundWaveProcedural* Wave = nullptr;
			SourceComponents[Op.Source] = MakeAudio(*Clip, Op.bLoop, Op.Position, Wave);
			SourceWaves[Op.Source] = Wave;
			++Starts;
		}
		if (UAudioComponent* Component = SourceComponents[Op.Source])
		{
			Component->SetVolumeMultiplier(Op.Volume);
			Component->SetPitchMultiplier(Op.Pitch);
			if (Op.Kind == EKspAudioOp::Start)
			{
				Component->Play();
			}
			Component->SetPaused(Op.bPaused);
		}
	}
	for (const FKspAudioShot& Shot : Plan.Shots)
	{
		const FKspClip* Clip = GetClip(Shot.Clip, FString());
		if (!Clip)
		{
			continue;
		}
		USoundWaveProcedural* Wave = nullptr;
		UAudioComponent* Component = MakeAudio(*Clip, false, 0.0, Wave);
		Held.Add(Component);
		Held.Add(Wave);
		Component->SetVolumeMultiplier(Shot.Volume);
		Component->SetPitchMultiplier(Shot.Pitch);
		Component->Play();
		++Starts;
		OneShots.Emplace(Time + Clip->Seconds() / FMath::Max(0.1f, Shot.Pitch), Component);
	}
	for (int32 I = OneShots.Num() - 1; I >= 0; --I)
	{
		UAudioComponent* Component = OneShots[I].Value.Get();
		if (Component && Time <= OneShots[I].Key)
		{
			continue;
		}
		if (Component)
		{
			Component->Stop();
			Held.Remove(Component->Sound);
			Held.Remove(Component);
			Component->DestroyComponent();
		}
		OneShots.RemoveAt(I);
	}
}

bool UKspAudioSubsystem::Cue(const FString& Name)
{
	UKspSimSubsystem* Subsystem = GetWorld()->GetSubsystem<UKspSimSubsystem>();
	FKspSim* Core = Subsystem ? Subsystem->MutableSim() : nullptr;
	return Core && FKspAudio::Cue(*Core, Name);
}

bool UKspAudioSubsystem::Voice(const FString& Name)
{
	const FKspClip* Clip = GetClip(Name, Name + TEXT(".wav"));
	if (!Clip)
	{
		return false;
	}
	USoundWaveProcedural* Wave = nullptr;
	UAudioComponent* Component = MakeAudio(*Clip, false, 0.0, Wave);
	if (!Component)
	{
		return false;
	}
	Held.Add(Component);
	Held.Add(Wave);
	const FString Volume = FKspGame::GetSetting(TEXT("VOICE_VOLUME"));
	Component->SetVolumeMultiplier(Volume.IsEmpty() ? 1.0f : FCString::Atof(*Volume));
	Component->Play();
	++Starts;
	OneShots.Emplace(Time + Clip->Seconds(), Component);
	return true;
}

bool UKspAudioSubsystem::SetFacility(int32 Theme)
{
	UKspSimSubsystem* Subsystem = GetWorld()->GetSubsystem<UKspSimSubsystem>();
	FKspSim* Core = Subsystem ? Subsystem->MutableSim() : nullptr;
	return Core && FKspAudio::Facility(*Core, Theme);
}
