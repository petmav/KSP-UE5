#include "KspEditorScene.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspPartAssets.h"
#include "KspPartModel.h"
#include "KspShell.h"
#include "KspSimSubsystem.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** The hall's half width and height in cm: beyond the camera's longest distance plus the SPH's floor shift. */
	constexpr double HalfWidth = 6500.0, HallHeight = 7000.0;

	UMaterialInterface* Master(const TCHAR* Name)
	{
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Name, Name));
		if (!M)
		{
			UE_LOG(LogKspShell, Error, TEXT("master material %s is missing: run Scripts\\create_materials.ps1"), Name);
		}
		return M;
	}

	UStaticMesh* Shape(const TCHAR* Name)
	{
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Name, Name));
	}

	/** The part masters' "Color" is a display value (WP-UE-10d: linear = value ^ 2.2), the editor's own masters take a linear one. */
	FLinearColor Power(const FLinearColor& C, float Exponent)
	{
		return FLinearColor(FMath::Pow(FMath::Max(C.R, 0.0f), Exponent), FMath::Pow(FMath::Max(C.G, 0.0f), Exponent),
			FMath::Pow(FMath::Max(C.B, 0.0f), Exponent), C.A);
	}
}

void FKspEditorScene::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Sphere);
	Collector.AddReferencedObject(Cube);
	Collector.AddReferencedObject(Cylinder);
	Collector.AddReferencedObject(Cone);
	Collector.AddReferencedObject(MarkerMaster);
	Collector.AddReferencedObject(GizmoMaster);
	Collector.AddReferencedObject(HighlightMaster);
	Collector.AddReferencedObject(GhostMaster);
	Collector.AddReferencedObject(OpaqueMaster);
	Collector.AddReferencedObject(Shared);
	Collector.AddReferencedObjects(Instances);
}

UStaticMeshComponent* FKspEditorScene::NewMesh(AActor* Owner, UStaticMesh* Mesh, UMaterialInterface* Material)
{
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Owner);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(Mesh);
	if (Material)
	{
		Component->SetMaterial(0, Material);
	}
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCastShadow(false);
	Component->SetupAttachment(Owner->GetRootComponent());
	Component->RegisterComponent();
	return Component;
}

UMaterialInstanceDynamic* FKspEditorScene::Colour(UMaterialInterface* Parent, const FLinearColor& Value)
{
	if (!Parent)
	{
		return nullptr;
	}
	const FString Key = FString::Printf(TEXT("%s|%.3f,%.3f,%.3f,%.3f"), *Parent->GetName(), Value.R, Value.G, Value.B, Value.A);
	TObjectPtr<UMaterialInstanceDynamic>& Found = Instances.FindOrAdd(Key);
	if (!Found)
	{
		Found = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
		Found->SetVectorParameterValue(TEXT("Color"), Parent == OpaqueMaster ? Power(Value, 1.0f / 2.2f) : Value);
	}
	return Found;
}

UMaterialInstanceDynamic* FKspEditorScene::Ghost(UMaterialInterface* Source, float Opacity)
{
	if (!GhostMaster || !Source)
	{
		return nullptr;
	}
	const FString Key = FString::Printf(TEXT("ghost|%p|%.2f"), static_cast<const void*>(Source), Opacity);
	TObjectPtr<UMaterialInstanceDynamic>& Found = Instances.FindOrAdd(Key);
	if (!Found)
	{
		Found = UMaterialInstanceDynamic::Create(GhostMaster, GetTransientPackage());
		UTexture* Texture = nullptr;
		if (Source->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("MainTex")), Texture) && Texture)
		{
			Found->SetTextureParameterValue(TEXT("MainTex"), Texture);
		}
		FLinearColor Tint = FLinearColor::White;
		Source->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Color")), Tint);
		Found->SetVectorParameterValue(TEXT("Color"), Power(Tint, 2.2f));
		Found->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	}
	return Found;
}

