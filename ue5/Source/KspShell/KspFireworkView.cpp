// WP-UE-72: see KspFireworkView.h. The particle systems run in the shell's Shuriken-style simulation (KspShuriken.h); what Unity's
// ParticleSystem does beyond it for these prefabs is done here: sub-emitters (birth and death) and a stand-in for the noise module.
#include "KspFireworkView.h"

#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspExtractedMesh.h"
#include "KspFx.h"
#include "KspPartModel.h"
#include "KspRenderAnchor.h"
#include "KspSceneryView.h"
#include "KspShell.h"
#include "KspSim.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace KspFireworks
{
	// ids in the effects view that no part has
	constexpr uint32 SoundIds = 0xFC000000u;
	// XKCDColors.LightGrey (XKCDColors.cs:3638)
	const FLinearColor LightGrey(0.8470588f, 44.0f / 51.0f, 0.8392157f, 1.0f);
	constexpr float SpeedOfSound = 343.2f;   // FireworkFX.cs:54

	FVector Vector3(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return Object->TryGetArrayField(Name, A) && A->Num() >= 3
			? FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber()) : FVector::ZeroVector;
	}
	FQuat Quat(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return Object->TryGetArrayField(Name, A) && A->Num() == 4
			? FQuat((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber(), (*A)[3]->AsNumber()).GetNormalized() : FQuat::Identity;
	}
	bool Lists(const TSharedPtr<FJsonObject>& Fireworks, const TCHAR* List, const FString& Path)
	{
		const TSharedPtr<FJsonObject>* Both = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Paths = nullptr;
		if (!Fireworks || !Fireworks->TryGetObjectField(TEXT("lists"), Both) || !(*Both)->TryGetArrayField(List, Paths))
		{
			return false;
		}
		return Paths->ContainsByPredicate([&Path](const TSharedPtr<FJsonValue>& V) { return V->AsString() == Path; });
	}
	void Constant(FKspPsMinMaxCurve& Curve, float Value)
	{
		Curve.Mode = 0;
		Curve.Scalar = Curve.MinScalar = Value;
	}
	/** MinMaxCurve's multiplier: the serialized scalar (constantMax) takes the value's factor. */
	void Times(FKspPsMinMaxCurve& Curve, float Factor) { Curve.Scalar *= Factor; }
	/** FireworkFXComponent.createColorGradient (FireworkFXComponent.cs): the prefab's keys with the first two colours replaced. */
	void Colours(FKspParticleDef& Def, const FLinearColor& First, const FLinearColor& Second)
	{
		TArray<TPair<float, FLinearColor>>& Keys = Def.Color.Max.Colors;
		if (Keys.Num() > 1)
		{
			Keys[0].Value = First;
			Keys[1].Value = Second;
		}
		else
		{
			Keys = { { 0.0f, First }, { 1.0f, Second } };
		}
		Def.Color.Mode = 1;
		Def.StartColor.Mode = 0;
		Def.StartColor.ColorMin = Def.StartColor.ColorMax = LightGrey;
	}
}

