// The particle half of WP-UE-16b. The simulation is KSPParticleEmitter.cs (Update, EmitParticle, SetupProperties) on the CPU; the
// game hands its particles to Unity's ParticleSystem, whose integration and billboards are done here. Units: the emitter's values are
// Unity metres in Unity axes; positions are converted to UE when they leave the emitter's frame.
#include "KspEffectsView.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspPartAssets.h"
#include "KspShell.h"
#include "KspSim.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** ParticleSystem.MainModule.maxParticles, which the game leaves at Unity's default. */
	constexpr int32 MaxParticles = 1000;
	/** Krakensbane.MaxV (Krakensbane.cs:7): above it the game's world frame moves with the active vessel. */
	constexpr double FrameVelocityThreshold = 500.0;   // cm/s

	/** UnityEngine.Random.Range(-half, half). */
	float Within(FRandomStream& R, double Half)
	{
		return R.FRandRange(float(-Half), float(Half));
	}

	FVector RandomIn(FRandomStream& R, const FVector& Half)
	{
		const float X = Within(R, Half.X), Y = Within(R, Half.Y), Z = Within(R, Half.Z);
		return FVector(X, Y, Z);
	}

	FVector InsideUnitSphere(FRandomStream& R)
	{
		return FVector(R.VRand()) * FMath::Pow(R.FRand(), 1.0f / 3.0f);
	}

	/** KSPParticleEmitter.cs:327, the position of the emission shape. */
	FVector ShapePoint(const FKspEffectModel& M, FRandomStream& R)
	{
		switch (EKspParticleShape(M.Shape))
		{
		case EKspParticleShape::Ellipsoid:
			return InsideUnitSphere(R) * M.Shape3D;
		case EKspParticleShape::Ellipse:
		{
			const double Radius = FMath::Sqrt(R.FRand()), Angle = R.FRandRange(0.0f, UE_TWO_PI);
			return FVector(Radius * FMath::Cos(Angle) * M.Shape2D.X, 0.0, Radius * FMath::Sin(Angle) * M.Shape2D.Y);
		}
		case EKspParticleShape::Sphere:
			return InsideUnitSphere(R) * M.Shape1D;
		case EKspParticleShape::Ring:
		{
			const float Angle = R.FRandRange(0.0f, UE_TWO_PI);
			return FVector(FMath::Sin(Angle) * M.Shape2D.X, 0.0, FMath::Cos(Angle) * M.Shape2D.Y);
		}
		case EKspParticleShape::Cuboid:
			return RandomIn(R, M.Shape3D);
		case EKspParticleShape::Plane:
			return FVector(Within(R, M.Shape2D.X), 0.0, Within(R, M.Shape2D.Y));
		case EKspParticleShape::Line:
			return FVector(Within(R, M.Shape1D) * 0.5f, 0.0, 0.0);
		default:
			return FVector::ZeroVector;
		}
	}

	/** The colour gradient of KSPParticleEmitter.SetupProperties: five keys at 0, .25, .5, .75, 1. */
	FLinearColor Gradient(const FKspEffectModel& M, float T)
	{
		const float X = FMath::Clamp(T, 0.0f, 1.0f) * 4.0f;
		const int32 K = FMath::Min(3, int32(X));
		return FMath::Lerp(M.ColorAnimation[K], M.ColorAnimation[K + 1], X - K);
	}
}

void UKspEffectsView::Warn(const FString& Key, const FString& Text)
{
	bool bSeen = false;
	Missing.Add(Key, &bSeen);
	if (!bSeen)
	{
		UE_LOG(LogKspShell, Warning, TEXT("effects: %s"), *Text);
	}
}

AActor* UKspEffectsView::GetHost(UWorld* World)
{
	if (!IsValid(Host))
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		Host = World->SpawnActor<AActor>(Params);
		USceneComponent* Root = NewObject<USceneComponent>(Host, TEXT("Effects"));
		Root->SetMobility(EComponentMobility::Movable);
		Host->SetRootComponent(Root);
		Root->RegisterComponent();
	}
	return Host;
}

