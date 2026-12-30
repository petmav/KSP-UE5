#pragma once

#include "CoreMinimal.h"
#include "KspFx.h"
#include "KspFxRender.h"
#include "KspShuriken.h"
#include "Math/RandomStream.h"
#include "UObject/Object.h"

#include "KspEffectsView.generated.h"

class UAudioComponent;
class UKspPartAssets;
class UPointLightComponent;
class UTexture2D;
class USceneComponent;
class USoundAttenuation;
class USoundWaveProcedural;

/** 16 bit PCM of one clip of the game. */
struct FKspClip
{
	TArray<uint8> Pcm;
	int32 SampleRate = 0;
	int32 Channels = 0;
	double Seconds() const { return SampleRate > 0 && Channels > 0 ? double(Pcm.Num()) / (2.0 * SampleRate * Channels) : 0.0; }
};

namespace KspClips
{
	/** Reads a RIFF WAVE (PCM 8 / 16 / 24 bit, float) or Ogg Vorbis file, the two sound formats in GameData. */
	KSPSHELL_API bool Load(const FString& File, FKspClip& Out, FString& OutError);
}

struct FKspParticle
{
	/** Unity axes, metres: in the emitter's frame, or for a world space emitter body-relative UE centimetres. */
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	/** Acceleration, same frame as Velocity. */
	FVector Force = FVector::ZeroVector;
	float Age = 0.0f, Life = 1.0f, Size = 0.0f, Rotation = 0.0f;
};

/** One emitter of core's view and the particles the shell draws for it. */
struct FKspPlume
{
	/** The last state taken from core. */
	FKspFxEmitter State;
	/** Null: the model or its texture is missing (nothing is drawn). */
	const FKspEffectModel* Model = nullptr;
	/** The emitter node in the world (UE), of the last frame it had a part. */
	FTransform Emitter = FTransform::Identity;
	/** The render anchor Emitter was taken against: an emitter without a part follows the anchor's moves. */
	FVector Origin = FVector::ZeroVector;
	/** Emitting this frame: core's flag, the part present and the node shown. */
	bool bEmitting = false;
	/** The part left the snapshot: no more emission, the particles live out their time. */
	bool bOrphan = false;
	float Overflow = 0.0f;
	float AmountPerSecond = 0.0f;
	int32 Frames = 0;
	TArray<FKspParticle> Particles;
	FRandomStream Random;
};

/** One audio source of core's view and its component. */
struct FKspVoice
{
	FKspFxAudio State;
	/** AudioSource.volume x the logarithmic rolloff at the camera's distance: what the component is set to. */
	float AppliedVolume = 0.0f;
	float AppliedPitch = 1.0f;
	float Rolloff = 1.0f;
	bool bPlaying = false;
	bool bPaused = false;
	const FKspClip* Clip = nullptr;
	TWeakObjectPtr<UAudioComponent> Component;
	TWeakObjectPtr<USoundWaveProcedural> Wave;
};

/** One object of the older engine effects (WP-UE-16d): a row of `fx_*` / ModuleRCS or of a PREFAB_PARTICLE effect. */
struct FKspLegacySystem
{
	uint32 PartId = 0;
	uint32 Id = 0;
	bool bPrefabEffect = false;
	const FKspParticleDef* Def = nullptr;
	FKspShurikenSystem Sim;
	/** The object in the world (UE) this frame, and its own scale in Unity axes (the particle system's scalingMode is Local). */
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	FVector Scale = FVector::OneVector;
	/** Body relative, of the previous step. */
	FVector LastLocation = FVector::ZeroVector;
	bool bHasLast = false;
	/** Core says it plays and its part and node are shown. */
	bool bEmitting = false;
	/** SmokeTrailControl / FXFadeByPressure: the renderer is disabled above the atmosphere. */
	bool bRendererOn = true;
	uint32 Plays = 0;
	/** Where its texture lies when that is not the library's folder (a guest system). */
	FString Directory;
	/** The step of the last frame the system ran: positions and sizes are read with it. */
	FKspShurikenStep Step;
	/** Light.intensity and Light.enabled as last applied. */
	float LightIntensity = 0.0f;
	bool bLightOn = false;
	/** The material's _TintColor: the prefab's, or what SmokeTrailControl writes. */
	FLinearColor Tint = FLinearColor(0.5f, 0.5f, 0.5f, 0.5f);
	TWeakObjectPtr<UPointLightComponent> Light;
};

