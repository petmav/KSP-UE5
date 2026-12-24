// The older engine effects (WP-UE-16d): core's `fx_*` / ModuleRCS rows and PREFAB_PARTICLE emitters, run through the Shuriken-style
// simulation of KspShuriken.h with the game's own prefab data (GameAssets/fx), and their point lights. KspEffectsDraw.cpp draws them.
// Nothing here decides what runs: that is core's (kspcore_fx.h). What KSP's own components do to the particles is ported:
// FloatingOrigin.setOffset, SmokeTrailControl, FXFadeByPressure.
#include "KspEffectsView.h"

#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspShell.h"
#include "KspSim.h"
#include "Misc/Paths.h"

namespace
{
	/** KspSkyView.cpp: the sun's directional light, what a surface facing it gets from Unity's intensity 1. */
	constexpr float LightLux = 10.0f;
	/**
	 * The game adds a point light's display values to those of the sun; Unreal adds light. One setting cannot give both a lit surface and a
	 * dark one the game's picture, so it follows the sunlight (mean error in display values for the blue flames' light, 0.54, along its range):
	 *   in the sun (surface at 0.7):  exponent 8 and I: 0.026    exponent 17.6 and I ^ 2.2: 0.087
	 *   in the dark (surface at 0):   exponent 8 and I: 0.177    exponent 17.6 and I ^ 2.2: 0.044
	 * 8 is the falloff exponent closest to Unity's attenuation (1 / (1 + 25 (d/r)^2), zero at the range), 17.6 = 8 * 2.2.
	 */
	constexpr float LightFalloff = 8.0f;
	constexpr float DisplayGamma = 2.2f;

	/** ParticleSystem.isPlaying is false again: a one-shot system past its duration with no particle left. */
	bool IsFinished(const FKspLegacySystem& System)
	{
		return !System.Def->bLooping && System.Sim.Time >= System.Def->Duration && System.Sim.Particles.IsEmpty();
	}
}

bool UKspEffectsView::LoadLibrary()
{
	if (!bLibraryTried)
	{
		bLibraryTried = true;
		const FString Dir = AssetDir.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"))) : AssetDir;
		const FString File = FPaths::Combine(Dir, TEXT("fx"), TEXT("particles.json"));
		TUniquePtr<FKspParticleLibrary> Loaded = MakeUnique<FKspParticleLibrary>();
		FString Error;
		if (Loaded->Load(File, Error))
		{
			Library = MoveTemp(Loaded);
			for (const TUniquePtr<FKspParticleDef>& Def : Library->All())
			{
				if (!Def->Ignored.IsEmpty())
				{
					UE_LOG(LogKspShell, Log, TEXT("effects: %s '%s': not simulated: %s"), *Def->Prefab, *Def->Path, *FString::Join(Def->Ignored, TEXT(", ")));
				}
			}
		}
		else
		{
			Warn(File, FString::Printf(TEXT("particle prefabs %s: %s: the older engine effects are not drawn (ue5/Tools/extract_fx_particles.py)"), *File, *Error));
		}
	}
	return Library.IsValid();
}

void UKspEffectsView::Destroy(FKspLegacySystem& System)
{
	if (UPointLightComponent* Light = System.Light.Get())
	{
		Light->DestroyComponent();
	}
}

