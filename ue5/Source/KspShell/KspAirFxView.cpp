// WP-UE-65: see KspAirFxView.h.
#include "KspAirFxView.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspEffectsView.h"
#include "KspFx.h"
#include "KspPartModel.h"
#include "KspRenderAnchor.h"
#include "KspSceneLight.h"
#include "KspShell.h"
#include "KspSim.h"
#include "KspTexture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace KspAirView
{
	// ids in the effects view that no part has
	constexpr uint32 SurfaceIds = 0xFA000000u, PadIds = 0xFB000000u, NoiseSource = 0xFA000001u;

	FVector Vector3(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return Object->TryGetArrayField(Name, A) && A->Num() >= 3
			? FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber()) : FVector::ZeroVector;
	}
}

bool UKspAirFxView::Load()
{
	if (bTried)
	{
		return Library.IsValid();
	}
	bTried = true;
	const FString File = FPaths::Combine(AssetDir, TEXT("fx"), TEXT("air.json"));
	FString Text;
	TSharedPtr<FJsonObject> Doc;
	TUniquePtr<FKspParticleLibrary> Loaded = MakeUnique<FKspParticleLibrary>();
	FString Error;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc
		|| !Loaded->Load(File, Error))
	{
		UE_LOG(LogKspShell, Warning, TEXT("air effects: %s cannot be read (Tools/extract_air_fx.py): no ground effect, no noise %s"), *File, *Error);
		return false;
	}
	Library = MoveTemp(Loaded);
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Doc->GetObjectField(TEXT("prefabs"))->Values)
	{
		FPrefab& Prefab = Prefabs.Add(Entry.Key);
		for (const TSharedPtr<FJsonValue>& Value : Entry.Value->AsObject()->GetArrayField(TEXT("objects")))
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			const FString Path = Object->GetStringField(TEXT("path"));
			if (Path.IsEmpty())
			{
				Prefab.RootScale = KspAirView::Vector3(Object, TEXT("scale"));
				continue;
			}
			const FKspParticleDef* Def = Library->Find(Entry.Key, Path);
			if (!Def || !Def->bSystem)
			{
				continue;
			}
			FObject& O = Prefab.Objects.AddDefaulted_GetRef();
			O.Def = Def;
			O.Name = Object->GetStringField(TEXT("name"));
			O.Position = KspAirView::Vector3(Object, TEXT("position"));
			O.Scale = KspAirView::Vector3(Object, TEXT("scale"));
			const TArray<TSharedPtr<FJsonValue>>& R = Object->GetArrayField(TEXT("rotation"));
			O.Rotation = FKspAxis::RotationToUe(FQuat(R[0]->AsNumber(), R[1]->AsNumber(), R[2]->AsNumber(), R[3]->AsNumber())).GetNormalized();
		}
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Doc->GetObjectField(TEXT("surfaces"))->Values)
	{
		const TSharedPtr<FJsonObject> S = Entry.Value->AsObject();
		SurfaceParts.Add(Entry.Key, { S->GetStringField(TEXT("cloud")), S->GetStringField(TEXT("dust")), S->GetStringField(TEXT("wake")) });
	}
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("pads")))
	{
		const TSharedPtr<FJsonObject> P = Value->AsObject();
		PadPrefabs.Add(int32(P->GetNumberField(TEXT("receiver"))), P->GetStringField(TEXT("prefab")));
	}
	const TSharedPtr<FJsonObject>* Noise = nullptr;
	if (Doc->TryGetObjectField(TEXT("airspeedNoise"), Noise))
	{
		NoiseFile = FPaths::Combine(AssetDir, TEXT("fx"), (*Noise)->GetStringField(TEXT("file")));
	}
	const TSharedPtr<FJsonObject>* Flame = nullptr;
	if (Doc->TryGetObjectField(TEXT("flameTexture"), Flame))
	{
		FlameFile = FPaths::Combine(AssetDir, TEXT("fx"), (*Flame)->GetStringField(TEXT("file")));
	}
	return true;
}