void FKspEditorScene::Build(UWorld* World, int32 Facility, bool bGreyHall)
{
	Destroy();
	Sphere = Shape(TEXT("Sphere"));
	Cube = Shape(TEXT("Cube"));
	Cylinder = Shape(TEXT("Cylinder"));
	Cone = Shape(TEXT("Cone"));
	MarkerMaster = Master(TEXT("M_KspEditorMarker"));
	GizmoMaster = Master(TEXT("M_KspEditorGizmo"));
	HighlightMaster = Master(TEXT("M_KspEditorHighlight"));
	GhostMaster = Master(TEXT("M_KspEditorGhost"));
	OpaqueMaster = Master(TEXT("M_KspOpaque"));

	const auto NewRoot = [World](const TCHAR* Name)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		AActor* Actor = World->SpawnActor<AActor>(Params);
		USceneComponent* Root = NewObject<USceneComponent>(Actor, Name);
		Root->SetMobility(EComponentMobility::Movable);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorEnableCollision(false);
		return Actor;
	};
	Markers = NewRoot(TEXT("Markers"));
	if (!bGreyHall)
	{
		return;
	}
	Hall = NewRoot(TEXT("Hall"));

	// The hall: a floor with a 5 m grid for depth, four walls. Unity's floor is y = 0, UE's z = 0.
	const bool bSph = Facility == 2;
	const FLinearColor Floor = bSph ? FLinearColor(0.085f, 0.082f, 0.075f) : FLinearColor(0.07f, 0.075f, 0.082f);
	const auto Box = [&](const FVector& Centre, const FVector& SizeCm, const FLinearColor& Value)
	{
		UStaticMeshComponent* Component = NewMesh(Hall.Get(), Cube, Colour(OpaqueMaster, Value));
		Component->SetWorldLocation(Centre);
		Component->SetWorldScale3D(SizeCm / 100.0);
	};
	Box(FVector(0, 0, -50), FVector(2 * HalfWidth, 2 * HalfWidth, 100), Floor);
	const FLinearColor LineColour = Floor * 1.9f;
	for (double At = -HalfWidth + 500.0; At < HalfWidth; At += 500.0)
	{
		const double Width = FMath::IsNearlyZero(At) ? 8.0 : 3.0;
		Box(FVector(At, 0, 0.5), FVector(Width, 2 * HalfWidth, 1), LineColour);
		Box(FVector(0, At, 0.6), FVector(2 * HalfWidth, Width, 1), LineColour);
	}
	const FLinearColor Wall = bSph ? FLinearColor(0.11f, 0.115f, 0.12f) : FLinearColor(0.12f, 0.12f, 0.125f);
	for (const int32 Side : { -1, 1 })
	{
		Box(FVector(Side * (HalfWidth + 50), 0, HallHeight * 0.5), FVector(100, 2 * HalfWidth, HallHeight), Wall);
		Box(FVector(0, Side * (HalfWidth + 50), HallHeight * 0.5), FVector(2 * HalfWidth, 100, HallHeight), Wall * 0.85f);
		for (double At = -HalfWidth + 1000.0; At < HalfWidth; At += 1000.0)
		{
			Box(FVector(Side * HalfWidth, At, HallHeight * 0.5), FVector(30, 60, HallHeight), Wall * 0.6f);
			Box(FVector(At, Side * HalfWidth, HallHeight * 0.5), FVector(60, 30, HallHeight), Wall * 0.6f);
		}
	}

	const auto Light = [&](const FRotator& Rotation, float Lux, bool bShadows)
	{
		UDirectionalLightComponent* Component = NewObject<UDirectionalLightComponent>(Hall.Get());
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Hall->GetRootComponent());
		Component->SetIntensity(Lux);
		Component->CastShadows = bShadows;
		Component->RegisterComponent();
		Component->SetWorldRotation(Rotation);
	};
	// the camera starts looking towards +yaw ~ 70: a key light over its left shoulder, a weaker fill from the other side
	Light(FRotator(-50.0, 35.0, 0.0), 6.0f, true);
	Light(FRotator(-25.0, -130.0, 0.0), 2.5f, false);
	// THE EDITOR'S AMBIENT LIGHT: the one place that sets the collection's Ambient for this scene (the flight's sky writes it again every frame).
	// Sun with w = 0: no sun in the hall, so that the part masters (WP-UE-10d) are lit by the two lights above; AmbientGamma with w = 0: ksp.Light off
	Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
	if (Shared)
	{
		UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("Ambient"), FLinearColor(0.22f, 0.22f, 0.24f, 1.0f));
		UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("Sun"), FLinearColor(0.0f, 0.0f, 1.0f, 0.0f));
		UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("AmbientGamma"), FLinearColor(0.35f, 0.35f, 0.35f, 0.0f));
	}
}