/** A particle system that another view keeps alive and places itself: the nozzles of a kerbal's jetpack (KspEvaView, WP-UE-32). */
struct FKspGuestSystem
{
	/** Names the system from one frame to the next, together: the part it belongs to and its number there. */
	uint32 PartId = 0, Id = 0;
	/** Lives as long as the view that lists the system. */
	const FKspParticleDef* Def = nullptr;
	/** The folder the material's texture file counts from. */
	FString Directory;
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	/** The object's own scale, Unity axes. */
	FVector Scale = FVector::OneVector;
	/** Body relative, UE cm/s. */
	FVector Velocity = FVector::ZeroVector;
	bool bEmit = false;
	/** What FXGroup.SetPower wrote into the system. */
	float SizeMin = 0.0f, SizeMax = 0.0f, LifetimeMin = 0.0f, LifetimeMax = 0.0f;
	/** False: the prefab's own sizes and lifetimes (WP-UE-65, the engines' ground effect). */
	bool bPowerValues = true;
	/** >= 0: the start colour's alpha of new particles (SurfaceFX.LateUpdate, LaunchPadFX.LateUpdate). */
	float StartAlpha = -1.0f;
	/** SurfaceFX.UpdateParticle: added to each particle's velocity every frame, times (life left / start lifetime) ^ PushThreshold. Unity m/s. */
	FVector Push = FVector::ZeroVector;
	float PushThreshold = 0.0f;
};

/** One flat glowing picture in the world, seen from both sides (the lamps' flares of a kerbal's helmet). */
struct FKspGuestGlow
{
	/** Full path of the texture file, and the game's shader. */
	FString Texture, Shader;
	int32 Queue = 3000;
	/** World, UE cm; Right and Top are half edges. */
	FVector Location = FVector::ZeroVector, Right = FVector::ZeroVector, Top = FVector::ZeroVector;
};

/** What the view needs of the frame besides core's effects. */
struct FKspEffectsFrame
{
	TArray<FKspGuestSystem> Guests;
	TArray<FKspGuestGlow> Glows;
	/** Systems another view has stepped itself and keeps until the next frame: only drawn (the fireworks, WP-UE-72). */
	TArray<const FKspLegacySystem*> Stepped;
	float Dt = 0.0f;
	bool bPaused = false;
	/** Map view: the flight-scale scene is hidden. */
	bool bHidden = false;
	FTransform Camera = FTransform::Identity;
	float VerticalFovDegrees = 60.0f;
	/** A dominant-body-relative position is Position - Origin in the world (FKspRenderAnchor). */
	FVector Origin = FVector::ZeroVector;
	/** The active vessel's centre of mass, body relative, and its frame-change serial. */
	FVector VesselCom = FVector::ZeroVector;
	uint32 FrameChangeSerial = 0;
	/** The sea of the body below, world, UE cm. Radius 0: none is drawn. */
	FVector OceanCentre = FVector::ZeroVector;
	double OceanRadius = 0.0;
	/** 1: the craft is in the sun, 0: in the planet's shadow (UKspSkyView::SunFactor). */
	float SunFactor = 1.0f;
	/** The scene shows the game's own light without a tone curve (UKspSceneLight, ksp.Light 1): the smoke needs no lift. */
	bool bGameLight = false;
};

/** Milliseconds of the last frame and in total: the older effects' simulation, building their billboards (WP-UE-16d), and the plumes of WP-UE-16b. */
struct FKspEffectsCost
{
	double SimulateMs = 0.0, DrawMs = 0.0, PlumeMs = 0.0;
	double TotalSimulateMs = 0.0, TotalDrawMs = 0.0, TotalPlumeMs = 0.0;
	int64 Frames = 0;
	int32 Particles = 0, Systems = 0;
};

/** Where a part's node is: false when the part is not presented. Node INDEX_NONE: the part transform. */
using FKspNodeFinder = TFunctionRef<bool(uint32 PartId, int32 Node, FTransform& OutWorld, bool& bOutShown)>;

/**
 * Draws and plays core's effects (WP-UE-16b): one particle simulation per emitter after KSPParticleEmitter.cs, one audio component
 * per audio source. It decides nothing: whether something runs, and with which values, is core's EFFECTS evaluation (kspcore_fx.h).
 * Models, textures and clips are the game's own files; a missing one is logged once and that emitter or source stays silent.
 */
UCLASS()
class KSPSHELL_API UKspEffectsView : public UObject
{
	GENERATED_BODY()

public:
	void Update(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, UKspPartAssets& Assets, FKspNodeFinder FindNode);
	/**
	 * Tests only: what stands in for a model or clip file that cannot be read (the repository mirror's are empty files), so that the
	 * simulation and the components run. Never set in a game session. A stand-in model also supplies the emission and energy core
	 * could not resolve.
	 */
	TSharedPtr<const FKspEffectModel> StandInModel;
	TSharedPtr<const FKspClip> StandInClip;

	/** Destroys every component and forgets the state (scene change, end of the sim). */
	void Reset();