void UKspEffectsView::Reset()
{
	if (IsValid(Host))
	{
		Host->Destroy();
		Host = nullptr;
	}
	PlumeMap.Reset();
	LegacyMap.Reset();
	PrefabMap.Reset();
	VoiceMap.Reset();
	PartPositions.Reset();
	OneShots.Reset();
	Held.Reset();
	bHasLastCom = false;
}

void UKspEffectsView::Update(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, UKspPartAssets& Assets, FKspNodeFinder FindNode)
{
	Time += Frame.bPaused ? 0.0f : Frame.Dt;
	const double Before = FPlatformTime::Seconds();
	UpdatePlumes(World, Fx, Frame, Assets, FindNode);
	Cost.PlumeMs = (FPlatformTime::Seconds() - Before) * 1000.0;
	Cost.TotalPlumeMs += Cost.PlumeMs;
	UpdateLegacy(World, Fx, Frame, FindNode);
	UpdateVoices(World, Fx, Frame, FindNode);
}

const FKspEffectModel* UKspEffectsView::GetModel(const FKspFxEmitter& State)
{
	const FString Key = State.ModelFile.IsEmpty() ? State.Model : State.ModelFile;
	if (const TUniquePtr<FKspEffectModel>* Found = Models.Find(Key))
	{
		return Found->Get();
	}
	TUniquePtr<FKspEffectModel>& Slot = Models.Add(Key);
	if (State.ModelFile.IsEmpty())
	{
		if (StandInModel)
		{
			Slot = MakeUnique<FKspEffectModel>(*StandInModel);
			return Slot.Get();
		}
		Warn(Key, FString::Printf(TEXT("effect model '%s' (effect %s) is not in the game data: nothing is drawn"), *State.Model, *State.Effect));
		return nullptr;
	}
	TUniquePtr<FKspEffectModel> Model = MakeUnique<FKspEffectModel>();
	FString Error;
	if (!FKspFxModels::Load(State.ModelFile, FPaths::GetPath(State.Model), *Model, Error))
	{
		if (StandInModel)
		{
			Slot = MakeUnique<FKspEffectModel>(*StandInModel);
			return Slot.Get();
		}
		Warn(Key, FString::Printf(TEXT("effect model %s: %s: nothing is drawn"), *State.ModelFile, *Error));
		return nullptr;
	}
	Slot = MoveTemp(Model);
	return Slot.Get();
}