void FKspEditorScene::Destroy()
{
	if (AActor* Actor = Hall.Get())
	{
		if (UWorld* World = Shared ? Actor->GetWorld() : nullptr)
		{
			// the collection's own default again for the scene that follows (the space center does not write it; both write Sun every frame)
			UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("Ambient"), FLinearColor(0.1f, 0.1f, 0.1f, 1.0f));
		}
		Actor->Destroy();
	}
	if (AActor* Actor = Markers.Get())
	{
		Actor->Destroy();
	}
	Hall.Reset();
	Markers.Reset();
	Nodes.Reset();
	Shafts.Reset();
	Heads.Reset();
	Rings.Reset();
	for (TWeakObjectPtr<UStaticMeshComponent>& C : Centres)
	{
		C.Reset();
	}
	for (int32 I = 0; I < 2; ++I)
	{
		Arrows[I].Reset();
		Tips[I].Reset();
	}
	Instances.Reset();
	NodesShown = HandlesShown = Highlighted = Ghosted = Overlaid = 0;
}

void FKspEditorScene::Line(UStaticMeshComponent* Component, const FVector& From, const FVector& To, double RadiusCm)
{
	const FVector Along = To - From;
	const double Length = Along.Size();
	Component->SetWorldLocationAndRotation((From + To) * 0.5, FRotationMatrix::MakeFromZ(Length > 0.0 ? Along / Length : FVector::UpVector).ToQuat());
	Component->SetWorldScale3D(FVector(RadiusCm / 50.0, RadiusCm / 50.0, Length / 100.0));
}

UProceduralMeshComponent* FKspEditorScene::NewRing()
{
	// a torus of radius 100 cm about z, tube radius 2.5 cm (scaled with the ring)
	constexpr int32 Segments = 72, Sides = 8;
	TArray<FVector> Positions, Normals;
	TArray<int32> Indices;
	for (int32 I = 0; I <= Segments; ++I)
	{
		const double A = 2.0 * PI * I / Segments;
		const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.0);
		for (int32 J = 0; J <= Sides; ++J)
		{
			const double B = 2.0 * PI * J / Sides;
			const FVector N = Out * FMath::Cos(B) + FVector(0.0, 0.0, FMath::Sin(B));
			Positions.Add(Out * 100.0 + N * 2.5);
			Normals.Add(N);
		}
	}
	for (int32 I = 0; I < Segments; ++I)
	{
		for (int32 J = 0; J < Sides; ++J)
		{
			const int32 A = I * (Sides + 1) + J, B = A + Sides + 1;
			Indices.Append({ A, A + 1, B, B, A + 1, B + 1 });
		}
	}
	UProceduralMeshComponent* Ring = NewObject<UProceduralMeshComponent>(Markers.Get());
	Ring->SetMobility(EComponentMobility::Movable);
	Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ring->SetCastShadow(false);
	Ring->SetupAttachment(Markers->GetRootComponent());
	Ring->RegisterComponent();
	Ring->CreateMeshSection(0, Positions, Indices, Normals, TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	return Ring;
}

