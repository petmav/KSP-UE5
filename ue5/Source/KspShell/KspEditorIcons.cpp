#include "KspEditorIcons.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "KspPartAssets.h"
#include "KspPartModel.h"
#include "Misc/App.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"

namespace
{
	/** The picture is rendered larger and averaged down, for smooth edges. */
	constexpr int32 Oversample = 2;

	float Display(float Linear)
	{
		const float C = FMath::Clamp(Linear, 0.0f, 1.0f);
		return C <= 0.0031308f ? C * 12.92f : 1.055f * FMath::Pow(C, 1.0f / 2.4f) - 0.055f;
	}

	/** One capture of the shown part; the read back comes later, so that the three captures wait for the GPU once. */
	void Take(USceneCaptureComponent2D& Capture, UTextureRenderTarget2D& Target, ESceneCaptureSource Source)
	{
		Capture.TextureTarget = &Target;
		Capture.CaptureSource = Source;
		Capture.CaptureScene();
	}

	bool Read(UTextureRenderTarget2D& Target, TArray<FLinearColor>& Out)
	{
		FTextureRenderTargetResource* Resource = Target.GameThread_GetRenderTargetResource();
		// RCM_MinMax: the values as they are (normals are negative, depths large)
		return Resource && Resource->ReadLinearColorPixels(Out, FReadSurfaceDataFlags(RCM_MinMax));
	}
}

void FKspEditorIcons::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (TPair<uint32, FIcon>& Pair : Icons)
	{
		Collector.AddReferencedObject(Pair.Value.Picture);
	}
}

void FKspEditorIcons::Destroy()
{
	if (ASceneCapture2D* Actor = Capture.Get())
	{
		Actor->Destroy();
	}
	Capture.Reset();
	Icons.Reset();
	Queue.Reset();
	Rendered = 0;
}

const FSlateBrush* FKspEditorIcons::Icon(uint32 ModelId)
{
	if (const FIcon* Found = Icons.Find(ModelId))
	{
		return Found->bDone && Found->Brush ? Found->Brush.Get() : nullptr;
	}
	Icons.Add(ModelId);
	Queue.Add(ModelId);
	return nullptr;
}

TArray<FKspEditorIconStats> FKspEditorIcons::Stats() const
{
	TArray<FKspEditorIconStats> Out;
	for (const TPair<uint32, FIcon>& Pair : Icons)
	{
		if (Pair.Value.Picture)
		{
			Out.Add(Pair.Value.Stats);
		}
	}
	return Out;
}

void FKspEditorIcons::Tick(UWorld* World, UKspPartAssets& Assets, int32 Budget)
{
	if (!FApp::CanEverRender())
	{
		return;
	}
	// a material draws as the engine's grey default until its shaders exist
	if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
	{
		return;
	}
	while (Budget-- > 0 && !Queue.IsEmpty())
	{
		const uint32 ModelId = Queue[0];
		Queue.RemoveAt(0);
		if (!Render(World, Assets, ModelId))
		{
			Queue.Insert(ModelId, 0);
			break;
		}
	}
}