void UKspEffectsView::UpdatePlumes(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, UKspPartAssets& Assets, FKspNodeFinder FindNode)
{
	// the game's world frame (Krakensbane): measured from the active vessel, as the snapshot carries no frame velocity
	FVector FrameVelocity = FVector::ZeroVector;
	if (bHasLastCom && LastSerial == Frame.FrameChangeSerial && Frame.Dt > 0.0f && !Frame.bPaused)
	{
		const FVector Velocity = (Frame.VesselCom - LastCom) / Frame.Dt;
		if (Velocity.SizeSquared() > FrameVelocityThreshold * FrameVelocityThreshold)
		{
			FrameVelocity = Velocity;
		}
	}
	LastCom = Frame.VesselCom;
	LastSerial = Frame.FrameChangeSerial;
	bHasLastCom = true;

	TSet<uint64> Seen;
	TMap<uint32, FVector> Positions, PartVelocities;
	for (const FKspFxEmitter& State : Fx.Emitters)
	{
		if (State.Flags & KspFxEmitterFlag::Prefab)
		{
			continue;   // PREFAB_PARTICLE: a Unity ParticleSystem, not a KSPParticleEmitter (KspEffectsLegacy.cpp)
		}
		const uint64 Key = KeyOf(State.PartId, State.Id);
		Seen.Add(Key);
		FKspPlume* Plume = PlumeMap.Find(Key);
		if (!Plume)
		{
			Plume = &PlumeMap.Add(Key);
			Plume->Random.Initialize(int32(HashCombine(State.PartId, State.Id)));
		}
		Plume->State = State;
		Plume->Model = GetModel(State);
		if (StandInModel && Plume->Model && (State.Flags & KspFxEmitterFlag::Resolved) == 0)
		{
			Plume->State.MinEmission = Plume->Model->MinEmission;
			Plume->State.MaxEmission = Plume->Model->MaxEmission;
			Plume->State.MinEnergy = Plume->Model->MinEnergy;
			Plume->State.MaxEnergy = Plume->Model->MaxEnergy;
			Plume->State.LocalVelocity = Plume->Model->LocalVelocity;
		}
		Plume->bOrphan = false;
		FTransform Node;
		bool bShown = false;
		const bool bPresent = FindNode(State.PartId, State.Node, Node, bShown);
		if (bPresent)
		{
			// KSP parents the effect model to the node (ModelMultiParticleFX.cs); the chain is the emitter node inside that model
			Plume->Emitter = (Plume->Model ? Plume->Model->Chain : FTransform::Identity) * State.Local * Node;
			Plume->Origin = Frame.Origin;
		}
		Plume->bEmitting = bPresent && bShown && (State.Flags & KspFxEmitterFlag::Emit) != 0 && (State.Flags & KspFxEmitterFlag::NodeHidden) == 0;
		FTransform Part;
		bool bUnused = false;
		if (!Positions.Contains(State.PartId) && FindNode(State.PartId, INDEX_NONE, Part, bUnused))
		{
			const FVector Position = Part.GetLocation() + Frame.Origin;
			const FVector* Last = PartPositions.Find(State.PartId);
			PartVelocities.Add(State.PartId, Last && Frame.Dt > 0.0f && !Frame.bPaused ? (Position - *Last) / Frame.Dt : FVector::ZeroVector);
			Positions.Add(State.PartId, Position);
		}
	}
	PartPositions = MoveTemp(Positions);

	for (auto It = PlumeMap.CreateIterator(); It; ++It)
	{
		FKspPlume& Plume = It.Value();
		if (!Seen.Contains(It.Key()))
		{
			Plume.bOrphan = true;
			Plume.bEmitting = false;
		}
		// an emitter whose part is gone stays where it was in the game's world frame
		Plume.Emitter.AddToTranslation(Plume.Origin - Frame.Origin + (Plume.bOrphan && !Frame.bPaused ? FrameVelocity * Frame.Dt : FVector::ZeroVector));
		Plume.Origin = Frame.Origin;
		if (!Frame.bPaused)
		{
			const FVector* Velocity = PartVelocities.Find(Plume.State.PartId);
			Simulate(Plume, Frame, FrameVelocity, Velocity ? *Velocity : FrameVelocity);
			if (Plume.Model && !Plume.bOrphan)
			{
				for (const FKspFxEvent& Event : Fx.Events)
				{
					// KSPParticleEmitter.Emit (KSPParticleEmitter.cs:409): one burst of Range(minEmission, maxEmission) particles
					if (Event.Kind == KspFxEventKind::Emit && Event.PartId == Plume.State.PartId && Event.Effect == Plume.State.Effect &&
						Event.EmitterIndex == Plume.State.Index)
					{
						const int32 Count = Plume.Random.RandRange(Plume.State.MinEmission, FMath::Max(Plume.State.MinEmission, Plume.State.MaxEmission - 1));
						for (int32 I = 0; I < Count; ++I)
						{
							Spawn(Plume, Frame);
						}
					}
				}
			}
		}
		if (Plume.bOrphan && Plume.Particles.IsEmpty())
		{
			if (UProceduralMeshComponent* Mesh = Plume.Mesh.Get())
			{
				Mesh->DestroyComponent();
			}
			It.RemoveCurrent();
			continue;
		}
		if (World)
		{
			Build(World, Plume, Frame, Assets);
		}
	}
}

