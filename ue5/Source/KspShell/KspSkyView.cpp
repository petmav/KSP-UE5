#include "KspSkyView.h"
#include "KspSceneLight.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "KspShell.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace
{
	// layers of a scaled body switched off one at a time, to find which of them draws an artefact (read when the body is spawned)
	TAutoConsoleVariable<int32> CVarKspScaledShell(TEXT("ksp.ScaledShell"), 1, TEXT("0: no atmosphere shell on scaled bodies"));
	TAutoConsoleVariable<int32> CVarKspScaledBump(TEXT("ksp.ScaledBump"), 1, TEXT("0: no normal map on scaled bodies"));
	TAutoConsoleVariable<int32> CVarKspScaledRamp(TEXT("ksp.ScaledRamp"), 1, TEXT("0: no aerial rim in the scaled bodies' own material"));

	/** The sun's illuminance, lux, as the scale spike and WP-UE-10. The Sun prefab's Light values are not extracted. */
	constexpr float SunLux = 10.0f;
	constexpr int32 SunIndex = 0;

	/** Unreal units per scaled unit: flight view (6,000 m) and map view (one scaled unit is 100 units, as the map camera). */
	constexpr double FlightUnit = KspSky::ScaledSpaceFactor * FKspAxis::CmPerMetre;
	constexpr double MapUnit = FKspAxis::CmPerMetre;

	/** Scaled radius x this is what the dominant body is drawn at while the terrain below it is still there: above its mountains. */
	constexpr double TerrainClearanceM = 7000.0;

	AActor* SpawnBare(UWorld* World)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		AActor* Actor = World->SpawnActor<AActor>(Params);
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Movable);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorEnableCollision(false);
		return Actor;
	}

	UMaterialInterface* Master(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Name, Name);
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *Path);
		if (!Material)
		{
			UE_LOG(LogKspShell, Warning, TEXT("sky: material %s is missing (Scripts\\create_materials.ps1)"), *Path);
		}
		return Material;
	}
}

void UKspSkyView::Init(UWorld* World, const FString& AssetRoot, const FString& RepoRoot)
{
	Clear();
	OwnWorld = World;
	Assets = NewObject<UKspSkyAssets>(this);
	const bool bAssets = Assets->Load(AssetRoot, RepoRoot);

	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	SunLight = World->SpawnActor<ADirectionalLight>(Params);
	SunLight->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(SunLight->GetLightComponent());
	Light->SetIntensity(SunLux);
	// Two lights for one sun. KSP lights surfaces with its own sunlight, not with light filtered through an atmosphere, but the engine
	// multiplies an atmosphere sun light by the atmosphere's transmittance (ground turns brown at a low sun). So this one lights the
	// surfaces and is not the atmosphere's; the second drives the sky and, with no lighting channel, lights nothing.
	Light->SetAtmosphereSunLight(false);
	Light->ForwardShadingPriority = 1;
	SkySun = World->SpawnActor<ADirectionalLight>(Params);
	SkySun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* AirLight = CastChecked<UDirectionalLightComponent>(SkySun->GetLightComponent());
	AirLight->SetIntensity(SunLux);
	AirLight->SetAtmosphereSunLight(true);
	AirLight->SetCastShadows(false);
	AirLight->SetLightingChannels(false, false, false);

	if (bAssets)
	{
		for (const FKspScaledBodyAsset& Body : Assets->Bodies())
		{
			SpawnBody(Body);
		}
		SpawnSky();
		UE_LOG(LogKspShell, Log, TEXT("sky: %s"), *DescribeStats());
	}
}

void UKspSkyView::Clear()
{
	for (const TPair<int32, FBody>& Pair : BodyActors)
	{
		if (IsValid(Pair.Value.Actor))
		{
			Pair.Value.Actor->Destroy();
		}
	}
	for (AActor* Actor : { SkyActor.Get(), static_cast<AActor*>(SunLight.Get()), static_cast<AActor*>(SkySun.Get()), AtmosphereActor.Get() })
	{
		if (IsValid(Actor))
		{
			Actor->Destroy();
		}
	}
	BodyActors.Reset();
	Opacities.Reset();
	Keep.Reset();
	SkyMaterials.Reset();
	OverlayMesh = nullptr;
	OverlayTexture = nullptr;
	OverlayRevision = 0;
	SkyActor = nullptr;
	SunLight = nullptr;
	SkySun = nullptr;
	AtmosphereActor = nullptr;
	Air = nullptr;
	Assets = nullptr;
	AirBody = INDEX_NONE;
	bHidesTerrain = false;
	Glare = 0.0f;
}