void UKspAirFxView::AddGuests(const FPrefab& Prefab, uint32 Id, const FVector& Position, const FQuat& Rotation, uint32 Flags, float StartAlpha,
	const FKspAirSurface* Surface, FKspEffectsFrame& Frame)
{
	const bool bEmitting = (Flags & KspAirFxFlag::Emitting) != 0;
	const TArray<FString>* Parts = Surface ? SurfaceParts.Find(Surface->Kind == KspAirFxFlag::Water ? TEXT("WaterFX") : TEXT("SurfaceFX")) : nullptr;
	for (int32 I = 0; I < Prefab.Objects.Num(); ++I)
	{
		const FObject& Object = Prefab.Objects[I];
		bool bEmit = bEmitting;
		bool bPushed = false;
		if (Parts)
		{
			// SurfaceFX.LateUpdate: the cloud plays only with an atmosphere; cloud and dust particles are pushed (UpdateParticle)
			const bool bCloud = Object.Name == (*Parts)[0];
			bEmit = bEmit && (!bCloud || (Surface->Flags & KspAirFxFlag::Atmosphere) != 0);
			bPushed = Object.Name != (*Parts)[2] && (!bCloud || (Surface->Flags & KspAirFxFlag::Atmosphere) != 0);
		}
		FKspGuestSystem& Guest = Frame.Guests.AddDefaulted_GetRef();
		Guest.PartId = Id;
		Guest.Id = uint32(I);
		Guest.Def = Object.Def;
		Guest.Directory = Library->GetDirectory();
		Guest.Location = Position + Rotation.RotateVector(FKspAxis::PositionToUe(Object.Position * Prefab.RootScale));
		Guest.Rotation = (Rotation * Object.Rotation).GetNormalized();
		Guest.Scale = Object.Scale;
		Guest.bEmit = bEmit;
		Guest.bPowerValues = false;
		Guest.StartAlpha = StartAlpha;
		if (bPushed)
		{
			Guest.Push = Surface->Push;
			Guest.PushThreshold = Surface->Kind == KspAirFxFlag::Water ? 2.0f : 5.0f;   // SurfaceFX / WaterFX pushThreshold
		}
		++SurfaceSystems;
	}
}

void UKspAirFxView::AddEffects(const FKspAirFx& Air, const FKspRenderAnchor& Anchor, const FKspAirFxContext& Context, FKspEffectsFrame& Frame,
	FKspFxFrame& Fx)
{
	SurfaceSystems = 0;
	if (!Load())
	{
		return;
	}
	for (const FKspAirSurface& Surface : Air.Surfaces)
	{
		if (const FPrefab* Prefab = Prefabs.Find(Surface.Kind == KspAirFxFlag::Water ? TEXT("WaterFX") : TEXT("SurfaceFX")))
		{
			AddGuests(*Prefab, KspAirView::SurfaceIds + Surface.Id, Anchor.ToWorld(Surface.Position), Surface.Rotation, Surface.Flags,
				Surface.StartAlpha, &Surface, Frame);
		}
	}
	for (const FKspAirPad& Pad : Air.Pads)
	{
		const FString* Name = PadPrefabs.Find(Pad.Receiver);
		const FPrefab* Prefab = Name ? Prefabs.Find(*Name) : nullptr;
		if (Prefab && (Pad.Flags & KspAirFxFlag::Playing) != 0)
		{
			AddGuests(*Prefab, KspAirView::PadIds + uint32(Pad.Receiver), Anchor.ToWorld(Pad.Position), Pad.Rotation, Pad.Flags, Pad.StartAlpha,
				nullptr, Frame);
		}
	}
	// AerodynamicsFX.airspeedNoise: a looped 2D source (AerodynamicsFX.cs, OnPause stops it)
	if ((Air.Flags & KspAirFxFlag::Noise) != 0 && Context.ActiveRootPart != 0 && !NoiseFile.IsEmpty())
	{
		FKspFxAudio& Audio = Fx.Audio.AddDefaulted_GetRef();
		Audio.PartId = Context.ActiveRootPart;
		Audio.SourceId = KspAirView::NoiseSource;
		Audio.Flags = KspFxAudioFlag::Loop | KspFxAudioFlag::Playing;
		Audio.Clip = TEXT("reentry_burn");
		Audio.ClipFile = NoiseFile;
		Audio.Volume = Air.Volume;
		Audio.Pitch = Air.Pitch;
		Audio.SpatialBlend = 0.0f;
	}
}

