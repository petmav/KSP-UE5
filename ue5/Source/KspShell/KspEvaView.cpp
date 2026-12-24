#include "KspEvaView.h"

#include "Async/ParallelFor.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "KspEffectsView.h"
#include "KspGameLight.h"
#include "KspPartModel.h"
#include "KspShell.h"
#include "KspShuriken.h"
#include "KspView.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace KspEvaViewLocal
{
	static const FName MainTexST(TEXT("MainTexST"));

	/** Unity's (x, y, z) are Unreal's (Y, Z, X). */
	FQuat ToUe(const KspEva::FRot& Q)
	{
		return FQuat(Q.Z, Q.X, Q.Y, Q.W);
	}

	double Since(double& Start)
	{
		const double Now = FPlatformTime::Seconds(), Ms = (Now - Start) * 1000.0;
		Start = Now;
		return Ms;
	}

	/** A mesh's vertices as the component takes them. */
	struct FBuffers
	{
		TArray<FVector> Positions, Normals;
		TArray<FProcMeshTangent> Tangents;

		void Set(const TArray<FVector3f>& P, const TArray<FVector3f>& N, const TArray<FVector3f>& T, const TBitArray<>& Flips)
		{
			const int32 Num = P.Num();
			Positions.SetNumUninitialized(Num, EAllowShrinking::No);
			Normals.SetNumUninitialized(Num, EAllowShrinking::No);
			Tangents.SetNumUninitialized(Num, EAllowShrinking::No);
			for (int32 V = 0; V < Num; ++V)
			{
				Positions[V] = FVector(P[V]);
				Normals[V] = FVector(N[V]);
				Tangents[V].TangentX = FVector(T[V]);
				Tangents[V].bFlipTangentY = Flips[V];
			}
		}
	};
}
using namespace KspEvaViewLocal;

bool UKspEvaView::IsKerbalPart(const FString& ModelName)
{
	return ModelName.StartsWith(TEXT("kerbalEVA"), ESearchCase::CaseSensitive);
}

UKspEvaAssets& UKspEvaView::GetAssets()
{
	if (!OwnAssets)
	{
		OwnAssets = NewObject<UKspEvaAssets>(this);
		OwnAssets->Directory = AssetFolder;
	}
	return *OwnAssets;
}

FTransform UKspEvaView::NodeTransform(const KspEva::FPose& Pose, int32 Node)
{
	const KspEva::FAffine M = KspEva::ToUnreal(Pose.World[Node]);
	const FVector Scale(FVector(M.M[0][0], M.M[1][0], M.M[2][0]).Size(), FVector(M.M[0][1], M.M[1][1], M.M[2][1]).Size(), FVector(M.M[0][2], M.M[1][2], M.M[2][2]).Size());
	return FTransform(ToUe(Pose.Rotation[Node]).GetNormalized(), FVector(M.M[0][3], M.M[1][3], M.M[2][3]), Scale);
}

void UKspEvaView::Release(FKspEvaFigure& Figure)
{
	auto Destroy = [](auto& List)
	{
		for (const auto& Component : List)
		{
			if (Component.IsValid())
			{
				Component->DestroyComponent();
			}
		}
		List.Reset();
	};
	Destroy(Figure.Pieces);
	Destroy(Figure.Skins);
	if (Figure.Lamp.IsValid())
	{
		Figure.Lamp->DestroyComponent();
	}
	Figure.Lamp = nullptr;
	Figure.Visors.Reset();
	Figure.Model = nullptr;
	Figure.bBuilt = false;
}

void UKspEvaView::Reset()
{
	for (TPair<int32, TUniquePtr<FKspEvaFigure>>& Pair : Figures)
	{
		Release(*Pair.Value);
	}
	Figures.Reset();
	Jobs.Empty();
	Cost = FKspEvaCost();
}