bool FKspEditorIcons::Render(UWorld* World, UKspPartAssets& Assets, uint32 ModelId)
{
	FIcon& Icon = Icons.FindChecked(ModelId);
	const FKspPartTemplate& Template = Assets.GetTemplate(ModelId);
	// a part with variants is pictured in its base variant (EditorPartIcon.cs:354): that variant's textures, and only its objects
	const FKspPartLook* Look = nullptr;
	FKspVariantLook Variant;
	for (int32 V = 0, Count = FKspModels::VariantCount(ModelId); V < Count; ++V)
	{
		if (FKspModels::VariantLook(ModelId, V, Variant) && Variant.bDefault)
		{
			Look = &Assets.GetLook(ModelId, V);
			break;
		}
	}
	// loading the template may have started a compile: captured now, the icon would show the engine's default material for good
	if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
	{
		return false;
	}

	// a copy of the part far above the hall, shown to this capture alone
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	AActor* Actor = World->SpawnActor<AActor>(Params);
	USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Icon"));
	Root->SetMobility(EComponentMobility::Movable);
	Actor->SetRootComponent(Root);
	Root->RegisterComponent();
	const FVector Stage(0.0, 0.0, 100000.0);
	Actor->SetActorLocation(Stage);

	TArray<USceneComponent*> Components;
	Components.SetNumZeroed(Template.Nodes.Num());
	FBox Bounds(ForceInit);
	TArray<UStaticMeshComponent*> Meshes;
	for (int32 N = 0; N < Template.Nodes.Num(); ++N)
	{
		const FKspPartNodeTemplate& Node = Template.Nodes[N];
		if (!Node.bKeep)
		{
			continue;
		}
		USceneComponent* Component = nullptr;
		if (Node.Mesh && !Node.bIconHidden && !(Look && Look->Hidden.Contains(N)))
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
			Mesh->SetStaticMesh(Node.Mesh);
			for (int32 M = 0; M < Node.Materials.Num(); ++M)
			{
				UMaterialInterface* Varied = Look ? Look->Material(N, M) : nullptr;
				Mesh->SetMaterial(M, Varied ? Varied : Node.Materials[M]);
			}
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCastShadow(false);
			Meshes.Add(Mesh);
			Component = Mesh;
		}
		else
		{
			Component = NewObject<USceneComponent>(Actor);
		}
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Components.IsValidIndex(Node.Parent) && Components[Node.Parent] ? Components[Node.Parent] : Root);
		KspPartModel::SetLocal(*Component, Node.Local);
		Component->RegisterComponent();
		Components[N] = Component;
	}
	for (const UStaticMeshComponent* Mesh : Meshes)
	{
		Bounds += Mesh->Bounds.GetBox();
	}
	if (!Bounds.IsValid)
	{
		Actor->Destroy();
		Icon.bDone = true;   // the part draws nothing
		return true;
	}

	if (!Capture.IsValid())
	{
		ASceneCapture2D* Made = World->SpawnActor<ASceneCapture2D>(Params);
		USceneCaptureComponent2D* Component = Made->GetCaptureComponent2D();
		Component->bCaptureEveryFrame = false;
		Component->bCaptureOnMovement = false;
		Component->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		Component->FOVAngle = 20.0f;
		Capture = Made;
	}
	USceneCaptureComponent2D* Component = Capture->GetCaptureComponent2D();
	Component->ShowOnlyActors.Reset();
	Component->ShowOnlyActors.Add(Actor);
	// seen from the front, a little from the side and above, the whole bounding sphere in the picture
	const FRotator View(-18.0, 35.0, 0.0);
	const double Radius = FMath::Max(Bounds.GetExtent().Size(), 10.0);
	const double Distance = Radius / FMath::Sin(FMath::DegreesToRadians(10.0));
	Capture->SetActorLocationAndRotation(Bounds.GetCenter() - View.Vector() * Distance, View);
	World->SendAllEndOfFrameUpdates();

	constexpr int32 Large = Size * Oversample;
	const auto NewTarget = [](ETextureRenderTargetFormat Format)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
		Target->RenderTargetFormat = Format;
		Target->InitAutoFormat(Large, Large);
		return Target;
	};
	TArray<FLinearColor> Colours, Normals, Depths;
	UTextureRenderTarget2D* ColourTarget = NewTarget(RTF_RGBA16f);
	UTextureRenderTarget2D* NormalTarget = NewTarget(RTF_RGBA16f);
	UTextureRenderTarget2D* DepthTarget = NewTarget(RTF_RGBA32f);
	Take(*Component, *ColourTarget, SCS_BaseColor);
	Take(*Component, *NormalTarget, SCS_Normal);
	Take(*Component, *DepthTarget, SCS_SceneDepth);
	const bool bRead = Read(*ColourTarget, Colours) && Read(*NormalTarget, Normals) && Read(*DepthTarget, Depths);
	Component->ShowOnlyActors.Reset();
	Component->TextureTarget = nullptr;
	Actor->Destroy();
	if (!bRead || Colours.Num() != Large * Large || Normals.Num() != Large * Large || Depths.Num() != Large * Large)
	{
		// the list keeps showing the title; a few more tries
		Icon.bDone = ++Icon.FailedReads >= 3;
		return Icon.bDone;
	}

	// a light from the camera's upper left over an even fill, in display values as the game's gamma space lighting
	const FVector Light = (-View.Vector() + FRotationMatrix(View).GetScaledAxis(EAxis::Z) * 0.7 - FRotationMatrix(View).GetScaledAxis(EAxis::Y) * 0.5).GetSafeNormal();
	const float Behind = float(Distance + 2.0 * Radius);
	TArray<FColor> Pixels;
	Pixels.SetNumZeroed(Size * Size);
	int32 Covered = 0;
	uint8 BorderAlpha = 0;
	double Brightness = 0.0;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			FLinearColor Sum(0.0f, 0.0f, 0.0f, 0.0f);
			for (int32 J = 0; J < Oversample * Oversample; ++J)
			{
				const int32 At = (Y * Oversample + J / Oversample) * Large + X * Oversample + J % Oversample;
				if (Depths[At].R <= 0.0f || Depths[At].R > Behind)
				{
					continue;   // no part here
				}
				const FVector Normal = FVector(Normals[At].R, Normals[At].G, Normals[At].B).GetSafeNormal();
				const float Shade = 0.45f + 0.6f * float(FMath::Max(0.0, FVector::DotProduct(Normal, Light)));
				Sum.R += FMath::Min(Display(Colours[At].R) * Shade, 1.0f);
				Sum.G += FMath::Min(Display(Colours[At].G) * Shade, 1.0f);
				Sum.B += FMath::Min(Display(Colours[At].B) * Shade, 1.0f);
				Sum.A += 1.0f;
			}
			if (Sum.A <= 0.0f)
			{
				continue;
			}
			const float R = Sum.R / Sum.A, G = Sum.G / Sum.A, B = Sum.B / Sum.A, A = Sum.A / (Oversample * Oversample);
			FColor& Pixel = Pixels[Y * Size + X];
			Pixel = FColor(uint8(R * 255.0f + 0.5f), uint8(G * 255.0f + 0.5f), uint8(B * 255.0f + 0.5f), uint8(A * 255.0f + 0.5f));
			++Covered;
			Brightness += (R + G + B) / 3.0;
			if (X == 0 || Y == 0 || X == Size - 1 || Y == Size - 1)
			{
				BorderAlpha = FMath::Max(BorderAlpha, Pixel.A);
			}
		}
	}
	Icon.bDone = true;
	Icon.Stats = FKspEditorIconStats();
	Icon.Stats.BorderAlpha = BorderAlpha;
	Icon.Stats.Coverage = float(Covered) / float(Size * Size);
	Icon.Stats.MeanBrightness = Covered ? float(Brightness / Covered) : 0.0f;

	Icon.Picture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Icon.Picture)
	{
		return true;
	}
	Icon.Picture->SRGB = true;
	Icon.Picture->NeverStream = true;
	FTexture2DMipMap& Mip = Icon.Picture->GetPlatformData()->Mips[0];
	FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	Mip.BulkData.Unlock();
	Icon.Picture->UpdateResource();

	Icon.Brush = MakeShared<FSlateBrush>();
	Icon.Brush->SetResourceObject(Icon.Picture);
	Icon.Brush->ImageSize = FVector2D(Size, Size);
	Icon.Brush->DrawAs = ESlateBrushDrawType::Image;
	++Rendered;
	return true;
}