void UKspSkyView::SetOverlay(const FKspMapOverlay& Overlay, bool bMap)
{
	const FBody* Body = Overlay.bActive ? BodyActors.Find(Overlay.BodyId) : nullptr;
	UStaticMeshComponent* Base = Body && !Body->Parts.IsEmpty() ? Body->Parts[0].Get() : nullptr;
	if (!Base || Overlay.Pixels.Num() != Overlay.Width * Overlay.Height * 4 || Overlay.Pixels.IsEmpty())
	{
		if (OverlayMesh)
		{
			OverlayMesh->DestroyComponent();
			OverlayMesh = nullptr;
			OverlayRevision = 0;
		}
		return;
	}
	if (!OverlayMesh || OverlayMesh->GetAttachParent() != Base || OverlayRevision != Overlay.Revision)
	{
		UMaterialInterface* Parent = Master(TEXT("M_KspUnlitTranslucent"));
		if (!Parent)
		{
			return;
		}
		// the pixels as core has them, the first row the map's bottom row, as the bodies' own textures (tools/ksp_textures.py)
		OverlayTexture = UTexture2D::CreateTransient(Overlay.Width, Overlay.Height, PF_R8G8B8A8);
		OverlayTexture->SRGB = true;
		OverlayTexture->AddressX = TA_Wrap;
		OverlayTexture->AddressY = TA_Clamp;
		FTexture2DMipMap& Mip = OverlayTexture->GetPlatformData()->Mips[0];
		FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Overlay.Pixels.GetData(), Overlay.Pixels.Num());
		Mip.BulkData.Unlock();
		OverlayTexture->UpdateResource();
		if (OverlayMesh)
		{
			OverlayMesh->DestroyComponent();
		}
		OverlayMesh = NewObject<UStaticMeshComponent>(Body->Actor);
		OverlayMesh->SetMobility(EComponentMobility::Movable);
		OverlayMesh->SetStaticMesh(Base->GetStaticMesh());
		OverlayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OverlayMesh->SetCastShadow(false);
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, OverlayMesh);
		Material->SetTextureParameterValue(TEXT("MainTex"), OverlayTexture);
		for (int32 Slot = 0; Slot < OverlayMesh->GetNumMaterials(); ++Slot)
		{
			OverlayMesh->SetMaterial(Slot, Material);
		}
		OverlayMesh->SetupAttachment(Base);
		OverlayMesh->SetRelativeScale3D(FVector(1.002));
		OverlayMesh->RegisterComponent();
		OverlayRevision = Overlay.Revision;
	}
	OverlayMesh->SetHiddenInGame(!bMap);
}

UStaticMeshComponent* UKspSkyView::AddMesh(AActor* Actor, const FKspSkyNode& Node, UMaterialInterface* Material)
{
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Actor);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(Assets->Mesh(Node.Mesh));
	Component->SetMaterial(0, Material);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCastShadow(false);
	Component->SetupAttachment(Actor->GetRootComponent());
	Component->RegisterComponent();
	return Component;
}

UMaterialInstanceDynamic* UKspSkyView::MakeBodyMaterial(const FKspSkyNode& Node, const TCHAR* MasterName)
{
	const FKspSkyMaterial* In = Assets->Material(Node.Material);
	UMaterialInterface* Parent = Master(MasterName);
	if (!In || !Parent)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Parent, this);
	Keep.Add(Out);
	// every texture slot and colour of the game's material under its own name; a master takes the ones it has parameters for
	for (const TPair<FString, FString>& Slot : In->Textures)
	{
		const bool bData = Slot.Key == TEXT("_BumpMap") || Slot.Key == TEXT("_NoiseMap");
		if (Slot.Key == TEXT("_BumpMap") && CVarKspScaledBump.GetValueOnGameThread() == 0)
		{
			continue;
		}
		if (UTexture2D* Texture = Assets->Texture(Slot.Value, !bData))
		{
			Out->SetTextureParameterValue(FName(*Slot.Key), Texture);
		}
	}
	for (const TPair<FString, FLinearColor>& Colour : In->Colors)
	{
		// Unity's colours are gamma values; the masters work in linear light
		const FLinearColor& C = Colour.Value;
		Out->SetVectorParameterValue(FName(*Colour.Key), FLinearColor(FMath::Pow(C.R, 2.2f), FMath::Pow(C.G, 2.2f), FMath::Pow(C.B, 2.2f), C.A));
	}
	for (const TPair<FString, float>& Value : In->Floats)
	{
		Out->SetScalarParameterValue(FName(*Value.Key), Value.Value);
	}
	// only the RimAerial shaders have an aerial rim; the Simple ones carry the floats without a ramp
	Out->SetScalarParameterValue(TEXT("RimStrength"), In->Textures.Contains(TEXT("_rimColorRamp")) && CVarKspScaledRamp.GetValueOnGameThread() != 0 ? 1.0f : 0.0f);
	return Out;
}

