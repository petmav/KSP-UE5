#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"

/**
 * The older engine effects (WP-UE-16d): the game's particle prefabs as `ue5/Tools/extract_fx_particles.py` wrote them
 * (`GameAssets/fx/particles.json`) and a CPU simulation after Unity's ParticleSystem (Shuriken) for the modules those 23 prefabs
 * enable. Unity's behaviour is not in the decompile: every rule of the simulation is an assumption about the engine, listed in
 * ue5/STATUS.md "Effects: legacy plumes". Units are the prefab's own: Unity metres and axes, seconds, radians.
 */

struct FKspPsCurveKey
{
	float Time = 0.0f, Value = 0.0f, InSlope = 0.0f, OutSlope = 0.0f;
};

/** UnityEngine.AnimationCurve: cubic Hermite between the keys, clamped outside them, stepped where a slope is infinite. */
struct KSPSHELL_API FKspPsCurve
{
	TArray<FKspPsCurveKey> Keys;
	float Evaluate(float Time) const;
};

/** ParticleSystem.MinMaxCurve. Mode: 0 constant, 1 curve, 2 random between two curves, 3 random between two constants. */
struct KSPSHELL_API FKspPsMinMaxCurve
{
	int32 Mode = 0;
	float Scalar = 0.0f, MinScalar = 0.0f;
	FKspPsCurve Max, Min;
	/** Time: the curve's parameter (0..1). Random: the particle's uniform number for this property. */
	float Evaluate(float Time, float Random) const;
};

/** UnityEngine.Gradient: up to 8 colour and 8 alpha keys, blended linearly (mode 0) or stepped (mode 1). */
struct KSPSHELL_API FKspPsGradient
{
	TArray<TPair<float, FLinearColor>> Colors;
	TArray<TPair<float, float>> Alphas;
	int32 Mode = 0;
	FLinearColor Evaluate(float Time) const;
};

/** ParticleSystem.MinMaxGradient. Mode: 0 colour, 1 gradient, 2 two colours, 3 two gradients, 4 random colour. */
struct KSPSHELL_API FKspPsMinMaxGradient
{
	int32 Mode = 0;
	FLinearColor ColorMin = FLinearColor::White, ColorMax = FLinearColor::White;
	FKspPsGradient Max, Min;
	FLinearColor Evaluate(float Time, float Random) const;
};

struct FKspPsBurst
{
	float Time = 0.0f;
	FKspPsMinMaxCurve Count;
	int32 Cycles = 1;
	float Interval = 0.01f, Probability = 1.0f;
};

/** A material of fx/materials/*.json. */
struct FKspParticleMaterial
{
	FString Shader;
	/** _TintColor; _Color for a shader without one. */
	FLinearColor Tint = FLinearColor(0.5f, 0.5f, 0.5f, 0.5f);
	/** File below fx/, "" when the material has no _MainTex. */
	FString Texture;
	FVector2D Scale = FVector2D(1.0, 1.0), Offset = FVector2D::ZeroVector;
	/** Material.renderQueue; the particle shaders' own is Transparent, 3000. */
	int32 Queue = 3000;
	/** _InvFade: a soft particle fades over 1 / InvFade metres in front of something solid. 0: the material has none. */
	float InvFade = 0.0f;
};

/** One object of a prefab: its ParticleSystem, renderer, scripts and / or Light. */
struct KSPSHELL_API FKspParticleDef
{
	FString Prefab, Path;
	bool bSystem = false, bLight = false;

	// InitialModule and the main settings
	bool bLooping = true, bWorldSpace = false, bPlayOnAwake = false;
	float Duration = 1.0f, SimulationSpeed = 1.0f;
	int32 MaxParticles = 1000;
	FKspPsMinMaxCurve StartLifetime, StartSpeed, StartSize, StartSizeY, StartRotation, Gravity;
	bool bSize3D = false;
	float FlipRotation = 0.0f;
	FKspPsMinMaxGradient StartColor;

	// EmissionModule
	FKspPsMinMaxCurve Rate;
	TArray<FKspPsBurst> Bursts;

	// ShapeModule: 0 sphere, 4 cone (base), 8 cone volume
	int32 Shape = -1;
	float Radius = 0.0f, RadiusThickness = 1.0f, Angle = 0.0f, Length = 0.0f, Arc = 360.0f;
	FVector ShapePosition = FVector::ZeroVector, ShapeScale = FVector::OneVector;
	FQuat ShapeRotation = FQuat::Identity;

	// the over-lifetime modules; a module that is off keeps the neutral values
	bool bColor = false, bSize = false, bSizeSeparate = false, bRotation = false, bVelocity = false, bForce = false, bClamp = false,
		bInherit = false, bUv = false, bRotationBySpeed = false;
	FKspPsMinMaxGradient Color;
	FKspPsMinMaxCurve Size, Rotation, VelocityX, VelocityY, VelocityZ, ForceX, ForceY, ForceZ, Limit, Inherit, FrameOverTime, StartFrame,
		RotationBySpeed;
	float Dampen = 0.0f;
	int32 TilesX = 1, TilesY = 1;

	// renderer
	int32 RenderMode = 0, SortMode = 0;
	float MaxParticleSize = 0.0f;
	FKspParticleMaterial Material;

	// scripts
	bool bFxPrefab = false, bSmokeTrail = false, bFadeByPressure = false, bFadeToColor = false;
	float MaxAlpha = 0.9f, FadeStartDensity = 0.0f, FadeEndDensity = 0.0f;
	FLinearColor FadedColor = FLinearColor(0, 0, 0, 0);

	// the object's own transform scale in the prefab (scalingMode Local reads it)
	FVector Scale = FVector::OneVector;