AActor* UKspAirFxView::GetHost(UWorld* World)
{
	if (!Host)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		Host = World->SpawnActor<AActor>(Params);
		USceneComponent* Root = NewObject<USceneComponent>(Host, TEXT("AirFx"));
		Root->SetMobility(EComponentMobility::Movable);
		Host->SetRootComponent(Root);
		Root->RegisterComponent();
	}
	return Host;
}

void UKspAirFxView::HideFlames()
{
	for (TPair<uint32, FFlame>& Flame : Flames)
	{
		if (UInstancedStaticMeshComponent* Copy = Flame.Value.Copy.Get())
		{
			Copy->SetVisibility(false);
		}
	}
	if (DepthCapture)
	{
		DepthCapture->bCaptureEveryFrame = false;
		DepthCapture->ShowOnlyComponents.Reset();
	}
	Shown = 0;
	Copies = 0;
}

void UKspAirFxView::UpdateFlames(UWorld* World, const FKspAirFx& Air, const FKspAirFxContext& Context)
{
	if (!(Air.Flags & KspAirFxFlag::Flames) || Context.bHidden || !Context.Parts || !World)
	{
		HideFlames();
		return;
	}
	if (!FlameMaterial)
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspReentryFlame.M_KspReentryFlame"));
		if (!Master)
		{
			return;
		}
		FlameMaterial = UMaterialInstanceDynamic::Create(Master, this);
		Load();
		FlameTexture = FlameFile.IsEmpty() ? nullptr : KspTexture::LoadFile(FlameFile, false, TA_Wrap, TA_Wrap);
		if (FlameTexture)
		{
			FlameMaterial->SetTextureParameterValue(TEXT("Flame"), FlameTexture);
		}
	}
	// ReplacementShaders: 20, 10 and 5 passes, the first pass of each the depth-only one: copies k = 1 .. N - 1 with t = k / N
	const int32 Passes = Air.ShaderLod <= 0 ? 20 : Air.ShaderLod == 1 ? 10 : 5;
	Copies = Passes - 1;
	Shown = 0;

	TSet<uint32> Seen;
	TArray<UStaticMeshComponent*> Originals;
	for (const TPair<uint32, FKspPartInstance>& Part : *Context.Parts)
	{
		for (const TWeakObjectPtr<USceneComponent>& Node : Part.Value.Nodes)
		{
			UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Node.Get());
			if (!Mesh || !Mesh->GetStaticMesh() || !Mesh->IsVisible() || (Mesh->GetOwner() && Mesh->GetOwner()->IsHidden()))
			{
				continue;
			}
			const uint32 Key = Mesh->GetUniqueID();
			Seen.Add(Key);
			Originals.Add(Mesh);
			FFlame& Flame = Flames.FindOrAdd(Key);
			UInstancedStaticMeshComponent* Copy = Flame.Copy.Get();
			if (Copy && (Flame.Copies != Copies || Copy->GetStaticMesh() != Mesh->GetStaticMesh()))
			{
				Copy->DestroyComponent();
				Copy = nullptr;
			}
			if (!Copy)
			{
				Copy = NewObject<UInstancedStaticMeshComponent>(Mesh->GetOwner());
				Copy->SetMobility(EComponentMobility::Movable);
				Copy->SetStaticMesh(Mesh->GetStaticMesh());
				Copy->SetupAttachment(Mesh);
				Copy->SetCastShadow(false);
				Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Copy->NumCustomDataFloats = 1;
				// the vertices move up to the flame's length (15 m) out of the mesh's own bounds
				Copy->BoundsScale = 1.0f + 2000.0f / FMath::Max(10.0f, Mesh->GetStaticMesh()->GetBounds().SphereRadius);
				for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
				{
					Copy->SetMaterial(Slot, FlameMaterial);
				}
				Copy->RegisterComponent();
				for (int32 K = 1; K < Passes; ++K)
				{
					const int32 Index = Copy->AddInstance(FTransform::Identity);
					Copy->SetCustomDataValue(Index, 0, float(K) / float(Passes), K == Passes - 1);
				}
				Flame.Mesh = Mesh;
				Flame.Copy = Copy;
				Flame.Copies = Copies;
			}
			Copy->SetVisibility(true);
			++Shown;
		}
	}
	for (auto It = Flames.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (UInstancedStaticMeshComponent* Copy = It.Value().Copy.Get())
			{
				if (It.Value().Mesh.IsValid())
				{
					Copy->SetVisibility(false);
					continue;
				}
				Copy->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}

	// FXCamera.LateUpdate: the velocity camera upstream of the target, half height max(camera distance, |vesselSize|)
	FBox Ship(ForceInit);
	for (const uint32 Id : Context.ActiveParts)
	{
		if (const FKspPartInstance* Part = Context.Parts->Find(Id))
		{
			for (const TWeakObjectPtr<USceneComponent>& Node : Part->Nodes)
			{
				if (const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Node.Get()); Mesh && Mesh->IsVisible())
				{
					Ship += Mesh->Bounds.GetBox();
				}
			}
		}
	}
	const double Size = Ship.IsValid ? Ship.GetSize().Size() : 500.0;
	const double Half = FMath::Max(FVector::Dist(Context.Camera, Context.Pivot), Size);
	const double Far = FMath::Max(5000.0, Half + Size);   // projectionRange 50 m
	const FRotator Facing = Air.Flow.Rotation();
	const FVector Eye = Context.Pivot - Air.Flow * Half;
	const bool bDepth = Context.bDepth;
	if (bDepth)
	{
		if (!DepthCapture)
		{
			AActor* Actor = GetHost(World);
			DepthTarget = NewObject<UTextureRenderTarget2D>(this);
			DepthTarget->RenderTargetFormat = RTF_R32f;
			DepthTarget->ClearColor = FLinearColor(1.0e9f, 0.0f, 0.0f, 0.0f);
			// occlusionMapResolution of AERO_FX_QUALITY 1
			DepthTarget->InitAutoFormat(512, 512);
			DepthCapture = NewObject<USceneCaptureComponent2D>(Actor);
			DepthCapture->SetMobility(EComponentMobility::Movable);
			DepthCapture->ProjectionType = ECameraProjectionMode::Orthographic;
			DepthCapture->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
			DepthCapture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
			DepthCapture->bCaptureOnMovement = false;
			DepthCapture->bAlwaysPersistRenderingState = false;
			DepthCapture->TextureTarget = DepthTarget;
			DepthCapture->SetupAttachment(Actor->GetRootComponent());
			DepthCapture->RegisterComponent();
		}
		DepthCapture->ShowOnlyComponents.Reset();
		for (UStaticMeshComponent* Mesh : Originals)
		{
			DepthCapture->ShowOnlyComponents.Add(Mesh);
		}
		DepthCapture->OrthoWidth = float(2.0 * Half);
		DepthCapture->SetWorldLocationAndRotation(Eye, Facing);
		DepthCapture->bCaptureEveryFrame = true;
		FlameMaterial->SetTextureParameterValue(TEXT("Depth"), DepthTarget);
	}
	else if (DepthCapture)
	{
		DepthCapture->bCaptureEveryFrame = false;
	}

	const FRotationMatrix Axes(Facing);
	const FVector Right = Axes.GetUnitAxis(EAxis::Y), Up = Axes.GetUnitAxis(EAxis::Z);
	const auto Set = [this](const TCHAR* Name, const FVector& V, float W)
	{
		FlameMaterial->SetVectorParameterValue(Name, FLinearColor(float(V.X), float(V.Y), float(V.Z), W));
	};
	// the game adds these layers in display values, Unreal in linear light: half the value is between the two for the sums of the
	// overlapping layers (0.25 to 1 in display values)
	FlameMaterial->SetScalarParameterValue(TEXT("Gain"), 0.5f);
	Set(TEXT("Flow"), Air.Flow, float(Time));
	FlameMaterial->SetVectorParameterValue(TEXT("Tint"), FLinearColor(Air.Color.R, Air.Color.G, Air.Color.B, Air.Intensity));
	FlameMaterial->SetVectorParameterValue(TEXT("P1"), FLinearColor(Air.Length, Air.EdgeFade, Air.Falloff1, Air.Falloff2));
	FlameMaterial->SetVectorParameterValue(TEXT("P2"), FLinearColor(Air.Falloff3, Air.Wobble, Air.Obliqueness, Air.TextureScale));
	// _FXProjectionBias 0.001
	FlameMaterial->SetVectorParameterValue(TEXT("P3"), FLinearColor(Air.TextureSpeed, 0.001f, float(Far * 0.01), bDepth ? 1.0f : 0.0f));
	Set(TEXT("CamPos"), Eye, 1.0f);
	Set(TEXT("CamRight"), Right, 0.0f);
	Set(TEXT("CamUp"), Up, 0.0f);
	Set(TEXT("CamFwd"), Air.Flow, float(Half));
}