void FKspEditorScene::Update(const FKspEditorView& View, const FKspEditorOverlays& Overlays)
{
	AActor* Owner = Markers.Get();
	if (!Owner)
	{
		return;
	}
	// ---- attach node spheres (EditorLogicBase.displayAttachNodeIcons): the sphere's radius is 0.5 m at scale 1 ----
	NodesShown = 0;
	for (const FKspEditorNode& Node : View.Nodes)
	{
		if (!Nodes.IsValidIndex(NodesShown))
		{
			Nodes.Add(NewMesh(Owner, Sphere, nullptr));
		}
		UStaticMeshComponent* Component = Nodes[NodesShown++].Get();
		FLinearColor Value = Node.Color;
		Value.A = Value.A <= 0.0f ? 0.6f : Value.A;
		Component->SetMaterial(0, Colour(MarkerMaster, Value));
		Component->SetWorldLocation(Node.Position);
		Component->SetWorldScale3D(FVector(Node.Scale));
		Component->SetVisibility(true);
	}
	for (int32 I = NodesShown; I < Nodes.Num(); ++I)
	{
		Nodes[I]->SetVisibility(false);
	}

	// ---- the handles, drawn where core picks them ----
	HandlesShown = 0;
	int32 Arrow = 0, Ring = 0;
	static const FLinearColor AxisColour[3] = { FLinearColor(0.9f, 0.15f, 0.1f, 0.9f), FLinearColor(0.2f, 0.85f, 0.15f, 0.9f), FLinearColor(0.15f, 0.4f, 1.0f, 0.9f) };
	const FLinearColor Hot(1.0f, 0.9f, 0.1f, 1.0f);
	for (const FKspEditorHandle& Handle : View.Handles)
	{
		if (!Handle.bVisible || View.Gizmo == 0)
		{
			continue;
		}
		++HandlesShown;
		const int32 Axis = View.Gizmo == 1 ? Handle.Axis / 2 : Handle.Axis;
		UMaterialInstanceDynamic* Material = Colour(GizmoMaster, Handle.bHovered || Handle.bDragged ? Hot : AxisColour[FMath::Clamp(Axis, 0, 2)]);
		if (View.Gizmo == 1)
		{
			if (!Shafts.IsValidIndex(Arrow))
			{
				Shafts.Add(NewMesh(Owner, Cylinder, nullptr));
				Heads.Add(NewMesh(Owner, Cone, nullptr));
			}
			UStaticMeshComponent* Shaft = Shafts[Arrow].Get();
			UStaticMeshComponent* Head = Heads[Arrow].Get();
			++Arrow;
			Shaft->SetMaterial(0, Material);
			Head->SetMaterial(0, Material);
			Line(Shaft, View.GizmoPosition, Handle.Position - Handle.Direction * Handle.Radius, Handle.Radius * 0.22);
			Head->SetWorldLocationAndRotation(Handle.Position, FRotationMatrix::MakeFromZ(Handle.Direction).ToQuat());
			Head->SetWorldScale3D(FVector(Handle.Radius / 50.0, Handle.Radius / 50.0, 2.0 * Handle.Radius / 100.0));
			Shaft->SetVisibility(true);
			Head->SetVisibility(true);
		}
		else
		{
			if (!Rings.IsValidIndex(Ring))
			{
				Rings.Add(NewRing());
			}
			UProceduralMeshComponent* Component = Rings[Ring++].Get();
			Component->SetMaterial(0, Material);
			Component->SetWorldLocationAndRotation(Handle.Position, FRotationMatrix::MakeFromZ(Handle.Direction).ToQuat());
			Component->SetWorldScale3D(FVector(Handle.Radius / 100.0));
			Component->SetVisibility(true);
		}
	}
	for (int32 I = Arrow; I < Shafts.Num(); ++I)
	{
		Shafts[I]->SetVisibility(false);
		Heads[I]->SetVisibility(false);
	}
	for (int32 I = Ring; I < Rings.Num(); ++I)
	{
		Rings[I]->SetVisibility(false);
	}

	// ---- CoM, CoT, CoL ----
	const struct
	{
		bool bShow;
		FVector Position, Direction;
		FLinearColor Value;
	} Items[3] = {
		{ Overlays.bCom && View.bCom, View.Com, FVector::ZeroVector, FLinearColor(1.0f, 0.95f, 0.1f, 0.85f) },
		{ Overlays.bCot && View.bCot, View.Cot, View.CotDirection, FLinearColor(1.0f, 0.15f, 0.9f, 0.85f) },
		{ Overlays.bCol && View.bCol, View.Col, View.ColDirection, FLinearColor(0.1f, 0.6f, 1.0f, 0.85f) },
	};
	for (int32 I = 0; I < 3; ++I)
	{
		if (!Centres[I].IsValid())
		{
			Centres[I] = NewMesh(Owner, Sphere, Colour(GizmoMaster, Items[I].Value));
			if (I > 0)
			{
				Arrows[I - 1] = NewMesh(Owner, Cylinder, Colour(GizmoMaster, Items[I].Value));
				Tips[I - 1] = NewMesh(Owner, Cone, Colour(GizmoMaster, Items[I].Value));
			}
		}
		Centres[I]->SetVisibility(Items[I].bShow);
		Centres[I]->SetWorldLocation(Items[I].Position);
		Centres[I]->SetWorldScale3D(FVector(0.5 - 0.08 * I));
		if (I > 0)
		{
			const FVector To = Items[I].Position + Items[I].Direction * 150.0;
			Line(Arrows[I - 1].Get(), Items[I].Position, To, 5.0);
			Tips[I - 1]->SetWorldLocationAndRotation(To, FRotationMatrix::MakeFromZ(Items[I].Direction.IsNearlyZero() ? FVector::UpVector : Items[I].Direction).ToQuat());
			Tips[I - 1]->SetWorldScale3D(FVector(0.3, 0.3, 0.35));
			Arrows[I - 1]->SetVisibility(Items[I].bShow);
			Tips[I - 1]->SetVisibility(Items[I].bShow);
		}
	}
}