bool UKspFireworkView::Load()
{
	if (bTried)
	{
		return Library.IsValid();
	}
	bTried = true;
	const FString File = FPaths::Combine(AssetDir, TEXT("fx"), TEXT("fireworks.json"));
	FString Text, Error;
	TSharedPtr<FJsonObject> Doc;
	TUniquePtr<FKspParticleLibrary> Loaded = MakeUnique<FKspParticleLibrary>();
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc
		|| !Loaded->Load(File, Error))
	{
		UE_LOG(LogKspShell, Warning, TEXT("fireworks: %s cannot be read (Tools/extract_fireworks.py): shells are not drawn %s"), *File, *Error);
		return false;
	}
	Library = MoveTemp(Loaded);
	const TSharedPtr<FJsonObject> Extras = Doc->GetObjectField(TEXT("fireworks"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Doc->GetObjectField(TEXT("prefabs"))->Values)
	{
		FPrefab& Prefab = Prefabs.Add(FString(Entry.Key));
		const TSharedPtr<FJsonObject>* Own = nullptr;
		if (Extras->TryGetObjectField(Entry.Key, Own))
		{
			Prefab.Fireworks = *Own;
		}
		// the objects are listed parents first: each composes onto its parent's place
		for (const TSharedPtr<FJsonValue>& Value : Entry.Value->AsObject()->GetArrayField(TEXT("objects")))
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			FPrefab::FObject& O = Prefab.Objects.AddDefaulted_GetRef();
			O.Path = Object->GetStringField(TEXT("path"));
			O.Scale = KspFireworks::Vector3(Object, TEXT("scale"));
			if (O.Path.IsEmpty())
			{
				continue;   // the root takes the place and rotation it is given (FireworkFXComponent.ActivateBurstPS)
			}
			int32 Slash = INDEX_NONE;
			const FString ParentPath = O.Path.FindLastChar(TEXT('/'), Slash) ? O.Path.Left(Slash) : FString();
			const FPrefab::FObject* Parent = Prefab.Objects.FindByPredicate([&ParentPath](const FPrefab::FObject& P) { return P.Path == ParentPath; });
			const FVector Local = KspFireworks::Vector3(Object, TEXT("position"));
			const FQuat Turn = KspFireworks::Quat(Object, TEXT("rotation"));
			O.Position = Parent ? Parent->Position + Parent->Rotation.RotateVector(Local * Parent->Scale) : Local;
			O.Rotation = Parent ? Parent->Rotation * Turn : Turn;
		}
	}
	const TSharedPtr<FJsonObject>* Shell = nullptr;
	if (Doc->TryGetObjectField(TEXT("shell"), Shell))
	{
		DopplerIntensity = float((*Shell)->GetNumberField(TEXT("dopplerIntensity")));
		const TSharedPtr<FJsonObject>* Audio = nullptr;
		if ((*Shell)->TryGetObjectField(TEXT("audio"), Audio))
		{
			MaxDistance = float((*Audio)->GetNumberField(TEXT("MaxDistance")));
			for (const TSharedPtr<FJsonValue>& Value : (*Audio)->GetObjectField(TEXT("rolloffCustomCurve"))->GetArrayField(TEXT("m_Curve")))
			{
				const TSharedPtr<FJsonObject> K = Value->AsObject();
				FKspPsCurveKey Key;
				Key.Time = float(K->GetNumberField(TEXT("time")));
				Key.Value = float(K->GetNumberField(TEXT("value")));
				Key.InSlope = float(K->GetNumberField(TEXT("inSlope")));
				Key.OutSlope = float(K->GetNumberField(TEXT("outSlope")));
				RolloffCurve.Keys.Add(Key);
			}
		}
		FString Mesh;
		if ((*Shell)->TryGetStringField(TEXT("mesh"), Mesh))
		{
			ShellMeshFile = FPaths::Combine(AssetDir, TEXT("fx"), Mesh);
			ShellLocal = FTransform(FKspAxis::RotationToUe(KspFireworks::Quat(*Shell, TEXT("rotation"))),
				FKspAxis::PositionToUe(KspFireworks::Vector3(*Shell, TEXT("position"))), FVector::OneVector);
		}
	}
	return true;
}

int32 UKspFireworkView::CountParticles(bool bBurst) const
{
	int32 Count = 0;
	for (const TUniquePtr<FKspFireworkShell>& Shell : Shells)
	{
		for (const TUniquePtr<FKspFireworkSystem>& S : bBurst ? Shell->Burst : Shell->Trail)
		{
			Count += S->System.Sim.Particles.Num();
		}
	}
	return Count;
}