void UKspEvaView::Build(FKspEvaFigure& Figure, UKspPartAssets& Assets)
{
	Release(Figure);
	Figure.bBuilt = true;
	Figure.ChuteState = KspEvaChute::None;
	Figure.VisorOffset = -1.0f;
	Figure.TemperatureColor = Figure.RimColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	Figure.RimFalloff = 0.0f;
	Figure.Model = GetAssets().GetModel(Figure.State.PartName, Assets);
	AActor* Actor = Figure.Actor.Get();
	if (!Figure.Model || !Actor || !Actor->GetRootComponent())
	{
		return;
	}
	const FKspEvaModel& Model = *Figure.Model;
	Figure.Pose = Model.Rig.Rest();
	auto Attach = [Actor](UPrimitiveComponent& Component, bool bCastShadows)
	{
		Component.SetMobility(EComponentMobility::Movable);
		Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);   // DESIGN D13: nothing in the shell creates a physics body
		Component.SetGenerateOverlapEvents(false);
		Component.SetCastShadow(bCastShadows);
		Component.SetupAttachment(Actor->GetRootComponent());
		Component.RegisterComponent();
	};
	for (const FKspEvaPiece& Piece : Model.Pieces)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Actor);
		Component->SetStaticMesh(Piece.Mesh);
		Component->SetVisibility(false);
		KspPartModel::SetLocal(*Component, NodeTransform(Figure.Pose, Piece.Node));
		Attach(*Component, Piece.bCastShadows);
		Figure.Pieces.Add(Component);
	}
	FBuffers Buffers;
	for (const FKspEvaSkin& Skin : Model.Skins)
	{
		UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(Actor);
		Component->SetVisibility(false);
		Attach(*Component, Skin.bCastShadows);
		Buffers.Set(Skin.Positions, Skin.Normals, Skin.Tangents, Skin.TangentFlips);
		Component->CreateMeshSection(0, Buffers.Positions, Skin.Indices, Buffers.Normals, Skin.Uv, TArray<FColor>(), Buffers.Tangents, false);
		Figure.Skins.Add(Component);
	}
	if (Model.Lamp.Node != INDEX_NONE)
	{
		// Unity's spot light shines along its object's z axis, which is Unreal's x: as Unreal's does
		USpotLightComponent* Lamp = NewObject<USpotLightComponent>(Actor);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetCastShadows(Model.Lamp.bShadows);
		Lamp->bUseInverseSquaredFalloff = false;
		Lamp->AttenuationRadius = float(Model.Lamp.Range * FKspAxis::CmPerMetre);
		Lamp->LightColor = Model.Lamp.Color.ToFColor(false);   // the game's gamma values
		// Unity's angles are whole ones. The game's spot has a round picture that darkens towards the rim; Unreal's darkens from the inner cone on
		Lamp->OuterConeAngle = Model.Lamp.Angle * 0.5f;
		Lamp->InnerConeAngle = Model.Lamp.InnerAngle * 0.5f;
		Lamp->SetVisibility(false);
		Lamp->SetupAttachment(Actor->GetRootComponent());
		Lamp->RegisterComponent();
		Figure.Lamp = Lamp;
	}
	Dress(Figure, Assets);
	// the visor's picture slides on every kerbal by itself
	for (int32 P = 0; P < Model.Pieces.Num(); ++P)
	{
		for (int32 S = 0; S < Model.Pieces[P].Surfaces.Num(); ++S)
		{
			if (Model.Surfaces[Model.Pieces[P].Surfaces[S]].Kind != FKspEvaSurface::EKind::Visor)
			{
				continue;
			}
			UStaticMeshComponent* Component = Figure.Pieces[P].Get();
			if (UMaterialInstanceDynamic* Shared = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(S)))
			{
				UMaterialInstanceDynamic* Own = UMaterialInstanceDynamic::Create(Shared->Parent, Component);
				Own->CopyParameterOverrides(Shared);
				Component->SetMaterial(S, Own);
				Figure.Visors.Add(Own);
			}
		}
	}
}

void UKspEvaView::Dress(FKspEvaFigure& Figure, UKspPartAssets& Assets)
{
	const FKspEvaModel& Model = *Figure.Model;
	Figure.Dress = { Figure.Look.SuitCombo, Figure.Look.SuitTexture, Figure.Look.NormalTexture, Figure.Look.FlagUrl };
	Figure.bFlag = false;
	auto Put = [&](UPrimitiveComponent* Component, int32 Slot, const FKspEvaSurface& Surface)
	{
		using EKind = FKspEvaSurface::EKind;
		if (Component && !(Surface.Kind == EKind::Visor && Figure.Visors.Num() > 0))
		{
			UMaterialInterface* Material = GetAssets().GetMaterial(Surface, Figure.Dress, Assets);
			Component->SetMaterial(Slot, Material);
			Figure.bFlag |= Surface.Kind == EKind::Flag && Material;
		}
	};
	for (int32 P = 0; P < Model.Pieces.Num(); ++P)
	{
		for (int32 S = 0; S < Model.Pieces[P].Surfaces.Num(); ++S)
		{
			Put(Figure.Pieces[P].Get(), S, Model.Surfaces[Model.Pieces[P].Surfaces[S]]);
		}
	}
	for (int32 S = 0; S < Model.Skins.Num(); ++S)
	{
		Put(Figure.Skins[S].Get(), 0, Model.Surfaces[Model.Skins[S].Surface]);
	}
}