void UKspSkyView::SpawnBody(const FKspScaledBodyAsset& Asset)
{
	if (Asset.Nodes.IsEmpty())
	{
		return;
	}
	FBody Body;
	Body.Actor = SpawnBare(OwnWorld);
	Keep.Add(Body.Actor);
	const bool bSun = Asset.FlightGlobalsIndex == SunIndex;
	const FKspSkyNode& Planet = Asset.Nodes[0];
	Body.Opaque = MakeBodyMaterial(Planet, bSun ? TEXT("M_KspSunSurface") : TEXT("M_KspScaled"));
	Body.Faded = bSun ? nullptr : MakeBodyMaterial(Planet, TEXT("M_KspScaledFade"));
	for (int32 N = 0; N < Asset.Nodes.Num(); ++N)
	{
		const FKspSkyNode& Node = Asset.Nodes[N];
		UMaterialInterface* Material = N == 0 ? static_cast<UMaterialInterface*>(Body.Opaque)
			: MakeBodyMaterial(Node, bSun ? TEXT("M_KspCorona") : TEXT("M_KspAtmoRim"));
		UStaticMeshComponent* Component = AddMesh(Body.Actor, Node, Material);
		if (UMaterialInstanceDynamic* Shell = N > 0 && !bSun ? Cast<UMaterialInstanceDynamic>(Material) : nullptr)
		{
			Shell->SetScalarParameterValue(TEXT("ShellScale"), float(Node.Scale));   // shell and planet meshes have the same radius
			Component->SetHiddenInGame(CVarKspScaledShell.GetValueOnGameThread() == 0);
		}
		// the prefab's root position is where the prefab was saved, not a placement: the planet node sits at the actor
		const double Scale = N == 0 ? Node.Scale : Node.Scale * Planet.Scale;
		Component->SetRelativeLocation(N == 0 ? FVector::ZeroVector : FKspAxis::DirectionToUe(Node.Position) * Planet.Scale);
		Component->SetRelativeRotation(FKspAxis::RotationToUe(Node.Rotation));
		Component->SetRelativeScale3D(FVector(Scale));
		Body.Parts.Add(Component);
		Keep.Add(Component);
	}
	Body.Actor->SetActorHiddenInGame(true);
	BodyActors.Add(Asset.FlightGlobalsIndex, Body);
}

void UKspSkyView::SpawnSky()
{
	if (Assets->GalaxyNodes().IsEmpty())
	{
		return;
	}
	SkyActor = SpawnBare(OwnWorld);
	for (const FKspSkyNode& Node : Assets->GalaxyNodes())
	{
		UMaterialInstanceDynamic* Material = MakeBodyMaterial(Node, TEXT("M_KspSky"));
		if (!Material)
		{
			continue;
		}
		SkyMaterials.Add(Material);
		UStaticMeshComponent* Component = AddMesh(SkyActor, Node, Material);
		Component->SetRelativeLocation(FKspAxis::DirectionToUe(Node.Position) * Assets->GalaxyScale());
		Component->SetRelativeRotation(FKspAxis::RotationToUe(Node.Rotation));
		Component->SetRelativeScale3D(FVector(Node.Scale * Assets->GalaxyScale()));
	}
}

const AActor* UKspSkyView::FindBody(int32 FlightGlobalsIndex) const
{
	const FBody* Body = BodyActors.Find(FlightGlobalsIndex);
	return Body ? Body->Actor.Get() : nullptr;
}