// KSP/FX/Fireworks/FireworkFXComponent.cs configureParticleSystems
void UKspFireworkView::Build(FKspFireworkShell& Shell, const FString& PrefabName, bool bTrail, TArray<TUniquePtr<FKspFireworkSystem>>& Out)
{
	const FPrefab* Prefab = Prefabs.Find(PrefabName);
	if (!Prefab)
	{
		return;
	}
	const FKspFirework& State = Shell.State;
	const FQuat Orientation = State.bRandomOrientation && !bTrail ? FQuat(FRotator(Random.FRandRange(-90.0f, 90.0f), Random.FRandRange(0.0f, 360.0f), Random.FRandRange(0.0f, 360.0f)))
		: FQuat::Identity;
	for (const FPrefab::FObject& Object : Prefab->Objects)
	{
		const FKspParticleDef* Def = Library->Find(PrefabName, Object.Path);
		if (!Def || !Def->bSystem)
		{
			continue;
		}
		TUniquePtr<FKspFireworkSystem> S = MakeUnique<FKspFireworkSystem>();
		S->Def = MakeUnique<FKspParticleDef>(*Def);
		S->Path = Object.Path;
		S->Offset = Object.Position;
		S->LocalRotation = Object.Rotation;
		FKspParticleDef& D = *S->Def;
		const TSharedPtr<FJsonObject>& F = Prefab->Fireworks;
		if (!bTrail)
		{
			D.SimulationSpeed = 1.0f;
			if (KspFireworks::Lists(F, TEXT("burstMainColorParticles"), Object.Path))
			{
				KspFireworks::Colours(D, State.BurstColor[0], State.BurstColor[1]);
			}
			if (KspFireworks::Lists(F, TEXT("burstColor3Particles"), Object.Path))
			{
				D.StartColor.Mode = 0;
				D.StartColor.ColorMin = D.StartColor.ColorMax = State.BurstColor[2];
			}
			if (KspFireworks::Lists(F, TEXT("burstSpreadParticles"), Object.Path))
			{
				KspFireworks::Times(D.StartSpeed, State.BurstSpread);
			}
			if (KspFireworks::Lists(F, TEXT("burstDurationParticles"), Object.Path))
			{
				KspFireworks::Times(D.StartLifetime, State.BurstDuration);
			}
			if (KspFireworks::Lists(F, TEXT("burstFlareSizeParticles"), Object.Path))
			{
				KspFireworks::Times(D.StartSize, State.FlareSize);
			}
			if (State.bRandomOrientation)
			{
				D.ShapeRotation = Orientation;
			}
		}
		else
		{
			if (Object.Path.IsEmpty())
			{
				D.SimulationSpeed = 1.0f;
				const float Life = State.MinTrailLife >= 0.0f && State.MaxTrailLife >= 0.0f
					? FMath::Clamp(State.BurstTime, State.MinTrailLife, State.MaxTrailLife) : State.BurstTime;
				KspFireworks::Constant(D.StartLifetime, Life);
			}
			if (KspFireworks::Lists(F, TEXT("trailMainColorParticles"), Object.Path))
			{
				KspFireworks::Colours(D, State.TrailColor[0], State.TrailColor[1]);
			}
		}
		const TSharedPtr<FJsonObject>* Noise = nullptr;
		const TSharedPtr<FJsonObject>* Own = nullptr;
		if (F && F->TryGetObjectField(TEXT("noise"), Noise) && (*Noise)->TryGetObjectField(Object.Path, Own))
		{
			S->NoiseStrength = float((*Own)->GetNumberField(TEXT("strength")));
			S->NoiseFrequency = float((*Own)->GetNumberField(TEXT("frequency")));
		}
		S->System.Def = &D;
		S->System.Directory = Library->GetDirectory();
		S->System.Tint = D.Material.Tint;
		S->System.Sim.Init(&D, HashCombine(Shell.Id, GetTypeHash(PrefabName + TEXT("/") + Object.Path)));
		Out.Add(MoveTemp(S));
	}
	// the sub-emitters by index; a sub-emitter emits nothing of its own
	const TSharedPtr<FJsonObject>* Subs = nullptr;
	if (!Prefab->Fireworks || !Prefab->Fireworks->TryGetObjectField(TEXT("subEmitters"), Subs))
	{
		return;
	}
	for (TUniquePtr<FKspFireworkSystem>& Parent : Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!(*Subs)->TryGetArrayField(Parent->Path, List))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const FString Path = Value->AsObject()->GetStringField(TEXT("path"));
			const int32 Child = Out.IndexOfByPredicate([&Path](const TUniquePtr<FKspFireworkSystem>& S) { return S->Path == Path; });
			if (Child != INDEX_NONE)
			{
				Out[Child]->bSubEmitter = true;
				Out[Child]->Def->bWorldSpace = true;   // the particles stay where their parent's particle left them
				Parent->Subs.Emplace(Child, int32(Value->AsObject()->GetNumberField(TEXT("type"))));
			}
		}
	}
}