	// Light
	FLinearColor LightColor = FLinearColor::White;
	float LightRange = 0.0f, LightIntensity = 0.0f;

	/** Names of enabled modules and settings the simulation does not implement. */
	TArray<FString> Ignored;
};

/** particles.json, read once. */
class KSPSHELL_API FKspParticleLibrary
{
public:
	FKspParticleLibrary() = default;
	FKspParticleLibrary(const FKspParticleLibrary&) = delete;
	FKspParticleLibrary& operator=(const FKspParticleLibrary&) = delete;

	/** False with a message when the file cannot be read or has another schema. */
	bool Load(const FString& File, FString& OutError);
	const FKspParticleDef* Find(const FString& Prefab, const FString& Path) const;
	/** A prefab's first particle system (GetComponentInChildren<ParticleSystem>, PrefabParticleFX.cs:92). */
	const FKspParticleDef* FindFirstSystem(const FString& Prefab) const;
	const TArray<TUniquePtr<FKspParticleDef>>& All() const { return Defs; }
	const FString& GetDirectory() const { return Directory; }

private:
	TArray<TUniquePtr<FKspParticleDef>> Defs;
	TMap<FString, const FKspParticleDef*> ByKey;
	FString Directory;
};

struct FKspShurikenParticle
{
	/** Local space: Unity metres in the system's own frame, before its scale. World space: body-relative UE cm. */
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Age = 0.0f, Life = 1.0f;
	/** Start size (Unity metres, before the system's scale). */
	float Size = 0.0f, SizeY = 0.0f;
	float Rotation = 0.0f, Direction = 1.0f;
	FLinearColor Color = FLinearColor::White;
	/** Uniform numbers of this particle for the random-between-two modes. */
	float SizeRandom = 0.0f, RotationRandom = 0.0f, ColorRandom = 0.0f, VelocityRandom = 0.0f, ForceRandomX = 0.0f, ForceRandomY = 0.0f,
		ForceRandomZ = 0.0f, FrameRandom = 0.0f;
};

/** What the simulation needs of the frame. */
struct FKspShurikenStep
{
	float Dt = 0.0f;
	bool bEmit = false;
	/** The system's object: body-relative location (UE cm), world rotation, and its own scale in Unity axes. */
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	FVector Scale = FVector::OneVector;
	/** Its location of the previous step (sub-frame emission); equal to Location when there is none. */
	FVector PreviousLocation = FVector::ZeroVector;
	/** The part's velocity (UE cm/s), and the body's up at the emitter. */
	FVector Velocity = FVector::ZeroVector;
	FVector Up = FVector::UpVector;
	/** Unity Physics.gravity magnitude, m/s^2. */
	float GravityMs2 = 9.81f;

	// what KSP writes into the system (FXGroup.SetPower, PrefabParticleFX.OnEvent)
	bool bSizes = false;
	float SizeMin = 0.0f, SizeMax = 0.0f, LifetimeMin = 0.0f, LifetimeMax = 0.0f;
	bool bLifetime = false;
	bool bRate = false;
	float Rate = 0.0f;
	/** PREFAB bursts (PrefabParticleFX.cs:175): one burst at time 0 with these counts. */
	bool bBurstCounts = false;
	float BurstMin = 0.0f, BurstMax = 0.0f;
	bool bVelocity = false;
	FVector VelocityOverride = FVector::ZeroVector;
	/** >= 0: main.startColor = startColor.color with this alpha (WP-UE-65). */
	float StartAlpha = -1.0f;
};

/** One ParticleSystem instance. */
class KSPSHELL_API FKspShurikenSystem
{
public:
	void Init(const FKspParticleDef* InDef, uint32 Seed);
	const FKspParticleDef& GetDef() const { return *Def; }
	/** ParticleSystem.Play on a stopped system, and KSP's restart: the system time starts again; live particles stay. */
	void Restart();
	void Step(const FKspShurikenStep& In);
	/** SurfaceFX.UpdateParticle (SurfaceFX.cs:256): velocity += push * (remaining life / start lifetime) ^ threshold; push in Unity m/s, in the
	 * system's simulation space. */
	void Push(const FVector& UnityVelocity, float Threshold);
	/** A sub-emitter's particles (WP-UE-72): Count of them born at Where (body-relative UE cm), SystemTime for the curves. */
	void EmitAt(const FKspShurikenStep& In, const FVector& Where, int32 Count);

	/** World position of a particle, body-relative UE cm. */
	FVector PositionOf(const FKspShurikenParticle& P, const FKspShurikenStep& In) const;
	/** Current width and height, Unity metres with the system's scale. */
	FVector2D SizeOf(const FKspShurikenParticle& P, const FVector& Scale) const;
	/** Current colour in the game's gamma space, start colour times colour over lifetime. */
	FLinearColor ColorOf(const FKspShurikenParticle& P) const;
	/** Texture sheet frame, 0 .. tiles - 1. */
	int32 FrameOf(const FKspShurikenParticle& P) const;

	TArray<FKspShurikenParticle> Particles;
	/** System time in simulated seconds since the last Play. */
	float Time = 0.0f;
	bool bWasEmitting = false;
	/** Particles born since Init (tests: compared with rate x emitting time). */
	int64 Born = 0;
	double EmittingSeconds = 0.0;

private:
	void Emit(const FKspShurikenStep& In, float AgeInFrame, float Fraction, float SystemTime);
	void Move(FKspShurikenParticle& P, const FKspShurikenStep& In, float Dt) const;

	const FKspParticleDef* Def = nullptr;
	FRandomStream Random;
	float Accumulator = 0.0f;
};