FKspEvaFigure& UKspEvaView::Show(int32 VesselId, AActor& Actor, UKspPartAssets& Assets, const FKspEvaState& State, const FKspEvaLook& Look, const TArray<FKspEvaClip>& Clips)
{
	TUniquePtr<FKspEvaFigure>& Slot = Figures.FindOrAdd(VesselId);
	if (!Slot)
	{
		Slot = MakeUnique<FKspEvaFigure>();
	}
	FKspEvaFigure& Figure = *Slot;
	const bool bNew = !Figure.bBuilt || Figure.Actor.Get() != &Actor || Figure.State.PartName != State.PartName || Figure.PartId != State.PartId;
	Figure.VesselId = VesselId;
	Figure.PartId = State.PartId;
	Figure.Actor = &Actor;
	Figure.State = State;
	Figure.Look = Look;
	Figure.Clips = Clips;
	if (bNew)
	{
		Build(Figure, Assets);
	}
	else if (Figure.Model && Figure.Dress != FKspEvaDress{ Look.SuitCombo, Look.SuitTexture, Look.NormalTexture, Look.FlagUrl })
	{
		Dress(Figure, Assets);
	}
	return Figure;
}

void UKspEvaView::Update(const FKspSim& Sim, TFunctionRef<AActor*(uint32 PartId)> Actors, UKspPartAssets& Assets, double Dt, bool bPaused, float SunFactor)
{
	double Clock = FPlatformTime::Seconds();
	TSet<int32> Seen;
	const TConstArrayView<FKspPartState> Parts = Sim.Parts();
	for (const FKspVesselState& Vessel : Sim.Vessels())
	{
		if (Vessel.VesselType != KspVesselType::Eva)
		{
			continue;
		}
		FKspEvaState State;
		if (!FKspEva::ReadState(Sim, Vessel.Id, State))
		{
			continue;
		}
		AActor* Actor = Actors(State.PartId);
		if (!Actor)
		{
			continue;   // not loaded: a kerbal far away has no parts
		}
		Seen.Add(Vessel.Id);
		FKspEvaLook Look;
		FKspEva::ReadLook(Sim, Vessel.Id, Look);
		TArray<FKspEvaClip> Clips;
		FKspEva::ReadClips(Sim, Vessel.Id, Clips);
		FKspEvaFigure& Figure = Show(Vessel.Id, *Actor, Assets, State, Look, Clips);
		FKspEva::ReadJets(Sim, Vessel.Id, Figure.Jets);
		for (uint32 P = Vessel.FirstPart; P < Vessel.FirstPart + Vessel.PartCount && P < uint32(Parts.Num()); ++P)
		{
			if (Parts[P].Id == State.PartId)
			{
				SetColours(Figure, Parts[P]);
			}
		}
	}
	for (auto It = Figures.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			Release(*It.Value());
			It.RemoveCurrent();
		}
	}
	const double ReadMs = Since(Clock);
	Draw(bPaused ? 0.0 : Dt, SunFactor);
	Cost.ReadMs = ReadMs;
}