void UKspEffectsView::UpdateGuests(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame)
{
	TSet<uint64> Seen;
	for (const FKspGuestSystem& Guest : Frame.Guests)
	{
		if (!Guest.Def || !Guest.Def->bSystem)
		{
			continue;
		}
		const uint64 Key = KeyOf(Guest.PartId, Guest.Id);
		Seen.Add(Key);
		FKspLegacySystem* System = GuestMap.Find(Key);
		if (!System || System->Def != Guest.Def)
		{
			System = &GuestMap.Emplace(Key);
			System->PartId = Guest.PartId;
			System->Id = Guest.Id;
			System->Def = Guest.Def;
			System->Directory = Guest.Directory;
			System->Tint = Guest.Def->Material.Tint;
			System->Sim.Init(Guest.Def, HashCombine(Guest.PartId, Guest.Id));
		}
		System->Location = Guest.Location;
		System->Rotation = Guest.Rotation;
		System->Scale = Guest.Scale;
		if (Guest.bEmit && !System->bEmitting)
		{
			System->Sim.Restart();
		}
		System->bEmitting = Guest.bEmit;
		FKspShurikenStep& Step = System->Step;
		Step.bSizes = Guest.bEmit;
		Step.SizeMin = Guest.SizeMin;
		Step.SizeMax = Guest.SizeMax;
		Step.LifetimeMin = Guest.LifetimeMin;
		Step.LifetimeMax = Guest.LifetimeMax;
		RunSystem(*System, Frame, Fx, Guest.Velocity);
		if (World)
		{
			DrawSystem(*System, Frame);
		}
	}
	for (auto It = GuestMap.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	if (World)
	{
		for (const FKspGuestGlow& Glow : Frame.Glows)
		{
			DrawGlow(Glow, Frame);
		}
	}
}

void UKspEffectsView::UpdateLegacy(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, FKspNodeFinder FindNode)
{
	Cost.SimulateMs = Cost.DrawMs = 0.0;
	Cost.Particles = Cost.Systems = 0;
	if (!LoadLibrary())
	{
		return;
	}
	++Cost.Frames;

	// the velocity of every part that has a system, body relative
	TMap<uint32, FVector> Positions, Velocities;
	auto PartVelocity = [this, &Positions, &Velocities, &Frame, &FindNode](uint32 PartId)
	{
		if (const FVector* Known = Velocities.Find(PartId))
		{
			return *Known;
		}
		FVector Velocity = FVector::ZeroVector;
		FTransform Part;
		bool bUnused = false;
		if (FindNode(PartId, INDEX_NONE, Part, bUnused))
		{
			const FVector Position = Part.GetLocation() + Frame.Origin;
			if (const FVector* Last = LegacyPartPositions.Find(PartId))
			{
				if (Frame.Dt > 0.0f && !Frame.bPaused && LegacySerial == Frame.FrameChangeSerial)
				{
					Velocity = (Position - *Last) / Frame.Dt;
				}
			}
			Positions.Add(PartId, Position);
		}
		Velocities.Add(PartId, Velocity);
		return Velocity;
	};

	// puts the object at its node; false when its part is not presented or the node is hidden
	auto Place = [&FindNode](FKspLegacySystem& System, int32 Node, const FTransform& Local, bool bPlaced)
	{
		FTransform On;
		bool bShown = false;
		if (!FindNode(System.PartId, Node, On, bShown))
		{
			return false;
		}
		System.Location = On.TransformPosition(Local.GetLocation());
		System.Rotation = (On.GetRotation() * Local.GetRotation()).GetNormalized();
		// scalingMode Local: only the object's own localScale. AutoPlaceFXGroup parents with the world scale kept, so it is the world
		// scale (core's, when PLACED) divided by the parent's; a child object keeps the prefab's own.
		FVector Own = FKspAxis::DirectionToUnity(Local.GetScale3D());
		if (bPlaced)
		{
			const FVector Parent = FKspAxis::DirectionToUnity(On.GetScale3D());
			Own = FVector(Own.X / FMath::Max(1e-6, FMath::Abs(Parent.X)), Own.Y / FMath::Max(1e-6, FMath::Abs(Parent.Y)),
				Own.Z / FMath::Max(1e-6, FMath::Abs(Parent.Z)));
		}
		System.Scale = Own;
		return bShown;
	};

	TSet<uint64> SeenLegacy, SeenPrefab;
	for (const FKspFxLegacy& Row : Fx.Legacy)
	{
		// a clone KSP leaves at the scene root is not on the part and never drawn
		if (Row.Flags & KspFxLegacyFlag::Detached)
		{
			continue;
		}
		if (!(Row.Flags & KspFxLegacyFlag::Resolved))
		{
			Warn(Row.Prefab, FString::Printf(TEXT("core has no data of prefab %s (particles.json below the game's extraction root): nothing is drawn"), *Row.Prefab));
			continue;
		}
		const FKspParticleDef* Def = Library->Find(Row.Prefab, Row.ObjectPath);
		if (!Def || !(Def->bSystem || Def->bLight))
		{
			Warn(Row.Prefab + TEXT("|") + Row.ObjectPath, FString::Printf(TEXT("object '%s' of prefab %s is not in particles.json"), *Row.ObjectPath, *Row.Prefab));
			continue;
		}
		const uint64 Key = KeyOf(Row.PartId, Row.ObjectId);
		SeenLegacy.Add(Key);
		FKspLegacySystem* System = LegacyMap.Find(Key);
		const bool bNew = !System || System->Def != Def;
		if (bNew)
		{
			if (System)
			{
				Destroy(*System);
			}
			System = &LegacyMap.Add(Key);
			System->PartId = Row.PartId;
			System->Id = Row.ObjectId;
			System->Def = Def;
			System->Plays = Row.Plays;
			System->Tint = Def->Material.Tint;
			System->Sim.Init(Def, HashCombine(Row.PartId, Row.ObjectId));
		}
		const bool bShown = Place(*System, Row.Node, Row.Local, (Row.Flags & KspFxLegacyFlag::Placed) != 0);
		if (!Def->Path.IsEmpty())
		{
			System->Scale = Def->Scale;
		}
		const bool bVisible = bShown && !(Row.Flags & KspFxLegacyFlag::NodeHidden);
		if (Def->bLight)
		{
			System->bLightOn = bVisible && (Row.Flags & KspFxLegacyFlag::Enabled) != 0;
			System->LightIntensity = Row.Intensity;
		}
		if (Def->bSystem)
		{
			bool bRestart = !bNew && Row.Plays != System->Plays;
			for (const FKspFxEvent& Event : Fx.Events)
			{
				bRestart = bRestart || (Event.Kind == KspFxEventKind::LegacyPlay && Event.PartId == Row.PartId && Event.SourceId == Row.ObjectId);
			}
			const bool bEmit = bVisible && (Row.Flags & KspFxLegacyFlag::Playing) != 0;
			// Play() starts the system's time again after Stop(), or once a one-shot system has finished; on a playing system it does
			// nothing (KSP calls it at every setActive(true), FXGroup.cs:147)
			if ((bEmit && !System->bEmitting) || (bRestart && IsFinished(*System)))
			{
				System->Sim.Restart();
			}
			System->bEmitting = bEmit;
			System->Plays = Row.Plays;
			FKspShurikenStep& Step = System->Step;
			Step.bSizes = (Row.Flags & KspFxLegacyFlag::SizesWritten) != 0;
			Step.SizeMin = Row.StartSizeMin;
			Step.SizeMax = Row.StartSizeMax;
			Step.LifetimeMin = Row.StartLifetimeMin;
			Step.LifetimeMax = Row.StartLifetimeMax;
			RunSystem(*System, Frame, Fx, PartVelocity(Row.PartId));
		}
		if (World)
		{
			if (Def->bSystem)
			{
				DrawSystem(*System, Frame);
			}
			if (Def->bLight)
			{
				DrawLight(World, *System, Frame.SunFactor);
			}
		}
	}

	for (const FKspFxEmitter& Row : Fx.Emitters)
	{
		if (!(Row.Flags & KspFxEmitterFlag::Prefab))
		{
			continue;
		}
		const FKspParticleDef* Def = Library->FindFirstSystem(Row.Model);
		if (!Def)
		{
			Warn(Row.Model, FString::Printf(TEXT("prefab %s (effect %s) is not in particles.json: nothing is drawn"), *Row.Model, *Row.Effect));
			continue;
		}
		const uint64 Key = KeyOf(Row.PartId, Row.Id);
		SeenPrefab.Add(Key);
		FKspLegacySystem* System = PrefabMap.Find(Key);
		if (!System)
		{
			System = &PrefabMap.Add(Key);
			System->PartId = Row.PartId;
			System->Id = Row.Id;
			System->bPrefabEffect = true;
			System->Def = Def;
			System->Tint = Def->Material.Tint;
			System->Sim.Init(Def, HashCombine(Row.PartId, Row.Id));
		}
		const bool bShown = Place(*System, Row.Node, Row.Local, false) && !(Row.Flags & KspFxEmitterFlag::NodeHidden);
		// PrefabParticleFX.cs:100: localScale = prefab scale x the effect's localScale
		System->Scale *= Def->Scale;
		bool bRestart = false;
		for (const FKspFxEvent& Event : Fx.Events)
		{
			bRestart = bRestart || (Event.Kind == KspFxEventKind::ParticlePlay && Event.PartId == Row.PartId && Event.Effect == Row.Effect &&
				(Event.EmitterIndex == INDEX_NONE || Event.EmitterIndex == Row.Index));
		}
		const bool bEmit = bShown && (Row.Flags & KspFxEmitterFlag::Playing) != 0;
		if ((bEmit && !System->bEmitting) || (bRestart && IsFinished(*System)))
		{
			System->Sim.Restart();
		}
		System->bEmitting = bEmit || (bRestart && bShown);
		FKspShurikenStep& Step = System->Step;
		const bool bResolved = (Row.Flags & KspFxEmitterFlag::Resolved) != 0;
		const bool bBurst = (Row.Flags & KspFxEmitterFlag::Burst) != 0;
		Step.bRate = bResolved && !bBurst;
		Step.Rate = float(Row.MaxEmission);
		Step.bBurstCounts = bResolved && bBurst;
		Step.BurstMin = float(Row.MinEmission);
		Step.BurstMax = float(Row.MaxEmission);
		Step.bLifetime = bResolved;
		Step.LifetimeMin = Row.MinEnergy;
		Step.LifetimeMax = Row.MaxEnergy;
		Step.bVelocity = bResolved;
		Step.VelocityOverride = Row.LocalVelocity;
		RunSystem(*System, Frame, Fx, PartVelocity(Row.PartId));
		if (World)
		{
			DrawSystem(*System, Frame);
		}
	}

	// KSP destroys the objects with their part, live particles included
	for (auto It = LegacyMap.CreateIterator(); It; ++It)
	{
		if (!SeenLegacy.Contains(It.Key()))
		{
			Destroy(It.Value());
			It.RemoveCurrent();
		}
	}
	for (auto It = PrefabMap.CreateIterator(); It; ++It)
	{
		if (!SeenPrefab.Contains(It.Key()))
		{
			Destroy(It.Value());
			It.RemoveCurrent();
		}
	}
	LegacyPartPositions = MoveTemp(Positions);
	LegacySerial = Frame.FrameChangeSerial;
	Cost.TotalSimulateMs += Cost.SimulateMs;
	Cost.TotalDrawMs += Cost.DrawMs;
}

void UKspEffectsView::RunSystem(FKspLegacySystem& System, const FKspEffectsFrame& Frame, const FKspFxFrame& Fx, const FVector& PartVelocity)
{
	const double Before = FPlatformTime::Seconds();
	const FKspParticleDef& Def = *System.Def;
	FKspShurikenStep& Step = System.Step;
	Step.Location = System.Location + Frame.Origin;
	Step.Rotation = System.Rotation;
	Step.Scale = System.Scale;
	Step.Velocity = PartVelocity;
	Step.Up = Step.Location.GetSafeNormal();
	Step.PreviousLocation = System.bHasLast && LegacySerial == Frame.FrameChangeSerial ? System.LastLocation : Step.Location;
	Step.Dt = Frame.bPaused ? 0.0f : Frame.Dt;
	Step.bEmit = System.bEmitting;

	// Positions are relative to the body, so the game's origin shifts do not show: FloatingOrigin.setOffset moves the bodies and, for a system
	// that FXPrefab registered (every fx_smokeTrail_*), the particles by the same amount (FloatingOrigin.cs:251-275). Its loop over the parts'
	// fx groups (:219-241) and EffectBehaviour.OffsetParticles (EffectBehaviour.cs:46-82) change a copy of the particle, a struct, and never
	// store it: they move nothing.
	System.Sim.Step(Step);
	System.LastLocation = Step.Location;
	System.bHasLast = true;

	// SmokeTrailControl.cs:36, FXFadeByPressure.cs:33
	if (!Frame.bPaused && (Def.bSmokeTrail || Def.bFadeByPressure))
	{
		const float Density = FMath::Clamp((float(Fx.ShipDensity) - Def.FadeEndDensity) / (Def.FadeStartDensity - Def.FadeEndDensity), 0.0f, 1.0f);
		System.bRendererOn = Density > 0.001f;
		if (System.bRendererOn && Def.bSmokeTrail)
		{
			System.Tint = Def.bFadeToColor
				? FLinearColor(FMath::Lerp(Def.FadedColor.R, Def.MaxAlpha, Density), FMath::Lerp(Def.FadedColor.G, Def.MaxAlpha, Density),
					  FMath::Lerp(Def.FadedColor.B, Def.MaxAlpha, Density), FMath::Lerp(Def.FadedColor.A, Def.MaxAlpha, Density))
				: FLinearColor(1.0f, 1.0f, 1.0f, FMath::Lerp(0.0f, Def.MaxAlpha, Density));
		}
	}
	++Cost.Systems;
	Cost.Particles += System.Sim.Particles.Num();
	Cost.SimulateMs += (FPlatformTime::Seconds() - Before) * 1000.0;
}

void UKspEffectsView::DrawLight(UWorld* World, FKspLegacySystem& System, float SunFactor)
{
	const FKspParticleDef& Def = *System.Def;
	UPointLightComponent* Light = System.Light.Get();
	if (!Light)
	{
		AActor* Actor = GetHost(World);
		Light = NewObject<UPointLightComponent>(Actor);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(false);
		Light->bUseInverseSquaredFalloff = false;
		Light->AttenuationRadius = float(Def.LightRange * FKspAxis::CmPerMetre);
		// the colour's bytes are the game's gamma values
		Light->LightColor = Def.LightColor.ToFColor(false);
		Light->SetupAttachment(Actor->GetRootComponent());
		Light->RegisterComponent();
		System.Light = Light;
	}
	Light->SetWorldLocation(System.Location);
	Light->SetLightFalloffExponent(FMath::Lerp(LightFalloff * DisplayGamma, LightFalloff, SunFactor));
	Light->SetIntensity(FMath::Lerp(FMath::Pow(System.LightIntensity, DisplayGamma), System.LightIntensity, SunFactor) * LightLux);
	Light->SetVisibility(System.bLightOn && System.LightIntensity > 0.0f);
}