void UKspSkyView::Update(const FKspSkyFrame& Frame)
{
	if (!Assets)
	{
		return;
	}
	const FKspBodyState* Dominant = nullptr;
	const FKspBodyState* Sun = nullptr;
	for (const FKspBodyState& Body : Frame.Bodies)
	{
		Dominant = (Body.Flags & KspBodyFlag::Dominant) != 0 ? &Body : Dominant;
		Sun = Body.Id == SunIndex ? &Body : Sun;
	}
	bHidesTerrain = false;
	for (const FKspScaledBodyAsset& Asset : Assets->Bodies())
	{
		const FKspBodyState* State = Frame.Bodies.FindByPredicate([&](const FKspBodyState& B) { return B.Id == Asset.FlightGlobalsIndex; });
		FBody* Body = BodyActors.Find(Asset.FlightGlobalsIndex);
		if (!Body)
		{
			continue;
		}
		if (!State)
		{
			Body->Actor->SetActorHiddenInGame(true);
			Opacities.Add(Asset.FlightGlobalsIndex, 0.0f);
			continue;
		}
		PlaceBody(Asset, Frame, *State, Sun);
	}
	UpdateSky(Frame, Dominant, Sun);
	UpdateLight(Frame, Dominant);
	UpdateAtmosphere(Frame, Dominant);
}