	/** Key: KeyOf(part id, emitter / source id). */
	const TMap<uint64, FKspPlume>& Plumes() const { return PlumeMap; }
	const TMap<uint64, FKspVoice>& Voices() const { return VoiceMap; }
	static uint64 KeyOf(uint32 PartId, uint32 Id) { return (uint64(PartId) << 32) | Id; }
	/** WP-UE-16d: the `fx_*` objects by KeyOf(part id, object id), and the PREFAB_PARTICLE emitters by KeyOf(part id, emitter id). */
	const TMap<uint64, FKspLegacySystem>& LegacySystems() const { return LegacyMap; }
	const TMap<uint64, FKspLegacySystem>& PrefabSystems() const { return PrefabMap; }
	/** The systems of FKspEffectsFrame::Guests by KeyOf(part id, number). */
	const TMap<uint64, FKspLegacySystem>& GuestSystems() const { return GuestMap; }
	const FKspParticleLibrary* GetLibrary() const { return Library.Get(); }
	const FKspEffectsCost& GetCost() const { return Cost; }
	/** What KspFxRender draws of the last frame. */
	const FKspFxDrawList* GetDrawList() const { return List.Get(); }
	/** Gives the last frame's billboards to the renderer again: after a change of ksp.Effects with the simulation standing still. */
	void Resubmit();
	/** The smoke's look now: ksp.SmokeDensity, ksp.SmokeLift and the sunlight of the last frame. */
	FKspFxSmokeLook SmokeLook() const;
	/** The folder with fx/particles.json (ue5/GameAssets). Empty: ProjectDir/GameAssets. */
	FString AssetDir;
	/** Distinct assets that were asked for and are not there. */
	int32 GetMissingCount() const { return Missing.Num(); }
	int32 GetOneShotCount() const { return OneShotTotal; }

private:
	void UpdatePlumes(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, UKspPartAssets& Assets, FKspNodeFinder FindNode);
	void UpdateVoices(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, FKspNodeFinder FindNode);
	const FKspEffectModel* GetModel(const FKspFxEmitter& State);
	const FKspClip* GetClip(const FString& Clip, const FString& ClipFile);
	void Warn(const FString& Key, const FString& Text);
	AActor* GetHost(UWorld* World);
	void Spawn(FKspPlume& Plume, const FKspEffectsFrame& Frame);
	void Simulate(FKspPlume& Plume, const FKspEffectsFrame& Frame, const FVector& FrameVelocity, const FVector& PartVelocity);
	/** The billboards of a plume (KspEffectsDraw.cpp). */
	void DrawPlume(const FKspPlume& Plume, const FKspEffectsFrame& Frame, UKspPartAssets& Assets);
	void UpdateLegacy(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, FKspNodeFinder FindNode);
	void UpdateGuests(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame);
	void DrawGlow(const FKspGuestGlow& Glow, const FKspEffectsFrame& Frame);
	/** A particle texture by its full path; null (said once) when it cannot be read. */
	UTexture2D* GetFxTexture(const FString& File);
	bool LoadLibrary();
	void RunSystem(FKspLegacySystem& System, const FKspEffectsFrame& Frame, const FKspFxFrame& Fx, const FVector& PartVelocity);
	void DrawSystem(const FKspLegacySystem& System, const FKspEffectsFrame& Frame);
	void DrawLight(UWorld* World, FKspLegacySystem& System, float SunFactor);
	void Destroy(FKspLegacySystem& System);
	/** Closes the batch of the quads added since First: its bounds, texture and blend. */
	void AddBatch(int32 First, const FVector& Base, UTexture2D* Texture, const FString& Shader, const FLinearColor& Tint, int32 Queue, float InvFade);
	void Submit(UWorld* World, const FKspEffectsFrame& Frame);
	UAudioComponent* MakeAudio(UWorld* World, USoundWaveProcedural*& OutWave, const FKspClip& Clip, bool bLoop, float SpatialBlend);

	TMap<uint64, FKspPlume> PlumeMap;
	TMap<uint64, FKspLegacySystem> LegacyMap, PrefabMap, GuestMap;
	TUniquePtr<FKspParticleLibrary> Library;
	bool bLibraryTried = false;
	FKspEffectsCost Cost;
	/** Part id -> body-relative position of the previous frame, and that frame's change serial. */
	TMap<uint32, FVector> LegacyPartPositions;
	uint32 LegacySerial = 0;
	TMap<uint64, FKspVoice> VoiceMap;
	TMap<FString, TUniquePtr<FKspEffectModel>> Models;
	TMap<FString, TUniquePtr<FKspClip>> Clips;
	TSet<FString> Missing;
	/** Part id -> body-relative position of the previous frame (the part's velocity). */
	TMap<uint32, FVector> PartPositions;
	/** One-shot components and the time they end. */
	TArray<TPair<double, TWeakObjectPtr<UAudioComponent>>> OneShots;
	int32 OneShotTotal = 0;
	double Time = 0.0;
	FVector LastCom = FVector::ZeroVector;
	uint32 LastSerial = 0;
	bool bHasLastCom = false;
	/** This frame's billboards; handed to the render thread when it is complete and not changed after that. */
	TSharedPtr<FKspFxDrawList, ESPMode::ThreadSafe> List;
	TSharedPtr<FKspFxViewExtension, ESPMode::ThreadSafe> Renderer;
	float SmokeSun = 1.0f;
	/** Null for a texture without data. */
	TMap<TObjectKey<UTexture2D>, TSharedPtr<const FKspFxTexture, ESPMode::ThreadSafe>> TextureViews;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Host;

	/** The particle textures of the extraction, by file. */
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> FxTextures;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> Attenuation;

	/** Keeps the waves of live components from the collector. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Held;
};