void UKspFireworkView::StepSystems(TArray<TUniquePtr<FKspFireworkSystem>>& Systems, FKspFireworkShell& Shell, bool bEmit,
	const FKspRenderAnchor& Anchor, const FKspFireworkContext& Context, FKspEffectsFrame& Frame, FKspFxFrame& Fx)
{
	const float Dt = Context.bPaused ? 0.0f : Context.Dt;
	const bool bBurst = &Systems == &Shell.Burst;
	const FQuat Root = bBurst ? FQuat::Identity : Shell.Rotation;
	// FireworkFXComponent.setParticlesCBGravity: only the burst's systems are pulled
	const FVector Gravity = FKspAxis::PositionToUe(Shell.State.GravityUnity);
	for (TUniquePtr<FKspFireworkSystem>& S : Systems)
	{
		FKspShurikenStep& Step = S->System.Step;
		S->System.Location = Anchor.ToWorld(Shell.Position + Root.RotateVector(FKspAxis::PositionToUe(S->Offset)));
		S->System.Rotation = (Root * FKspAxis::RotationToUe(S->LocalRotation)).GetNormalized();
		S->System.Scale = FVector::OneVector;
		for (const FPrefab::FObject& Object : Prefabs.FindChecked(S->Def->Prefab).Objects)
		{
			if (Object.Path == S->Path)
			{
				S->System.Scale = Object.Scale;
				break;
			}
		}
		Step.PreviousLocation = S->System.bHasLast ? S->System.LastLocation : Shell.Position;
		Step.Location = Shell.Position + Root.RotateVector(FKspAxis::PositionToUe(S->Offset));
		S->System.LastLocation = Step.Location;
		S->System.bHasLast = true;
		Step.Rotation = S->System.Rotation;
		Step.Scale = S->System.Scale;
		Step.Velocity = bBurst ? FVector::ZeroVector : Shell.State.Velocity;
		Step.Up = Step.Location.GetSafeNormal();
		Step.Dt = Dt;
		Step.bEmit = bEmit && !S->bSubEmitter;
		if (bBurst)
		{
			FKspParticleDef& D = *S->Def;
			const FVector Local = FKspAxis::PositionToUnity(Step.Rotation.UnrotateVector(Gravity)) / Step.Scale.ComponentMax(FVector(1e-4));
			D.bForce = true;
			const FVector& Force = Local;
			KspFireworks::Constant(D.ForceX, float(Force.X));
			KspFireworks::Constant(D.ForceY, float(Force.Y));
			KspFireworks::Constant(D.ForceZ, float(Force.Z));
		}
		if (bEmit && !S->System.bEmitting && !S->bSubEmitter)
		{
			S->System.Sim.Restart();
		}
		S->System.bEmitting = Step.bEmit;
	}
	if (Dt <= 0.0f)
	{
		for (TUniquePtr<FKspFireworkSystem>& S : Systems)
		{
			Frame.Stepped.Add(&S->System);
		}
		return;
	}
	TArray<FVector> Deaths;
	for (TUniquePtr<FKspFireworkSystem>& S : Systems)
	{
		FKspShurikenSystem& Sim = S->System.Sim;
		const FKspShurikenStep& Step = S->System.Step;
		const float Own = Dt * S->Def->SimulationSpeed;
		const bool bCrackles = bBurst && S->Path.IsEmpty() && !Shell.State.CrackleClip.IsEmpty();
		Deaths.Reset();
		if (!S->Subs.IsEmpty() || bCrackles)
		{
			for (const FKspShurikenParticle& P : Sim.Particles)
			{
				if (P.Age + Own >= P.Life)
				{
					Deaths.Add(Sim.PositionOf(P, Step));
				}
			}
		}
		Sim.Step(Step);
		if (S->NoiseStrength > 0.0f)
		{
			// the noise module's stand-in: Unity's noise field is not known; a Perlin field of the module's frequency moves each particle
			// by up to its strength per second
			const double Units = S->Def->bWorldSpace ? FKspAxis::CmPerMetre : 1.0;
			for (FKspShurikenParticle& P : Sim.Particles)
			{
				const FVector At = P.Position / Units * S->NoiseFrequency;
				const FVector Push(FMath::PerlinNoise3D(At + FVector(0.0, 17.3, 5.1)), FMath::PerlinNoise3D(At + FVector(31.7, 0.0, 11.9)),
					FMath::PerlinNoise3D(At + FVector(7.7, 41.1, 0.0)));
				P.Position += Push * (double(S->NoiseStrength) * Own * Units);
			}
		}
		// PlaySFXOnParticleDeath: one crackle per particle of the root that dies, at most maxAmountOfCrackleInstances + 1 (6 + 1)
		if (bCrackles && Shell.State.bAtmosphere)
		{
			for (const FVector& Place : Deaths)
			{
				if (Shell.Crackles > 6)
				{
					break;
				}
				++Shell.Crackles;
				++CracklesPlayed;
				AddSound(Shell, Anchor, Context, Frame, Fx, Shell.State.CrackleClip, Place);
			}
		}
		for (const TPair<int32, int32>& Sub : S->Subs)
		{
			FKspFireworkSystem& Child = *Systems[Sub.Key];
			const FKspParticleDef& D = *Child.Def;
			auto BurstCount = [&D, this]()
			{
				int32 Count = 0;
				for (const FKspPsBurst& B : D.Bursts)
				{
					const bool bTwo = B.Count.Mode == 3;
					Count += FMath::RoundToInt(FMath::Lerp(bTwo ? B.Count.MinScalar : B.Count.Scalar, B.Count.Scalar, Random.FRand()));
				}
				return Count;
			};
			if (Sub.Value == 2)
			{
				for (const FVector& Place : Deaths)
				{
					Child.System.Sim.EmitAt(Child.System.Step, Place, BurstCount());
				}
			}
			else if (Sub.Value == 0)
			{
				const float Rate = D.Rate.Evaluate(0.0f, 0.0f);
				for (const FKspShurikenParticle& P : Sim.Particles)
				{
					if (!D.bLooping && P.Age > D.Duration)
					{
						continue;
					}
					// what the rate gives over the parent's age, a phase of the particle's own
					int32 Count = FMath::FloorToInt(P.Age * Rate + P.FrameRandom) - FMath::FloorToInt(FMath::Max(0.0f, P.Age - Own) * Rate + P.FrameRandom);
					if (P.Age <= Own)
					{
						Count += BurstCount();
					}
					if (Count > 0)
					{
						Child.System.Sim.EmitAt(Child.System.Step, Sim.PositionOf(P, Step), Count);
					}
				}
			}
		}
	}
	for (TUniquePtr<FKspFireworkSystem>& S : Systems)
	{
		Frame.Stepped.Add(&S->System);
	}
}