void UKspEvaView::Prepare(FKspEvaFigure& Figure, double Dt)
{
	const FKspEvaModel& Model = *Figure.Model;
	const FKspEvaState& State = Figure.State;
	Figure.Shown = Figure.Look.Packs & KspEvaShow::Packs;
	Figure.Shown |= State.Has(KspEvaFlag::Helmet) ? KspEvaShow::Helmet : 0u;
	Figure.Shown |= State.Has(KspEvaFlag::Helmet) || State.Has(KspEvaFlag::NeckRing) ? KspEvaShow::NeckRing : 0u;   // KerbalEVA.cs:7061
	Figure.Shown |= State.Has(KspEvaFlag::Lamp) ? KspEvaShow::Lamp : 0u;
	Figure.Shown |= Figure.bFlag ? KspEvaShow::Flag : 0u;

	Figure.Plays.clear();
	for (const FKspEvaClip& Clip : Figure.Clips)
	{
		const int32* Number = Model.StateOfClip.Find(Clip.Name);
		if (!Number)
		{
			bool bSeen = false;
			Figure.UnknownClips.Add(Clip.Name, &bSeen);
			if (!bSeen)
			{
				UE_LOG(LogKspShell, Warning, TEXT("kerbals outside: %s has no clip %s"), *Model.Part, *Clip.Name);
			}
			continue;
		}
		KspEva::FPlay Play;
		Play.State = &Model.Rig.States[*Number];
		Play.Time = Clip.Time;
		Play.Weight = Clip.Weight;
		Figure.Plays.push_back(Play);
	}

	// ModuleParachute.PlayDeployAnimation (ModuleParachute.cs:767): from the start with the state's speed; a parachute that is met open
	// (a loaded game, a kerbal that comes into range) has its clip behind it
	const int32 Chute = Figure.Look.ChuteState;
	if (Chute != Figure.ChuteState)
	{
		Figure.ChuteSeconds = Figure.ChuteState == KspEvaChute::None && Chute != KspEvaChute::None && Chute != KspEvaChute::Stowed ? 1e3 : 0.0;
		Figure.ChuteState = Chute;
	}
	else
	{
		Figure.ChuteSeconds += Dt;
	}
	const bool bFull = Chute == KspEvaChute::Deployed;
	if (bFull || Chute == KspEvaChute::SemiDeployed)
	{
		for (int32 C = 0; C < Model.Chutes.Num(); ++C)
		{
			const FKspEvaChuteModel& Part = Model.Chutes[C];
			if ((Part.Needs & ~Figure.Shown) != 0 || Part.Canopy == INDEX_NONE)
			{
				continue;
			}
			Figure.Shown |= KspEvaShow::Canopy << C;
			KspEva::FPlay Play;
			Play.State = bFull ? &Part.Full : &Part.Semi;
			Play.Time = Figure.ChuteSeconds * (bFull ? Figure.Look.ChuteFullSpeed : Figure.Look.ChuteSemiSpeed);
			if (Play.State->Clip >= 0)
			{
				Figure.Plays.push_back(Play);
			}
		}
	}
}

void UKspEvaView::Draw(double Dt, float SunFactor)
{
	Cost = FKspEvaCost();
	double Clock = FPlatformTime::Seconds();
	TArray<FKspEvaFigure*, TInlineAllocator<8>> List;
	for (TPair<int32, TUniquePtr<FKspEvaFigure>>& Pair : Figures)
	{
		FKspEvaFigure& Figure = *Pair.Value;
		const AActor* Actor = Figure.Actor.Get();
		if (Figure.Model && Actor)
		{
			Prepare(Figure, Dt);
			if (!Actor->IsHidden())   // the map is shown, or the kerbal is dead
			{
				List.Add(&Figure);
			}
			else if (Figure.Lamp.IsValid())
			{
				Figure.Lamp->SetVisibility(false);
			}
		}
	}
	Cost.Figures = List.Num();
	const KspEva::FClips& Clips = GetAssets().GetClips();
	ParallelFor(TEXT("KspEvaPose"), List.Num(), 1, [&List, &Clips](int32 I)
	{
		FKspEvaFigure& Figure = *List[I];
		const FKspEvaModel& Model = *Figure.Model;
		Model.Rig.Evaluate(Clips, Figure.Plays.data(), int(Figure.Plays.size()), Figure.Pose);
		for (int32 C = 0; C < Model.Chutes.Num(); ++C)
		{
			if (Figure.Shown & (KspEvaShow::Canopy << C))
			{
				// ModuleEvaChute.GetFullyDeployedCanopyRotation, GetSemiDeployedCanopyRotation (ModuleEvaChute.cs:244): relative to the kerbal
				// AngleAxis(-pitch, right) * LookRotation(up, -forward), a turn about its x axis
				const float Pitch = Figure.ChuteState == KspEvaChute::Deployed ? 0.0f : Figure.Look.ChuteSemiPitch;
				const float Half = FMath::DegreesToRadians(-90.0f - Pitch) * 0.5f;
				Model.Rig.SetRotation(Figure.Pose, Model.Chutes[C].Canopy, { FMath::Sin(Half), 0.0f, 0.0f, FMath::Cos(Half) });
			}
		}
	});
	Cost.PoseMs = Since(Clock);

	int32 Num = 0;
	for (FKspEvaFigure* Figure : List)
	{
		for (int32 S = 0; S < Figure->Skins.Num(); ++S)
		{
			const FKspEvaSkin& Skin = Figure->Model->Skins[S];
			UProceduralMeshComponent* Component = Figure->Skins[S].Get();
			if (!Component)
			{
				continue;
			}
			const bool bShown = (Skin.Needs & ~Figure->Shown) == 0;
			Component->SetVisibility(bShown);
			if (bShown)
			{
				if (!Jobs.IsValidIndex(Num))
				{
					Jobs.AddDefaulted();
				}
				Jobs[Num].Skin = &Skin;
				Jobs[Num].Figure = Figure;
				Jobs[Num].Component = Component;
				Cost.Vertices += Skin.Positions.Num();
				++Num;
			}
		}
	}
	ParallelFor(TEXT("KspEvaSkin"), Num, 1, [this](int32 I)
	{
		FSkinJob& Job = Jobs[I];
		const FKspEvaSkin& Skin = *Job.Skin;
		const int32 Count = Skin.Positions.Num();
		Job.Positions.SetNumUninitialized(Count, EAllowShrinking::No);
		Job.Normals.SetNumUninitialized(Count, EAllowShrinking::No);
		Job.Tangents.SetNumUninitialized(Count, EAllowShrinking::No);
		KspEva::Palette(Skin.Skin, Job.Figure->Pose, Job.Palette);
		KspEva::Deform(Skin.Skin, Job.Palette, 0, Count, &Skin.Positions[0].X, &Skin.Normals[0].X, &Skin.Tangents[0].X, &Job.Positions[0].X, &Job.Normals[0].X, &Job.Tangents[0].X);
	});
	Cost.SkinMs = Since(Clock);

	FBuffers Buffers;
	for (int32 I = 0; I < Num; ++I)
	{
		FSkinJob& Job = Jobs[I];
		Buffers.Set(Job.Positions, Job.Normals, Job.Tangents, Job.Skin->TangentFlips);
		Job.Component->UpdateMeshSection(0, Buffers.Positions, Buffers.Normals, TArray<FVector2D>(), TArray<FColor>(), Buffers.Tangents);
		Job.Figure = nullptr;   // the kerbal may be gone in the next frame
		Job.Component = nullptr;
	}
	for (FKspEvaFigure* Figure : List)
	{
		Apply(*Figure, SunFactor);
	}
	Cost.ApplyMs = Since(Clock);
}