void UKspSkyView::PlaceBody(const FKspScaledBodyAsset& Asset, const FKspSkyFrame& Frame, const FKspBodyState& State, const FKspBodyState* Sun)
{
	FBody& Body = BodyActors[Asset.FlightGlobalsIndex];
	const bool bDominant = (State.Flags & KspBodyFlag::Dominant) != 0;
	FVector Position;
	double Unit = FlightUnit;
	float Opacity = 1.0f, OceanOpacity = 1.0f;
	double Inflate = 1.0;
	if (Frame.bMap)
	{
		// ScaledSpace: positions / 6000, around the dominant body's scaled position
		Position = State.Position / KspSky::ScaledSpaceFactor;
		Unit = MapUnit;
	}
	else
	{
		const FVector True = Frame.Anchor.ToWorld(State.Position);
		const FVector Offset = True - Frame.CameraPosition;
		const double DistanceM = Offset.Size() / FKspAxis::CmPerMetre;
		Position = True;
		if (DistanceM > KspSky::ShellStartM)
		{
			const double Factor = KspSky::ImpostorDistance(DistanceM) / DistanceM;
			Position = Frame.CameraPosition + Offset * Factor;
			Unit *= Factor;
		}
		// the planet fade crossover of the body the PQS terrain belongs to
		const float Fade = bDominant && PlanetFadeOverride.IsSet() ? PlanetFadeOverride.GetValue() : State.PlanetFade;
		const bool bTerrain = bDominant && ((State.Flags & KspBodyFlag::PqsActive) != 0 || PlanetFadeOverride.IsSet());
		if (bTerrain)
		{
			const double Altitude = DistanceM - State.Radius;
			// KSP composites the PQS (faded by _PlanetOpacity) over the scaled planet (faded by _Opacity)
			Opacity = Fade * KspSky::ScaledFaderOpacity(Altitude, Asset.FadeStart, Asset.FadeEnd);
			const float OceanFade = PlanetFadeOverride.IsSet() ? Fade : Frame.OceanFade.Get(Fade);
			OceanOpacity = OceanFade * KspSky::ScaledFaderOpacity(Altitude, Asset.FadeStart, Asset.FadeEnd);
			bHidesTerrain = Opacity >= 1.0f && OceanOpacity >= 1.0f;   // only once the sphere covers it completely
			// while the terrain is there the sphere is drawn above it, afterwards it eases back to its true radius
			// (an ocean is there up to 150 km and its sphere is switched off at 160 km)
			const double Ease = Frame.OceanFade ? FMath::Clamp((Altitude - 150000.0) / 10000.0, 0.0, 1.0) : FMath::Clamp((Altitude - 120000.0) / 30000.0, 0.0, 1.0);
			Inflate = 1.0 + (TerrainClearanceM / State.Radius) * (Fade >= 1.0f && OceanFade >= 1.0f ? 1.0 - Ease : 1.0);
		}
	}
	if (bDominant && !Frame.bMap && !PlanetFadeOverride.IsSet() && (State.Flags & KspBodyFlag::PqsActive) == 0)
	{
		// a sphere that was switched off keeps some of its quads; the game has them at opacity 1, invisible
		bHidesTerrain = true;
	}
	Opacities.Add(Asset.FlightGlobalsIndex, Opacity);
	Body.Actor->SetActorHiddenInGame(Opacity <= 0.0f && OceanOpacity <= 0.0f);
	if (Opacity <= 0.0f && OceanOpacity <= 0.0f)
	{
		return;
	}
	// ScaledMovement.cs:85: the scaled body turns with the body
	Body.Actor->SetActorLocationAndRotation(Position, State.Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	Body.Actor->SetActorScale3D(FVector(Unit * Inflate));

	// The dominant body keeps the translucent material at every opacity in the flight view: the engine shades the atmosphere in front
	// of translucent and opaque surfaces differently, so a change of material at fade 1 would be a visible step.
	UMaterialInstanceDynamic* Surface = bDominant && !Frame.bMap && Body.Faded ? Body.Faded : Body.Opaque;
	if (Body.Parts[0]->GetMaterial(0) != Surface)
	{
		Body.Parts[0]->SetMaterial(0, Surface);
	}
	// the sun as seen from this body: MaterialSetDirection's role
	FVector ToSun = Frame.SunDirection;
	if (Sun && Sun->Id != State.Id)
	{
		ToSun = (Sun->Position - State.Position).GetSafeNormal();
	}
	for (UStaticMeshComponent* Component : Body.Parts)
	{
		if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(0)))
		{
			Material->SetVectorParameterValue(TEXT("SunDirection"), FLinearColor(ToSun.X, ToSun.Y, ToSun.Z, 0.0f));
			// what makes a white surface white: the glow of the air around a planet (M_KspAtmoRim) is a part of it
			Material->SetScalarParameterValue(TEXT("SunLux"), Frame.Light ? UE_PI : SunLux);
			Material->SetScalarParameterValue(TEXT("FadeOpacity"), Opacity);
			Material->SetScalarParameterValue(TEXT("AirInFront"), bSurfaceHaze && !bDominant && !Frame.bMap ? 1.0f : 0.0f);
			Material->SetScalarParameterValue(TEXT("OceanOpacity"), OceanOpacity);
			const FVector ToCentre = Position - Frame.CameraPosition;
			Material->SetVectorParameterValue(TEXT("PlanetCentre"), FLinearColor(ToCentre.X, ToCentre.Y, ToCentre.Z, State.Radius * FKspAxis::CmPerMetre * (Unit / FlightUnit)));
			Material->SetScalarParameterValue(TEXT("TrueSurface"), float((Inflate - 1.0) / (TerrainClearanceM / State.Radius)));
		}
	}
	for (int32 N = 1; N < Body.Parts.Num(); ++N)
	{
		if (Asset.FlightGlobalsIndex == SunIndex)
		{
			// SunCoronas.FixedUpdate (SunCoronas.cs:28-34): the quad's forward axis looks at the camera
			const FVector ToCamera = (Frame.CameraPosition - Position).GetSafeNormal();
			Body.Parts[N]->SetWorldRotation(FRotationMatrix::MakeFromXZ(ToCamera, FVector::UpVector).Rotator());
		}
		else
		{
			// from inside the atmosphere the sky component draws it, not the shell
			Body.Parts[N]->SetVisibility(Frame.bMap || !bDominant);
		}
	}
}