float UKspFireworkView::Rolloff(const FVector& Eye, const FVector& Place) const
{
	const float Metres = float(FVector::Dist(Eye, Place) / FKspAxis::CmPerMetre);
	return RolloffCurve.Keys.IsEmpty() ? 1.0f : FMath::Clamp(RolloffCurve.Evaluate(Metres / FMath::Max(1.0f, MaxDistance)), 0.0f, 1.0f);
}

namespace KspFireworks
{
	/** The file of a clip of GameData, "" when there is none. */
	FString ClipFile(const FString& Root, const FString& Clip)
	{
		for (const TCHAR* Extension : { TEXT(".wav"), TEXT(".ogg") })
		{
			const FString File = FPaths::Combine(Root, TEXT("GameData"), Clip + Extension);
			if (FPaths::FileExists(File))
			{
				return File;
			}
		}
		return FString();
	}
}

/** AudioSource.PlayOneShot: one event of the effects view, at a place in the world (body relative). */
void UKspFireworkView::AddSound(FKspFireworkShell& Shell, const FKspRenderAnchor& Anchor, const FKspFireworkContext& Context,
	const FKspEffectsFrame& Frame, FKspFxFrame& Fx, const FString& Clip, const FVector& Place)
{
	FKspFxEvent& Event = Fx.Events.AddDefaulted_GetRef();
	Event.Kind = KspFxEventKind::AudioPlay;
	Event.SourceId = KspFireworks::SoundIds | (0x800000u + (++NextSound & 0x7FFFFFu));
	Event.Clip = Clip;
	Event.ClipFile = KspFireworks::ClipFile(Context.GameRoot, Clip);
	Event.Volume = Rolloff(Frame.Camera.GetLocation(), Anchor.ToWorld(Place));
	Event.MinDistance = 1.0e9f;   // the volume above is the source's own rolloff curve
	Event.MaxDistance = 2.0e9f;
	Event.bAtPlace = true;
	Event.Place = Place;
}