void UKspEvaView::Apply(FKspEvaFigure& Figure, float SunFactor)
{
	const FKspEvaModel& Model = *Figure.Model;
	for (int32 P = 0; P < Model.Pieces.Num(); ++P)
	{
		UStaticMeshComponent* Component = Figure.Pieces[P].Get();
		if (!Component)
		{
			continue;
		}
		const bool bShown = (Model.Pieces[P].Needs & ~Figure.Shown) == 0;
		if (bShown)
		{
			KspPartModel::SetLocal(*Component, NodeTransform(Figure.Pose, Model.Pieces[P].Node));
		}
		Component->SetVisibility(bShown);
	}
	if (Figure.VisorOffset != Figure.State.VisorOffset)
	{
		// KerbalEVA.UpdateVisorPosition (KerbalEVA.cs:6170): the offset of the visor's main texture
		Figure.VisorOffset = Figure.State.VisorOffset;
		for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Visor : Figure.Visors)
		{
			if (Visor.IsValid())
			{
				FLinearColor St(1.0f, 1.0f, 0.0f, 0.0f);
				Visor->GetVectorParameterValue(FMaterialParameterInfo(MainTexST), St);
				St.A = Figure.VisorOffset;
				Visor->SetVectorParameterValue(MainTexST, St);
			}
		}
	}
	if (USpotLightComponent* Lamp = Figure.Lamp.Get())
	{
		const bool bOn = (Figure.Shown & (KspEvaShow::Lamp | KspEvaShow::Helmet)) == (KspEvaShow::Lamp | KspEvaShow::Helmet);
		if (bOn)
		{
			FTransform At = NodeTransform(Figure.Pose, Model.Lamp.Node);
			At.SetScale3D(FVector::OneVector);
			KspPartModel::SetLocal(*Lamp, At);
			KspGameLight::SetIntensity(*Lamp, Model.Lamp.Intensity, SunFactor);
		}
		Lamp->SetVisibility(bOn);
	}
}