void UKspSkyView::UpdateSky(const FKspSkyFrame& Frame, const FKspBodyState* Dominant, const FKspBodyState* Sun)
{
	if (!SkyActor)
	{
		return;
	}
	// GalaxyCubeControl.LateUpdate (GalaxyCubeControl.cs:144-147): Planetarium.Rotation on the initial (identity) rotation
	SkyActor->SetActorLocationAndRotation(Frame.CameraPosition, Frame.PlanetariumRotation, false, nullptr, ETeleportType::TeleportPhysics);
	// a quad is 100 mesh units across
	const double HalfQuad = 50.0 * Assets->GalaxyNodes()[0].Scale * Assets->GalaxyScale();
	SkyActor->SetActorScale3D(FVector(KspSky::SkyHalfSizeM * FKspAxis::CmPerMetre / HalfQuad));

	const KspSky::FGalaxyParams& Params = Assets->GalaxyParams();
	bool bSunVisible = Sun != nullptr;
	double SunCamAngle = 0.0;
	if (bSunVisible)
	{
		// GalaxyCubeControl.LineOfSightToSun (GalaxyCubeControl.cs:149-163): no body between the camera and the sun
		const FVector Camera = Frame.bMap ? Frame.CameraPosition * KspSky::ScaledSpaceFactor : Frame.CameraPosition + Frame.Anchor.Origin;
		const FVector ToSun = Sun->Position - Camera;
		const double Length = ToSun.Size();
		const FVector Ray = ToSun / FMath::Max(Length, 1.0);
		for (const FKspBodyState& Body : Frame.Bodies)
		{
			if (Body.Id == Sun->Id)
			{
				continue;
			}
			const FVector Centre = Body.Position - Camera;
			const double Along = FVector::DotProduct(Centre, Ray);
			if (Along > 0.0 && Along < Length && (Centre - Ray * Along).Size() < Body.Radius * FKspAxis::CmPerMetre)
			{
				bSunVisible = false;
				break;
			}
		}
		SunCamAngle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Ray, Frame.CameraForward), -1.0, 1.0)));
	}
	Glare = KspSky::GalaxyGlareStep(Params, Glare, bSunVisible, SunCamAngle, Frame.VerticalFov);

	float AirFade = 0.0f;
	if (!Frame.bMap && Dominant)
	{
		if (const FKspBodyAtmosphere* Atmosphere = Assets->Atmosphere(Dominant->Id))
		{
			const FVector Up = Frame.CameraPosition - Frame.Anchor.ToWorld(Dominant->Position);
			const double Altitude = Up.Size() / FKspAxis::CmPerMetre - Dominant->Radius;
			const double SunUp = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Frame.SunDirection, Up.GetSafeNormal()), -1.0, 1.0)));
			AirFade = KspSky::GalaxyAirFade(Params, Atmosphere->PressureAtm(Altitude), SunUp);
		}
	}
	LastGalaxyFade = AirFade + Glare;
	const FLinearColor Gamma = KspSky::GalaxyColor(Params, LastGalaxyFade);
	const FLinearColor Linear(FMath::Pow(Gamma.R, 2.2f), FMath::Pow(Gamma.G, 2.2f), FMath::Pow(Gamma.B, 2.2f), 1.0f);
	for (UMaterialInstanceDynamic* Material : SkyMaterials)
	{
		Material->SetVectorParameterValue(TEXT("GalaxyColor"), Linear);
	}
}

void UKspSkyView::UpdateLight(const FKspSkyFrame& Frame, const FKspBodyState* Dominant)
{
	if (!SunLight)
	{
		return;
	}
	LightFactor = 1.0f;
	if (!Frame.bMap && Dominant && Dominant->Id != SunIndex && Dominant->Radius > 0.0)
	{
		const FVector Up = Frame.CameraPosition - Frame.Anchor.ToWorld(Dominant->Position);
		LightFactor = KspSky::SunHorizonFactor(Dominant->Radius, Up.Size() / FKspAxis::CmPerMetre - Dominant->Radius,
			FVector::DotProduct(Up.GetSafeNormal(), Frame.SunDirection));
	}
	// light travels from the sun towards the dominant body
	SunLight->SetActorRotation((-Frame.SunDirection).Rotation());
	SkySun->SetActorRotation((-Frame.SunDirection).Rotation());
	// MPC_Ksp.Sun.w: what a white surface facing the sun gets on top of the ambient, linear
	float White = SunLux * LightFactor / UE_PI;
	if (Frame.Light)
	{
		// Sun.cs's fade is core's
		LightFactor = Frame.Light->SunFade;
		White = UKspSceneLight::SetSun(*CastChecked<UDirectionalLightComponent>(SunLight->GetLightComponent()), *Frame.Light);
	}
	else
	{
		UDirectionalLightComponent* Surface = CastChecked<UDirectionalLightComponent>(SunLight->GetLightComponent());
		Surface->SetLightColor(FLinearColor::White);
		Surface->SetShadowAmount(1.0f);
		Surface->SetIntensity(SunLux * LightFactor);
	}
	if (!Shared)
	{
		Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
	}
	if (UMaterialParameterCollectionInstance* Values = Shared ? OwnWorld->GetParameterCollectionInstance(Shared) : nullptr)
	{
		const FVector& Sun = Frame.SunDirection;
		Values->SetVectorParameterValue(TEXT("Sun"), FLinearColor(Sun.X, Sun.Y, Sun.Z, White));
		// PQSMod_AerialPerspectiveMaterial.cs:49-53; heightFalloff 6.75 and atmosphereDepth 150 km on all seven bodies that have it
		const double Height = Dominant ? FVector::Dist(Frame.CameraPosition, Frame.Anchor.ToWorld(Dominant->Position)) / FKspAxis::CmPerMetre - Dominant->Radius : 0.0;
		Values->SetVectorParameterValue(TEXT("Air"), FLinearColor(float(FMath::Exp(-6.75 * Height / 150000.0)), 0.0f, 0.0f, 0.0f));
	}
}

