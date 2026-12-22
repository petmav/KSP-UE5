// The older engine effects (WP-UE-16d): core's `fx_*` / ModuleRCS rows and PREFAB_PARTICLE emitters, run through the Shuriken-style
// simulation of KspShuriken.h with the game's own prefab data (GameAssets/fx), drawn as camera facing quads and point lights.
// Nothing here decides what runs: that is core's (kspcore_fx.h). What KSP's own components do to the particles is ported:
// FloatingOrigin.setOffset, SmokeTrailControl, FXFadeByPressure.
#include "KspEffectsView.h"

#include "Components/PointLightComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspShell.h"
#include "KspSim.h"
#include "KspTexture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** KspSkyView.cpp: the sun's directional light. A gamma value of 1 of an unlit particle is a white surface under it. */
	constexpr float SunLux = 10.0f;
	/** The falloff exponent closest to Unity's built-in point light attenuation (1 / (1 + 25 (d/r)^2), zero at the range). */
	constexpr float LightFalloff = 8.0f;
	/** The mesh section grows in steps, so that it is not made again at every change of the particle count. */
	constexpr int32 QuadStep = 64;

	/** ParticleSystem.isPlaying is false again: a one-shot system past its duration with no particle left. */
	bool IsFinished(const FKspLegacySystem& System)
	{
		return !System.Def->bLooping && System.Sim.Time >= System.Def->Duration && System.Sim.Particles.IsEmpty();
	}

	int32 GroupCount(const FString& Groups)
	{
		int32 Commas = 0;
		for (const TCHAR C : Groups)
		{
			Commas += C == TEXT(',') ? 1 : 0;
		}
		return Groups.IsEmpty() ? 0 : Commas + 1;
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
	if (UProceduralMeshComponent* Mesh = System.Mesh.Get())
	{
		Mesh->DestroyComponent();
	}
	if (UPointLightComponent* Light = System.Light.Get())
	{
		Light->DestroyComponent();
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
			System->GroupShifts = GroupCount(Row.Groups);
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
				DrawSystem(World, *System, Frame);
			}
			if (Def->bLight)
			{
				DrawLight(World, *System);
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
		System->GroupShifts = 1;   // EffectBehaviour.OffsetParticles (EffectBehaviour.cs:42)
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
			DrawSystem(World, *System, Frame);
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

	// FloatingOrigin.setOffset moves the game's world (FloatingOrigin.cs:181) and with it the particles, which keeps them in place
	// relative to the body; every list it walks then applies to them. A part's fx groups (FloatingOrigin.cs:219-241, once per group,
	// with velocity x Random.value x deltaTime) or EffectBehaviour.OffsetParticles (:246), and the systems FXPrefab registered
	// (FloatingOrigin.cs:251-275) once more: each shift beyond the first leaves the particle that much behind.
	if (!Frame.bPaused && Fx.ShiftSeconds > 0.0)
	{
		const int32 Shifts = System.GroupShifts + (Def.bFxPrefab ? 1 : 0);
		const FVector Delta = Shifts > 0 ? -double(Shifts - 1) * Fx.WorldShift : Fx.WorldShift;
		System.Sim.Shift(Delta, PartVelocity, Fx.ShiftSeconds * FMath::Max(1, System.GroupShifts), System.GroupShifts > 0);
	}
	System.Sim.Step(Step);
	System.LastLocation = Step.Location;
	System.bHasLast = true;

	// SmokeTrailControl.cs:36, FXFadeByPressure.cs:33
	if (!Frame.bPaused && (Def.bSmokeTrail || Def.bFadeByPressure))
	{
		const float Density = FMath::Clamp((float(Fx.ShipDensity) - Def.FadeEndDensity) / (Def.FadeStartDensity - Def.FadeEndDensity), 0.0f, 1.0f);
		System.bRendererOn = Density > 0.001f;
		UMaterialInstanceDynamic* Material = System.Material.Get();
		if (Material && System.bRendererOn && Def.bSmokeTrail)
		{
			const FLinearColor Tint = Def.bFadeToColor
				? FLinearColor(FMath::Lerp(Def.FadedColor.R, Def.MaxAlpha, Density), FMath::Lerp(Def.FadedColor.G, Def.MaxAlpha, Density),
					  FMath::Lerp(Def.FadedColor.B, Def.MaxAlpha, Density), FMath::Lerp(Def.FadedColor.A, Def.MaxAlpha, Density))
				: FLinearColor(1.0f, 1.0f, 1.0f, FMath::Lerp(0.0f, Def.MaxAlpha, Density));
			Material->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
	}
	++Cost.Systems;
	Cost.Particles += System.Sim.Particles.Num();
	Cost.SimulateMs += (FPlatformTime::Seconds() - Before) * 1000.0;
}

void UKspEffectsView::DrawSystem(UWorld* World, FKspLegacySystem& System, const FKspEffectsFrame& Frame)
{
	const double Before = FPlatformTime::Seconds();
	UProceduralMeshComponent* Mesh = System.Mesh.Get();
	const int32 Count = System.Sim.Particles.Num();
	if (!Mesh && Count == 0)
	{
		return;
	}
	const FKspParticleDef& Def = *System.Def;
	if (!Mesh)
	{
		const TCHAR* Master = Def.Material.Shader.Contains(TEXT("Additive (Soft)")) ? TEXT("M_KspParticleAdditiveSoft")
			: Def.Material.Shader.Contains(TEXT("Additive")) ? TEXT("M_KspParticleAdditive") : TEXT("M_KspParticleAlpha");
		const FString Path = FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Master, Master);
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *Path);
		if (!Parent)
		{
			Warn(Path, FString::Printf(TEXT("%s is missing: run Scripts\\create_materials.ps1"), *Path));
			return;
		}
		if (Def.Material.Texture.IsEmpty())
		{
			Warn(Def.Prefab, FString::Printf(TEXT("prefab %s has no particle texture: nothing is drawn"), *Def.Prefab));
			return;
		}
		TObjectPtr<UTexture2D>& Texture = FxTextures.FindOrAdd(Def.Material.Texture);
		if (!Texture)
		{
			Texture = KspTexture::LoadFile(FPaths::Combine(Library->GetDirectory(), Def.Material.Texture), true, TA_Wrap, TA_Wrap);
		}
		if (!Texture)
		{
			Warn(Def.Material.Texture, FString::Printf(TEXT("particle texture %s cannot be read: nothing is drawn"), *Def.Material.Texture));
			return;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, this);
		Material->SetTextureParameterValue(TEXT("MainTex"), Texture);
		Material->SetVectorParameterValue(TEXT("Tint"), Def.Material.Tint);
		Material->SetScalarParameterValue(TEXT("Gain"), SunLux / UE_PI);
		AActor* Actor = GetHost(World);
		Mesh = NewObject<UProceduralMeshComponent>(Actor);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->bUseAsyncCooking = false;
		Mesh->SetupAttachment(Actor->GetRootComponent());
		Mesh->RegisterComponent();
		Mesh->SetMaterial(0, Material);
		System.Mesh = Mesh;
		System.Material = Material;
		System.MeshQuads = 0;
	}
	Mesh->SetVisibility(!Frame.bHidden && System.bRendererOn && Count > 0);
	if (Count == 0 || !System.bRendererOn || Frame.bHidden)
	{
		Cost.DrawMs += (FPlatformTime::Seconds() - Before) * 1000.0;
		return;
	}

	const int32 Capacity = FMath::Max(System.MeshQuads, FMath::DivideAndRoundUp(Count, QuadStep) * QuadStep);
	TArray<FVector> Vertices;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	Vertices.SetNumUninitialized(Capacity * 4);
	UVs.SetNumZeroed(Capacity * 4);
	Colors.SetNumZeroed(Capacity * 4);

	const FVector Base = System.Location;
	const FVector Eye = Frame.Camera.GetLocation();
	const FVector ViewRight = Frame.Camera.GetRotation().GetRightVector(), ViewUp = Frame.Camera.GetRotation().GetUpVector();
	const double SizePerDistance = double(Def.MaxParticleSize) * 2.0 * FMath::Tan(FMath::DegreesToRadians(Frame.VerticalFovDegrees) * 0.5);

	// back to front for the systems that sort by distance
	TArray<TPair<double, int32>> Order;
	Order.Reserve(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector Centre = System.Sim.PositionOf(System.Sim.Particles[I], System.Step) - Frame.Origin;
		Order.Emplace(Def.SortMode == 1 ? -FVector::DistSquared(Eye, Centre) : 0.0, I);
	}
	if (Def.SortMode == 1)
	{
		Order.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	}
	const FVector2D Cell(1.0 / Def.TilesX, 1.0 / Def.TilesY);
	const FVector2D Corner[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	for (int32 Q = 0; Q < Count; ++Q)
	{
		const FKspShurikenParticle& P = System.Sim.Particles[Order[Q].Value];
		const FVector Centre = System.Sim.PositionOf(P, System.Step) - Frame.Origin;
		FVector2D Size = System.Sim.SizeOf(P, System.Step.Scale) * FKspAxis::CmPerMetre;
		if (Def.MaxParticleSize > 0.0f)
		{
			const double Limit = SizePerDistance * FVector::Dist(Eye, Centre);
			const double Largest = FMath::Max(Size.X, Size.Y);
			if (Largest > Limit)
			{
				Size *= Limit / Largest;
			}
		}
		double Sine = 0.0, Cosine = 1.0;
		FMath::SinCos(&Sine, &Cosine, double(P.Rotation));
		// positive rotation turns the billboard clockwise on the screen
		const FVector Right = (ViewRight * Cosine - ViewUp * Sine) * (0.5 * Size.X);
		const FVector Top = (ViewUp * Cosine + ViewRight * Sine) * (0.5 * Size.Y);
		const FVector C = Centre - Base;
		Vertices[4 * Q] = C - Right - Top;
		Vertices[4 * Q + 1] = C + Right - Top;
		Vertices[4 * Q + 2] = C + Right + Top;
		Vertices[4 * Q + 3] = C - Right + Top;
		// the sheet's frames run left to right from the top row; v = 0 is the bottom, as Unity's
		const int32 Tile = System.Sim.FrameOf(P);
		const FVector2D Origin((Tile % Def.TilesX) * Cell.X, 1.0 - (Tile / Def.TilesX + 1) * Cell.Y);
		const FLinearColor Color = System.Sim.ColorOf(P);
		for (int32 V = 0; V < 4; ++V)
		{
			UVs[4 * Q + V] = (Origin + Corner[V] * Cell) * Def.Material.Scale + Def.Material.Offset;
			Colors[4 * Q + V] = Color;
		}
	}
	// the rest of the section: quads of no visible size and no opacity
	for (int32 Q = Count; Q < Capacity; ++Q)
	{
		Vertices[4 * Q] = FVector::ZeroVector;
		Vertices[4 * Q + 1] = FVector(0.0, 0.01, 0.0);
		Vertices[4 * Q + 2] = FVector(0.0, 0.01, 0.01);
		Vertices[4 * Q + 3] = FVector(0.0, 0.0, 0.01);
	}
	Mesh->SetWorldLocation(Base);
	if (Capacity != System.MeshQuads)
	{
		TArray<int32> Triangles;
		Triangles.Reserve(Capacity * 6);
		for (int32 Q = 0; Q < Capacity; ++Q)
		{
			const int32 B = 4 * Q;
			Triangles.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
		}
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, TArray<FVector>(), UVs, Colors, TArray<FProcMeshTangent>(), false, false);
		System.MeshQuads = Capacity;
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(0, Vertices, TArray<FVector>(), UVs, Colors, TArray<FProcMeshTangent>(), false);
	}
	Cost.DrawMs += (FPlatformTime::Seconds() - Before) * 1000.0;
}

void UKspEffectsView::DrawLight(UWorld* World, FKspLegacySystem& System)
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
		Light->LightFalloffExponent = LightFalloff;
		Light->AttenuationRadius = float(Def.LightRange * FKspAxis::CmPerMetre);
		// the colour's bytes are the game's gamma values
		Light->LightColor = Def.LightColor.ToFColor(false);
		Light->SetupAttachment(Actor->GetRootComponent());
		Light->RegisterComponent();
		System.Light = Light;
	}
	Light->SetWorldLocation(System.Location);
	// Unity's intensity 1 is what KSP's sun gives a surface facing it; here that is SunLux
	Light->SetIntensity(System.LightIntensity * SunLux);
	Light->SetVisibility(System.bLightOn && System.LightIntensity > 0.0f);
}