void UKspAirFxView::UpdateLight(UWorld* World, const FKspAirFx& Air, const FKspAirFxContext& Context)
{
	// AerodynamicsFX.fxLight: a directional light along the air stream; its culling mask is the parts' layer
	const bool bOn = (Air.Flags & KspAirFxFlag::Light) != 0 && !Context.bHidden && Air.LightIntensity > 0.0f && World;
	if (bOn && !Glow)
	{
		AActor* Actor = GetHost(World);
		Glow = NewObject<UDirectionalLightComponent>(Actor);
		Glow->SetMobility(EComponentMobility::Movable);
		Glow->SetCastShadows(false);
		Glow->bAtmosphereSunLight = false;
		Glow->SetupAttachment(Actor->GetRootComponent());
		Glow->RegisterComponent();
		Glow->SetLightingChannels(false, true, false);
	}
	if (bOn != bLightOn && Context.Parts)
	{
		bLightOn = bOn;
	}
	if (!Glow)
	{
		return;
	}
	Glow->SetVisibility(bOn);
	if (!bOn)
	{
		return;
	}
	for (const TPair<uint32, FKspPartInstance>& Part : *Context.Parts)
	{
		for (const TWeakObjectPtr<USceneComponent>& Node : Part.Value.Nodes)
		{
			if (UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Node.Get()); Mesh && !Mesh->LightingChannels.bChannel1)
			{
				Mesh->SetLightingChannels(true, true, Mesh->LightingChannels.bChannel2);
			}
		}
	}
	Glow->SetWorldRotation(Air.Flow.Rotation());
	Glow->SetLightColor(Air.LightColor.ToFColor(false));
	Glow->SetIntensity(Air.LightIntensity * UKspSceneLight::UnitLux(World));
}

void UKspAirFxView::Update(UWorld* World, const FKspAirFx& Air, const FKspAirFxContext& Context)
{
	const double Before = FPlatformTime::Seconds();
	Last = Air;
	if (!Context.bPaused)
	{
		Time += Context.Dt;
	}
	UpdateFlames(World, Air, Context);
	UpdateLight(World, Air, Context);
	UpdateMs = (FPlatformTime::Seconds() - Before) * 1000.0;
}

void UKspAirFxView::Reset()
{
	for (TPair<uint32, FFlame>& Flame : Flames)
	{
		if (UInstancedStaticMeshComponent* Copy = Flame.Value.Copy.Get())
		{
			Copy->DestroyComponent();
		}
	}
	Flames.Reset();
	if (Host)
	{
		Host->Destroy();
		Host = nullptr;
	}
	DepthCapture = nullptr;
	Glow = nullptr;
	Last.Reset();
	Shown = Copies = SurfaceSystems = 0;
	bLightOn = false;
}
