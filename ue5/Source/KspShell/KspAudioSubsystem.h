#pragma once

#include "CoreMinimal.h"
#include "KspAudioPlan.h"
#include "KspEffectsView.h"
#include "Subsystems/WorldSubsystem.h"

#include "KspAudioSubsystem.generated.h"

class UAudioComponent;
class USoundWaveProcedural;

/**
 * Music, ambience and interface sounds (WP-UE-58): once per sim frame core's kspcore_audio.h says what plays and how loud
 * (FKspAudioMixer turns that into starts, stops and settings), and this plays it. The clips are the files of the extraction on this PC
 * (GameAssets/sounds, the names in GameAssets/audio/audio_map.json). A missing map or clip logs one warning and is silent.
 *
 * Core's listener volume (master, normalizer, muted during a scene load) is put on the audio device, so it also covers the part sounds
 * and plumes of UKspEffectsView, as AudioListener.volume does in the game.
 */
UCLASS()
class KSPSHELL_API UKspAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UKspAudioSubsystem, STATGROUP_Tickables); }

	/** An interface sound of the shell's own screens ("KspUi.click"); heard with the next frame's one-shots. */
	bool Cue(const FString& Name);
	/** A voice clip of an instructor, once, at GameSettings.VOICE_VOLUME (WP-UE-57; KerbalInstructor's AudioSource.PlayOneShot). */
	bool Voice(const FString& Clip);
	/** A building screen of the space center opens (KSPCORE_AUDIO_FACILITY_*) or closes (-1): its own music. For the screens of WP-UE-46. */
	bool SetFacility(int32 Theme);

	/** The map core reads and the folder of the clips; tests set their own before the first frame. */
	FString MapFile;
	FString SoundsDir;
	/** A clip used where a file is missing (tests: the mirror has no game sounds). */
	TOptional<FKspClip> StandInClip;

	/** The last view taken from core, the master gain put on the device and the number of warnings (tests). */
	const FKspAudioFrame& GetFrame() const { return Frame; }
	float GetGain() const { return Gain; }
	int32 GetWarningCount() const { return Warnings; }
	/** The component of a source (KspAudioSource), null when it does not play. */
	UAudioComponent* GetSourceComponent(int32 Source) const;
	int64 GetStartCount() const { return Starts; }

private:
	const FKspClip* GetClip(const FString& Clip, const FString& File);
	UAudioComponent* MakeAudio(const FKspClip& Clip, bool bLoop, double Position, USoundWaveProcedural*& OutWave);
	void Apply(const FKspAudioPlan& Plan);
	void StopSource(int32 Source);
	/** Stops everything and gives the device its own volume back. */
	void Silence();
	void SetGain(float NewGain);
	void Warn(const FString& Key, const FString& Message);

	FKspAudioMixer Mixer;
	FKspAudioFrame Frame;
	TMap<FString, TUniquePtr<FKspClip>> Clips;
	TSet<FString> Warned;
	/** The sim frame last heard: a frame's sound events are taken once. */
	int64 HeardFrame = -1;
	double Time = 0.0;
	float Gain = 1.0f;
	bool bGainSet = false;
	int32 Warnings = 0;
	int64 Starts = 0;
	/** Ends and components of the one-shots. */
	TArray<TPair<double, TWeakObjectPtr<UAudioComponent>>> OneShots;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Host;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> SourceComponents;
	/** Waves and one-shot components, kept from the garbage collector while they play. */
	UPROPERTY(Transient)
	TSet<TObjectPtr<UObject>> Held;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundWaveProcedural>> SourceWaves;
};