void UKspFireworkView::UpdateBody(UWorld* World, FKspFireworkShell& Shell, const FKspRenderAnchor& Anchor, const FKspFireworkContext& Context)
{
	UStaticMeshComponent* Body = Shell.Body.Get();
	if (Shell.bBurst || Context.bHidden)
	{
		if (Body)
		{
			Body->DestroyComponent();
		}
		return;
	}
	if (!Body)
	{
		if (!ShellMesh && !ShellMeshFile.IsEmpty())
		{
			FKspSceneryMesh Copy;
			const TCHAR* Why = nullptr;
			ShellMesh = KspExtracted::LoadMesh(this, ShellMeshFile, Copy, Why);
			if (!ShellMesh)
			{
				UE_LOG(LogKspShell, Warning, TEXT("fireworks: the shell's mesh %s %s"), *ShellMeshFile, Why);
				ShellMeshFile.Reset();
			}
		}
		if (!ShellMesh || !World)
		{
			return;
		}
		if (!Host)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags = RF_Transient;
			Host = World->SpawnActor<AActor>(Params);
			USceneComponent* Root = NewObject<USceneComponent>(Host, TEXT("Fireworks"));
			Root->SetMobility(EComponentMobility::Movable);
			Host->SetRootComponent(Root);
			Root->RegisterComponent();
		}
		Body = NewObject<UStaticMeshComponent>(Host);
		Body->SetMobility(EComponentMobility::Movable);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetStaticMesh(ShellMesh);
		// ModulePartFirework.cs:493: a shell without a texture of its own takes the launcher's
		if (const FKspPartInstance* Launcher = Context.Parts ? Context.Parts->Find(Shell.State.PartId) : nullptr)
		{
			for (const TWeakObjectPtr<USceneComponent>& Node : Launcher->Nodes)
			{
				const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Node.Get());
				if (Mesh && Mesh->GetMaterial(0))
				{
					Body->SetMaterial(0, Mesh->GetMaterial(0));
					break;
				}
			}
		}
		Body->RegisterComponent();
		Shell.Body = Body;
	}
	Body->SetWorldTransform(ShellLocal * FTransform(Shell.Rotation, Anchor.ToWorld(Shell.Position)));
}