void FKspEditorScene::UpdateParts(const FKspEditorView& View, UKspSimSubsystem& Sim)
{
	Highlighted = Ghosted = Overlaid = 0;
	for (const FKspEditorPart& Part : View.Parts)
	{
		FKspPartInstance* Instance = Sim.MutablePartInstance(Part.Id);
		if (!Instance || !Instance->Template)
		{
			continue;
		}
		float Opacity = Part.Opacity;
		if ((Part.Flags & KspEditorPartFlag::Detached) != 0 && Opacity >= 1.0f)
		{
			Opacity = 0.45f;
		}
		// Part.Highlight (Part.cs:7108-7131): the highlight is the part shaders' rim, _RimColor with _RimFalloff 2 (Part.cs:7146-7157). The
		// translucent copies of held and loose parts have no rim: they carry the overlay.
		const bool bHighlighted = Part.Highlight.A > 0.0f;
		KspPartModel::SetColours(*Instance, Instance->TemperatureColor, bHighlighted ? Part.Highlight : FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), 2.0f);
		UMaterialInstanceDynamic* Overlay = bHighlighted && Opacity < 1.0f ? Colour(HighlightMaster, Part.Highlight) : nullptr;
		for (int32 N = 0; N < Instance->Nodes.Num(); ++N)
		{
			UStaticMeshComponent* Component = Cast<UStaticMeshComponent>(Instance->Nodes[N].Get());
			if (!Component || !Instance->Template->Nodes.IsValidIndex(N))
			{
				continue;
			}
			const TArray<UMaterialInterface*>& Own = Instance->Template->Nodes[N].Materials;
			for (int32 M = 0; M < Own.Num(); ++M)
			{
				UMaterialInterface* Wanted = Instance->Material(N, M);
				if (Opacity < 1.0f && Wanted)
				{
					if (UMaterialInstanceDynamic* Translucent = Ghost(Wanted, Opacity))
					{
						Wanted = Translucent;
					}
				}
				if (Component->GetMaterial(M) != Wanted)
				{
					Component->SetMaterial(M, Wanted);
				}
			}
			if (Component->GetOverlayMaterial() != Overlay)
			{
				Component->SetOverlayMaterial(Overlay);
			}
			Highlighted += bHighlighted ? 1 : 0;
			Overlaid += Overlay ? 1 : 0;
			Ghosted += Opacity < 1.0f ? 1 : 0;
		}
	}
}