/** KSPParticleEmitter.cs:327 EmitParticle. */
void UKspEffectsView::Spawn(FKspPlume& Plume, const FKspEffectsFrame& Frame)
{
	if (!Plume.Model || Plume.Particles.Num() >= MaxParticles)
	{
		return;
	}
	const FKspEffectModel& M = *Plume.Model;
	FRandomStream& R = Plume.Random;
	FKspParticle P;
	FVector Position = ShapePoint(M, R);
	// the effect's speed curve is in the state's localVelocity; the rest of the emitter is the model's
	FVector Velocity = Plume.State.LocalVelocity + RandomIn(R, M.RndVelocity);
	const FVector Force = M.Force + RandomIn(R, M.RndForce * 0.5);
	if (M.bUseWorldSpace)
	{
		const FTransform& E = Plume.Emitter;
		P.Position = E.TransformPosition(FKspAxis::PositionToUe(Position)) + Frame.Origin;
		P.Velocity = E.TransformVectorNoScale(FKspAxis::PositionToUe(Velocity)) + FKspAxis::PositionToUe(M.WorldVelocity);
		P.Force = E.TransformVectorNoScale(FKspAxis::PositionToUe(Force));
		P.Drag = R.FRand();
	}
	else
	{
		P.Position = Position;
		P.Velocity = Velocity + FKspAxis::DirectionToUnity(Plume.Emitter.InverseTransformVectorNoScale(FKspAxis::DirectionToUe(M.WorldVelocity)));
		P.Force = Force;
	}
	P.Rotation = M.bRndRotation ? R.FRand() * 360.0f : 0.0f;
	P.Size = R.FRandRange(M.MinSize, M.MaxSize);
	P.Life = R.FRandRange(Plume.State.MinEnergy, Plume.State.MaxEnergy);
	if (P.Life > 0.0f)
	{
		Plume.Particles.Add(P);
	}
}

/** KSPParticleEmitter.cs:296 Update: age, move, then emit amountPerSec x dt (one more than the whole number, as the game's loop). */
void UKspEffectsView::Simulate(FKspPlume& Plume, const FKspEffectsFrame& Frame, const FVector& FrameVelocity, const FVector& PartVelocity)
{
	const float Dt = Frame.Dt;
	if (Dt <= 0.0f)
	{
		return;
	}
	const bool bWorld = Plume.Model && Plume.Model->bUseWorldSpace;
	const float Spin = Plume.Model ? Plume.Model->AngularVelocity : 0.0f;
	for (int32 I = Plume.Particles.Num() - 1; I >= 0; --I)
	{
		FKspParticle& P = Plume.Particles[I];
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			Plume.Particles.RemoveAtSwap(I);
			continue;
		}
		P.Velocity += P.Force * Dt;
		P.Position += P.Velocity * Dt;
		if (bWorld)
		{
			P.Position += (FrameVelocity - PartVelocity * P.Drag) * (FrameVelocity.IsZero() ? 0.0f : Dt);
		}
		P.Rotation += Spin * Dt;
	}
	if (!Plume.Model || ++Plume.Frames < 2 || !Plume.bEmitting || Plume.State.MaxEmission <= 0)
	{
		return;
	}
	if (Plume.AmountPerSecond == 0.0f)
	{
		Plume.AmountPerSecond = float(Plume.Random.RandRange(Plume.State.MinEmission, FMath::Max(Plume.State.MinEmission, Plume.State.MaxEmission - 1)));
	}
	const float ThisFrame = Plume.AmountPerSecond * Dt + Plume.Overflow;
	if (ThisFrame < 1.0f)
	{
		Plume.Overflow += ThisFrame;
		return;
	}
	Plume.Overflow = 0.0f;
	for (int32 N = int32(ThisFrame); N >= 0; --N)
	{
		Spawn(Plume, Frame);
	}
	Plume.AmountPerSecond = float(Plume.Random.RandRange(Plume.State.MinEmission, FMath::Max(Plume.State.MinEmission, Plume.State.MaxEmission - 1)));
}