void UKspSkyView::UpdateAtmosphere(const FKspSkyFrame& Frame, const FKspBodyState* Dominant)
{
	const FKspBodyAtmosphere* Atmosphere = Dominant ? Assets->Atmosphere(Dominant->Id) : nullptr;
	const bool bShow = Atmosphere && Atmosphere->bAtmosphere && !Frame.bMap;
	if (bShow && (!Air || AirBody != Dominant->Id))
	{
		if (!AtmosphereActor)
		{
			AtmosphereActor = SpawnBare(OwnWorld);
			Air = NewObject<USkyAtmosphereComponent>(AtmosphereActor);
			Air->SetMobility(EComponentMobility::Movable);
			Air->SetupAttachment(AtmosphereActor->GetRootComponent());
			Air->RegisterComponent();
		}
		AirBody = Dominant->Id;
		// ue5/DESIGN.md 3.3: a fit by construction, not KSP's scattering shader. Rayleigh follows the body's AtmosphereFromGround.waveLength
		// as 1 / lambda^4 (AtmosphereFromGround.cs:176), scaled so that Kerbin's air (the default wavelengths) has an Earth-like vertical
		// optical depth in green; its scale height is about the body's pressure scale height (the depth / 12.5: 5.6 km on Kerbin).
		const FKspScaledBodyAsset* Asset = Assets->Bodies().FindByPredicate([&](const FKspScaledBodyAsset& B) { return B.FlightGlobalsIndex == Dominant->Id; });
		const FVector Kerbin = FKspScaledBodyAsset().AirWaveLength, Wave = Asset ? Asset->AirWaveLength : Kerbin;
		const FVector3d Inverse(FMath::Pow(Wave.X, -4.0), FMath::Pow(Wave.Y, -4.0), FMath::Pow(Wave.Z, -4.0));
		const double HeightKm = Atmosphere->Depth / 12500.0, Unit = 0.1085 / HeightKm * FMath::Pow(Kerbin.Y, 4.0), Most = Inverse.GetMax();
		const FLinearColor Ratio(float(Inverse.X / Most), float(Inverse.Y / Most), float(Inverse.Z / Most));
		const float Scale = float(Unit * Most);
		Air->TransformMode = ESkyAtmosphereTransformMode::PlanetCenterAtComponentTransform;
		Air->BottomRadius = float(Dominant->Radius / 1000.0);
		Air->SetAtmosphereHeight(float(Atmosphere->Depth / 1000.0));
		Air->SetRayleighScattering(Ratio);
		Air->SetRayleighScatteringScale(Scale);
		Air->SetRayleighExponentialDistribution(float(HeightKm));
		// Km / Kr of AtmosphereFromGround.Reset (AtmosphereFromGround.cs:145-146) is 0.12, the same for all wavelengths; g from the material (_G -0.85)
		Air->SetMieScatteringScale(float(Unit * FMath::Pow(Kerbin.Z, -4.0)) * 0.12f);
		Air->SetMieExponentialDistribution(float(HeightKm / 4.0));
		Air->SetMieAnisotropy(0.85f);
		Air->MarkRenderStateDirty();
	}
	if (AtmosphereActor)
	{
		Air->SetVisibility(bShow);
		Air->SetAerialPespectiveViewDistanceScale(bSurfaceHaze ? 0.0f : 1.0f);
		if (bShow)
		{
			AtmosphereActor->SetActorLocation(Frame.Anchor.ToWorld(Dominant->Position));
		}
	}
}

FString UKspSkyView::DescribeStats() const
{
	return Assets ? FString::Printf(TEXT("%d scaled bodies, %d sky faces, %d meshes, %d textures, %d failed files"), BodyActors.Num(), SkyMaterials.Num(),
		Assets->NumMeshes(), Assets->NumTextures(), Assets->NumFailures()) : FString(TEXT("not initialised"));
}