void UKspEvaView::SetColours(FKspEvaFigure& Figure, const FKspPartState& Part)
{
	if (Figure.TemperatureColor == Part.TemperatureColor && Figure.RimColor == Part.RimColor && Figure.RimFalloff == Part.RimFalloff)
	{
		return;
	}
	Figure.TemperatureColor = Part.TemperatureColor;
	Figure.RimColor = Part.RimColor;
	Figure.RimFalloff = Part.RimFalloff;
	auto Put = [&Part](UPrimitiveComponent* Component)
	{
		if (Component)
		{
			KspPartModel::SetColours(*Component, Part.TemperatureColor, Part.RimColor, Part.RimFalloff);
		}
	};
	for (const TWeakObjectPtr<UStaticMeshComponent>& Piece : Figure.Pieces)
	{
		Put(Piece.Get());
	}
	for (const TWeakObjectPtr<UProceduralMeshComponent>& Skin : Figure.Skins)
	{
		Put(Skin.Get());
	}
}

void UKspEvaView::AddEffects(FKspEffectsFrame& Frame) const
{
	for (const TPair<int32, TUniquePtr<FKspEvaFigure>>& Pair : Figures)
	{
		const FKspEvaFigure& Figure = *Pair.Value;
		const AActor* Actor = Figure.Actor.Get();
		if (!Figure.Model || !Actor || Figure.Pose.World.empty())
		{
			continue;
		}
		const FKspEvaModel& Model = *Figure.Model;
		const FTransform PartToWorld = Actor->GetActorTransform();
		for (const FKspEvaNozzle& Nozzle : Model.Nozzles)
		{
			// FXGroup.SetPowerLatch (FXGroup.cs:310) from KerbalEVA.UpdatePackFX (KerbalEVA.cs:4949): every group that blows raises the size
			// and the lifetime of its emitters to its own power, the strongest stays; Unlatch puts the last power through the clamp once more
			float Power = -1.0f;
			for (const FKspEvaJets& Jet : Figure.Jets)
			{
				if (Jet.bOn && Nozzle.Groups.Contains(Jet.Group))
				{
					const bool bTurns = Jet.Group.StartsWith(TEXT("Pitch")) || Jet.Group.StartsWith(TEXT("Yaw")) || Jet.Group.StartsWith(TEXT("Roll"));
					const float Low = bTurns ? Model.RotMinPower : Model.LinMinPower, High = bTurns ? Model.RotMaxPower : Model.LinMaxPower;
					Power = FMath::Max3(Power, Jet.Power, FMath::Lerp(Low, High, FMath::Clamp(Jet.Power, 0.0f, 1.0f)));
				}
			}
			const FTransform At = NodeTransform(Figure.Pose, Nozzle.Node) * PartToWorld;
			FKspGuestSystem& Guest = Frame.Guests.AddDefaulted_GetRef();
			Guest.PartId = Figure.PartId;
			Guest.Id = uint32(Nozzle.Node);
			Guest.Def = Nozzle.Def;
			Guest.Directory = OwnAssets->GetFolder();
			Guest.Location = At.GetLocation();
			Guest.Rotation = At.GetRotation();
			Guest.Scale = Nozzle.Def->Scale;   // scalingMode Local
			Guest.bEmit = Power >= 0.0f;
			if (Guest.bEmit)
			{
				// FXGroup.begin (FXGroup.cs:98) takes the larger of the two constants
				Guest.SizeMin = Guest.SizeMax = Power * FMath::Max(Nozzle.Def->StartSize.Scalar, Nozzle.Def->StartSize.MinScalar);
				Guest.LifetimeMin = Guest.LifetimeMax = Power * FMath::Max(Nozzle.Def->StartLifetime.Scalar, Nozzle.Def->StartLifetime.MinScalar);
			}
		}
		if ((Figure.Shown & (KspEvaShow::Lamp | KspEvaShow::Helmet)) != (KspEvaShow::Lamp | KspEvaShow::Helmet))
		{
			continue;
		}
		for (const FKspEvaFlare& Flare : Model.Flares)
		{
			// Unity's built-in plane: 10 x 10 metres in x and z about its middle
			const FTransform At = NodeTransform(Figure.Pose, Flare.Node) * PartToWorld;
			FKspGuestGlow& Glow = Frame.Glows.AddDefaulted_GetRef();
			Glow.Texture = Flare.Texture;
			Glow.Shader = Flare.Shader;
			Glow.Queue = Flare.Queue;
			Glow.Location = At.GetLocation();
			Glow.Right = At.TransformVector(FVector(0.0, 5.0 * FKspAxis::CmPerMetre, 0.0));
			Glow.Top = At.TransformVector(FVector(5.0 * FKspAxis::CmPerMetre, 0.0, 0.0));
		}
	}
}