void UKspEffectsView::Build(UWorld* World, FKspPlume& Plume, const FKspEffectsFrame& Frame, UKspPartAssets& Assets)
{
	UProceduralMeshComponent* Mesh = Plume.Mesh.Get();
	const int32 Count = Plume.Particles.Num();
	if (!Plume.Model || (!Mesh && Count == 0))
	{
		return;
	}
	const FKspEffectModel& M = *Plume.Model;
	if (!Mesh)
	{
		const bool bAdditive = M.Shader.Contains(TEXT("Additive"));
		const FString Key = M.Texture + (bAdditive ? TEXT("|add|") : TEXT("|blend|")) + M.Tint.ToString();
		TObjectPtr<UMaterialInstanceDynamic>* Found = Materials.Find(Key);
		if (!Found)
		{
			const TCHAR* Path = bAdditive ? TEXT("/Game/Ksp/Materials/M_KspParticleAdditive.M_KspParticleAdditive")
				: TEXT("/Game/Ksp/Materials/M_KspParticleAlpha.M_KspParticleAlpha");
			UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, Path);
			UTexture2D* Texture = Assets.GetTexture(M.Texture, false);
			UMaterialInstanceDynamic* Material = nullptr;
			if (!Master)
			{
				Warn(Path, FString::Printf(TEXT("%s is missing: run Scripts\\create_materials.ps1"), Path));
			}
			else if (!Texture)
			{
				Warn(Key, FString::Printf(TEXT("particle texture '%s' is not in the game data: nothing is drawn"), *M.Texture));
			}
			else
			{
				Material = UMaterialInstanceDynamic::Create(Master, this);
				Material->SetTextureParameterValue(TEXT("MainTex"), Texture);
				Material->SetVectorParameterValue(TEXT("Tint"), M.Tint);
			}
			Found = &Materials.Add(Key, Material);
		}
		if (!*Found)
		{
			return;
		}
		AActor* Actor = GetHost(World);
		Mesh = NewObject<UProceduralMeshComponent>(Actor);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->bUseAsyncCooking = false;
		Mesh->SetupAttachment(Actor->GetRootComponent());
		Mesh->RegisterComponent();
		Mesh->SetMaterial(0, *Found);
		Plume.Mesh = Mesh;
		Plume.MeshQuads = 0;
	}
	Mesh->SetVisibility(!Frame.bHidden && Count > 0);
	if (Count == 0)
	{
		return;
	}
	// quads relative to the component, which sits at the emitter: exactly one per particle (empty quads are refused as degenerate),
	// so the section is made again when the count changes and only updated otherwise
	const bool bCreate = Count != Plume.MeshQuads;
	TArray<FVector> Vertices;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	Vertices.SetNum(Count * 4);
	UVs.SetNum(Count * 4);
	Colors.SetNum(Count * 4);

	const FVector Base = Plume.Emitter.GetLocation();
	const FVector Eye = Frame.Camera.GetLocation();
	const FQuat View = Frame.Camera.GetRotation();
	const FVector Up = (Base + Frame.Origin).GetSafeNormal();
	const double SizePerDistance = double(M.MaxParticleSize) * 2.0 * FMath::Tan(FMath::DegreesToRadians(Frame.VerticalFovDegrees) * 0.5);
	const int32 Tiles = M.TileX * M.TileY;
	for (int32 I = 0; I < Count; ++I)
	{
		const FKspParticle& P = Plume.Particles[I];
		const float T = P.Age / P.Life;
		const FVector Centre = M.bUseWorldSpace ? P.Position - Frame.Origin : Plume.Emitter.TransformPosition(FKspAxis::PositionToUe(P.Position));
		// SizeOverLifetime: an ease-in-out from 1 to (1 + sizeGrow) ^ the middle of the energy range
		const float Grow = M.SizeGrow == 0.0f ? 1.0f
			: FMath::Lerp(1.0f, FMath::Pow(1.0f + M.SizeGrow, 0.5f * (Plume.State.MinEnergy + Plume.State.MaxEnergy)), FMath::SmoothStep(0.0f, 1.0f, T));
		double Size = double(P.Size) * Grow * FKspAxis::CmPerMetre;
		if (M.MaxParticleSize > 0.0f)
		{
			Size = FMath::Min(Size, SizePerDistance * FVector::Dist(Eye, Centre));
		}
		FVector Right = View.GetRightVector(), Top = View.GetUpVector();
		double HalfRight = 0.5 * Size, HalfTop = 0.5 * Size;
		if (M.RenderMode == 3)   // stretched along the velocity
		{
			const FVector Velocity = M.bUseWorldSpace ? P.Velocity : Plume.Emitter.TransformVectorNoScale(FKspAxis::PositionToUe(P.Velocity));
			Top = Velocity.GetSafeNormal();
			Right = FVector::CrossProduct(Top, Centre - Eye).GetSafeNormal();
			HalfTop = 0.5 * (Size * M.LengthScale + Velocity.Size() * M.VelocityScale);
		}
		else
		{
			if (M.RenderMode == 4)   // horizontal billboard: in the plane of the ground
			{
				Up.FindBestAxisVectors(Right, Top);
			}
			else if (M.RenderMode == 5)   // vertical billboard
			{
				Top = Up;
				Right = FVector::CrossProduct(Top, Centre - Eye).GetSafeNormal();
			}
			const FQuat Spin(FVector::CrossProduct(Right, Top).GetSafeNormal(), FMath::DegreesToRadians(P.Rotation));
			Right = Spin.RotateVector(Right);
			Top = Spin.RotateVector(Top);
		}
		const FVector X = Right * HalfRight, Y = Top * HalfTop, C = Centre - Base;
		Vertices[4 * I] = C - X - Y;
		Vertices[4 * I + 1] = C + X - Y;
		Vertices[4 * I + 2] = C + X + Y;
		Vertices[4 * I + 3] = C - X + Y;
		// the sheet's frames run left to right from the top row; v = 0 is the bottom, as Unity's
		const int32 Tile = Tiles > 1 ? FMath::Clamp(int32(T * Tiles), 0, Tiles - 1) : 0;
		const FVector2D Cell(1.0 / M.TileX, 1.0 / M.TileY);
		const FVector2D Origin((Tile % M.TileX) * Cell.X, 1.0 - (Tile / M.TileX + 1) * Cell.Y);
		const FVector2D Corner[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
		FLinearColor Color(M.Color.R, M.Color.G, M.Color.B, M.bDoesAnimateColor ? 1.0f : M.Color.A);
		if (M.bDoesAnimateColor)
		{
			Color *= Gradient(M, T);
		}
		for (int32 V = 0; V < 4; ++V)
		{
			UVs[4 * I + V] = (Origin + Corner[V] * Cell) * M.TextureScale + M.TextureOffset;
			Colors[4 * I + V] = Color;
		}
	}
	Mesh->SetWorldLocation(Base);
	if (bCreate)
	{
		TArray<int32> Triangles;
		Triangles.Reserve(Count * 6);
		for (int32 Q = 0; Q < Count; ++Q)
		{
			const int32 B = 4 * Q;
			Triangles.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
		}
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, TArray<FVector>(), UVs, Colors, TArray<FProcMeshTangent>(), false, false);
		Plume.MeshQuads = Count;
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(0, Vertices, TArray<FVector>(), UVs, Colors, TArray<FProcMeshTangent>(), false);
	}
}
