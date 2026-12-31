// The particle half of WP-UE-16b. The simulation is KSPParticleEmitter.cs (Update, EmitParticle, SetupProperties) on the CPU; the
// game hands its particles to Unity's ParticleSystem, whose integration and billboards are done here. Units: the emitter's values are
// Unity metres in Unity axes; positions are converted to UE when they leave the emitter's frame.
#include "KspEffectsView.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspPartAssets.h"
#include "KspShell.h"
#include "KspSim.h"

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
	GuestMap.Reset();
	VoiceMap.Reset();
	PartPositions.Reset();
	OneShots.Reset();
	Held.Reset();
	bHasLastCom = false;
	List.Reset();
	TextureViews.Reset();
	if (Renderer)
	{
		Renderer->Submit(nullptr);
		Renderer.Reset();
	}
}

void UKspEffectsView::Update(UWorld* World, const FKspFxFrame& Fx, const FKspEffectsFrame& Frame, UKspPartAssets& Assets, FKspNodeFinder FindNode)
{
	Time += Frame.bPaused ? 0.0f : Frame.Dt;
	// the render thread may still read the last list: a new one every frame
	const int32 LastQuads = List ? List->Quads.Num() : 0;
	List = MakeShared<FKspFxDrawList, ESPMode::ThreadSafe>();
	List->Quads.Reserve(LastQuads + 64);
	const double Before = FPlatformTime::Seconds();
	UpdatePlumes(World, Fx, Frame, Assets, FindNode);
	Cost.PlumeMs = (FPlatformTime::Seconds() - Before) * 1000.0;
	Cost.TotalPlumeMs += Cost.PlumeMs;
	for (const FKspLegacySystem* System : Frame.Stepped)
	{
		DrawSystem(*System, Frame);
	}
	UpdateGuests(World, Fx, Frame);   // before the older effects: those end the frame's step (LegacySerial) and start the cost anew
	UpdateLegacy(World, Fx, Frame, FindNode);
	LegacySerial = Frame.FrameChangeSerial;
	Submit(World, Frame);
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
			It.RemoveCurrent();
			continue;
		}
		if (World)
		{
			DrawPlume(Plume, Frame, Assets);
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
		if (bWorld && !FrameVelocity.IsZero())
		{
			// EffectBehaviour.cs:83-118: every shift moves these particles with the bodies, which leaves them where they are over the ground,
			// and back by a random share of the part's motion in that tick
			P.Position -= PartVelocity * (double(Plume.Random.FRand()) * Dt);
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