void UKspFireworkView::AddEffects(UWorld* World, const TArray<FKspFirework>& List, const FKspRenderAnchor& Anchor,
	const FKspFireworkContext& Context, FKspEffectsFrame& Frame, FKspFxFrame& Fx)
{
	if ((List.IsEmpty() && Shells.IsEmpty()) || !Load())
	{
		return;
	}
	for (TUniquePtr<FKspFireworkShell>& Shell : Shells)
	{
		Shell->bListed = false;
	}
	for (const FKspFirework& State : List)
	{
		TUniquePtr<FKspFireworkShell>* Found = Shells.FindByPredicate([&State](const TUniquePtr<FKspFireworkShell>& S) { return S->Id == State.Id; });
		if (!Found)
		{
			Found = &Shells.Add_GetRef(MakeUnique<FKspFireworkShell>());
			FKspFireworkShell& New = **Found;
			New.Id = State.Id;
			New.State = State;
			New.Start = State.Position;
			New.Rotation = Context.PartRotations.FindRef(State.PartId);
			if (State.bFlying)
			{
				Build(New, State.TrailPrefab, true, New.Trail);
			}
		}
		FKspFireworkShell& Shell = **Found;
		Shell.State = State;
		Shell.Position = State.Position;
		Shell.bListed = true;
		if (!State.bFlying && !Shell.bBurst)
		{
			Shell.bBurst = true;
			Build(Shell, State.BurstPrefab, false, Shell.Burst);
			if (State.bAtmosphere && !State.ExplosionClip.IsEmpty())
			{
				++Explosions;
				AddSound(Shell, Anchor, Context, Frame, Fx, State.ExplosionClip, Shell.Position);
			}
		}
	}
	for (int32 I = Shells.Num() - 1; I >= 0; --I)
	{
		FKspFireworkShell& Shell = *Shells[I];
		if (!Shell.bListed && !Shell.bBurst)
		{
			Shell.bBurst = true;   // gone before it burst (time warp, distance): the trail runs out
		}
		// after the burst the trail emits nothing more (FireworkFXComponent.Update stops it)
		StepSystems(Shell.Trail, Shell, !Shell.bBurst, Anchor, Context, Frame, Fx);
		StepSystems(Shell.Burst, Shell, Shell.bBurst, Anchor, Context, Frame, Fx);
		UpdateBody(World, Shell, Anchor, Context);
		// FireworkFX.FixedUpdate: the whistle from the launch to the burst, its pitch falling with speed and distance
		if (!Shell.bBurst && Shell.State.bAtmosphere && !Shell.State.WhistleClip.IsEmpty())
		{
			const float Speed = float(Shell.State.Velocity.Size() / FKspAxis::CmPerMetre);
			const float Away = float(FVector::Dist(Shell.Position, Shell.Start) / FKspAxis::CmPerMetre);
			const float Target = FMath::Max(KspFireworks::SpeedOfSound / (KspFireworks::SpeedOfSound + Speed)
				- Away * DopplerIntensity / (MaxDistance * 0.3f), 0.5f);
			Shell.WhistlePitch = FMath::Lerp(1.0f, Target, FMath::Clamp(Shell.State.Age / FMath::Max(0.01f, Shell.State.BurstTime), 0.0f, 1.0f));
			FKspFxAudio& Audio = Fx.Audio.AddDefaulted_GetRef();
			Audio.SourceId = KspFireworks::SoundIds | (Shell.Id & 0x7FFFFFu);
			Audio.Flags = KspFxAudioFlag::Loop | KspFxAudioFlag::Playing;
			Audio.Clip = Shell.State.WhistleClip;
			Audio.ClipFile = KspFireworks::ClipFile(Context.GameRoot, Shell.State.WhistleClip);
			Audio.Volume = Rolloff(Frame.Camera.GetLocation(), Anchor.ToWorld(Shell.Position));
			Audio.Pitch = Shell.WhistlePitch;
			Audio.SpatialBlend = 1.0f;
			Audio.MinDistance = 1.0e9f;
			Audio.MaxDistance = 2.0e9f;
			Audio.bAtPlace = true;
			Audio.Place = Shell.Position;
		}
		int32 Alive = 0;
		for (const auto* Systems : { &Shell.Trail, &Shell.Burst })
		{
			for (const TUniquePtr<FKspFireworkSystem>& S : *Systems)
			{
				Alive += S->System.Sim.Particles.Num();
			}
		}
		if (!Shell.bListed && Alive == 0)
		{
			Destroy(Shell);
			// Frame.Stepped points into the shell: take its systems out again
			for (const auto* Systems : { &Shell.Trail, &Shell.Burst })
			{
				for (const TUniquePtr<FKspFireworkSystem>& S : *Systems)
				{
					Frame.Stepped.Remove(&S->System);
				}
			}
			Shells.RemoveAt(I);
		}
	}
}

void UKspFireworkView::Destroy(FKspFireworkShell& Shell)
{
	if (UStaticMeshComponent* Body = Shell.Body.Get())
	{
		Body->DestroyComponent();
	}
}

void UKspFireworkView::Reset()
{
	for (TUniquePtr<FKspFireworkShell>& Shell : Shells)
	{
		Destroy(*Shell);
	}
	Shells.Reset();
	if (Host)
	{
		Host->Destroy();
		Host = nullptr;
	}
}
