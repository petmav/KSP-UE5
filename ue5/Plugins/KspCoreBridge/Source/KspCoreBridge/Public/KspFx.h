#pragma once

#include "CoreMinimal.h"

class FKspSim;

/**
 * Effects through the facade (WP-UE-16b): kspcore_fx.h and the particle emitters of effect models (kspcore_model.h). Lengths are
 * converted to centimetres and Unreal's axes where they are poses; the emitter's own values stay as the `.mu` stores them (Unity
 * metres and axes) because the particle simulation is KSP's (KSPParticleEmitter.cs), written in those terms.
 */

/** KSPCORE_FX_* emitter flags. */
namespace KspFxEmitterFlag
{
	inline constexpr uint32 Emit = 1;
	inline constexpr uint32 Playing = 2;
	inline constexpr uint32 Burst = 4;
	inline constexpr uint32 Resolved = 8;
	inline constexpr uint32 Prefab = 16;
	inline constexpr uint32 NodeHidden = 32;
}

/** KSPCORE_FX_AUDIO_* flags. */
namespace KspFxAudioFlag
{
	inline constexpr uint32 Loop = 1;
	inline constexpr uint32 Playing = 2;
	inline constexpr uint32 Paused = 4;
	inline constexpr uint32 Legacy = 8;
}

/** KSPCORE_FX_EVENT_*. */
namespace KspFxEventKind
{
	inline constexpr int32 AudioPlay = 1;
	inline constexpr int32 AudioStop = 2;
	inline constexpr int32 Emit = 3;
	inline constexpr int32 ParticlePlay = 4;
	inline constexpr int32 Burst = 5;
}

struct FKspFxEmitter
{
	uint32 PartId = 0;
	uint32 Id = 0;
	/** Rig node the effect model hangs on; INDEX_NONE: the part transform. */
	int32 Node = INDEX_NONE;
	uint32 Flags = 0;
	/** The EFFECTS node name and the emitter's index inside that effect: what an Emit event names. */
	FString Effect;
	int32 Index = 0;
	FString Model;
	FString ModelFile;
	int32 MinEmission = 0, MaxEmission = 0;
	float MinEnergy = 0.0f, MaxEnergy = 0.0f;
	/** KSPParticleEmitter.localVelocity: Unity metres per second in the emitter's axes. */
	FVector LocalVelocity = FVector::ZeroVector;
	float EmissionPower = 0.0f, EnergyPower = 0.0f, SpeedPower = 0.0f;
	/** The effect model's root on the node, UE units; Scale multiplies the model root's own scale. */
	FTransform Local = FTransform::Identity;
};

struct FKspFxAudio
{
	uint32 PartId = 0;
	uint32 SourceId = 0;
	int32 Node = INDEX_NONE;
	uint32 Flags = 0;
	/** GameDatabase url (or the bare name of a Resources clip). */
	FString Clip;
	/** Empty when the game database has no file for it. */
	FString ClipFile;
	float Volume = 0.0f, Pitch = 1.0f, SpatialBlend = 0.0f;
	/** AudioSource.minDistance / maxDistance, metres (logarithmic rolloff). */
	float MinDistance = 1.0f, MaxDistance = 500.0f;
	uint32 Plays = 0;
};

struct FKspFxEvent
{
	uint32 PartId = 0;
	int32 Kind = 0;
	int32 EmitterIndex = INDEX_NONE;
	uint32 SourceId = 0;
	FString Effect;
	FString Clip;
	FString ClipFile;
	float Volume = 0.0f, Pitch = 1.0f, MinDistance = 1.0f, MaxDistance = 500.0f;
};

struct FKspFxFrame
{
	TArray<FKspFxEmitter> Emitters;
	TArray<FKspFxAudio> Audio;
	TArray<FKspFxEvent> Events;
};

/** KSPParticleEmitter.EmissionShape. */
enum class EKspParticleShape : int32 { Ellipsoid, Ellipse, Sphere, Ring, Line, Cuboid, Plane, Point };

/** The first particle emitter of an effect model (GetComponentInChildren<KSPParticleEmitter>), with its material. */
struct FKspEffectModel
{
	/** The emitter node's transform below the model root (UE units), the root's own scale included, its pose not. */
	FTransform Chain = FTransform::Identity;
	bool bEmit = false;
	int32 Shape = 0;
	FVector Shape3D = FVector::ZeroVector;
	FVector2D Shape2D = FVector2D::ZeroVector;
	float Shape1D = 0.0f;
	FLinearColor Color = FLinearColor::White;
	bool bUseWorldSpace = false;
	float MinSize = 0.0f, MaxSize = 0.0f, MinEnergy = 0.0f, MaxEnergy = 0.0f;
	int32 MinEmission = 0, MaxEmission = 0;
	/** Unity metres per second. */
	FVector WorldVelocity = FVector::ZeroVector, LocalVelocity = FVector::ZeroVector, RndVelocity = FVector::ZeroVector;
	float AngularVelocity = 0.0f, RndAngularVelocity = 0.0f;
	bool bRndRotation = false, bDoesAnimateColor = false;
	FLinearColor ColorAnimation[5];
	float SizeGrow = 0.0f;
	FVector RndForce = FVector::ZeroVector, Force = FVector::ZeroVector;
	float LengthScale = 0.0f, VelocityScale = 0.0f, MaxParticleSize = 0.0f;
	/** 3 Stretch, 4 HorizontalBillboard, 5 VerticalBillboard, else Billboard. */
	int32 RenderMode = 0;
	int32 TileX = 1, TileY = 1;
	/** Material: the Unity shader name, _TintColor, _MainTex (GameDatabase url, scale, offset). */
	FString Shader;
	FLinearColor Tint = FLinearColor(0.5f, 0.5f, 0.5f, 0.5f);
	FString Texture;
	FVector2D TextureScale = FVector2D(1.0, 1.0), TextureOffset = FVector2D::ZeroVector;
};

class KSPCOREBRIDGE_API FKspFxModels
{
public:
	/** False with a message when the file cannot be read or holds no particle emitter. */
	static bool Load(const FString& Path, const FString& ParentUrl, FKspEffectModel& Out, FString& OutError);
};
