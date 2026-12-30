#pragma once

#include "ProceduralMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "CoreMinimal.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"

/** Reads what a camera sees as linear scene colour. */
struct FKspShot
{
	ASceneCapture2D* Actor = nullptr;
	UTextureRenderTarget2D* Target = nullptr;
	/** The picture as a player's camera shows it (tone curve, 8 bit), for SavePng. */
	UTextureRenderTarget2D* Final = nullptr;
	bool bWarm = false;
	static constexpr int32 Width = 1280, Height = 720;

	FKspShot(UWorld* World)
	{
		Target = NewObject<UTextureRenderTarget2D>();
		Target->AddToRoot();
		Target->RenderTargetFormat = RTF_RGBA16f;
		Target->InitAutoFormat(Width, Height);
		Final = NewObject<UTextureRenderTarget2D>();
		Final->AddToRoot();
		// the window's kind of target: bytes as they are, and the tone mapper told that the display's gamma is 2.2. An sRGB typed target filled
		// from code keeps a display gamma of 1 (bForceLinearGamma), for which the tone mapper raises the picture to 2.2 and the card encodes
		// it once more: 0.06 came back as 0.026, every shadow was too dark (found by WP-UE-11f)
		Final->RenderTargetFormat = RTF_RGBA8;
		Final->TargetGamma = 2.2f;
		Final->InitAutoFormat(Width, Height);
		Actor = World->SpawnActor<ASceneCapture2D>();
		USceneCaptureComponent2D* Capture = Actor->GetCaptureComponent2D();
		Capture->TextureTarget = Target;
		Capture->CaptureSource = SCS_SceneColorHDR;
		Capture->bCaptureEveryFrame = false;
		Capture->bCaptureOnMovement = false;
		Capture->bAlwaysPersistRenderingState = true;
	}

	~FKspShot()
	{
		Target->RemoveFromRoot();
		Final->RemoveFromRoot();
	}

	/** The view of the last Take as a PNG. */
	bool SavePng(const FString& File)
	{
		TArray<FColor> Pixels = TakeFinal();
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(Width, Height, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		return FFileHelper::SaveArrayToFile(Png, *File);
	}

	/** The view of the last Take as the screen shows it, alpha 255. */
	TArray<FColor> TakeFinal()
	{
		USceneCaptureComponent2D* Capture = Actor->GetCaptureComponent2D();
		Capture->TextureTarget = Final;
		Capture->CaptureSource = SCS_FinalColorLDR;
		for (int32 I = 0; I < 2; ++I)
		{
			Capture->CaptureScene();
			FlushRenderingCommands();
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}
		TArray<FColor> Pixels;
		Final->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		Capture->TextureTarget = Target;
		Capture->CaptureSource = SCS_SceneColorHDR;
		for (FColor& P : Pixels)
		{
			P.A = 255;
		}
		return Pixels;
	}

	TArray<FLinearColor> Take(UWorld* World, const FVector& Location, const FRotator& Rotation, double VerticalFov)
	{
		USceneCaptureComponent2D* Capture = Actor->GetCaptureComponent2D();
		Actor->SetActorLocationAndRotation(Location, Rotation);
		Capture->FOVAngle = float(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalFov) * 0.5) * Width / Height)));
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		World->SendAllEndOfFrameUpdates();
		FlushRenderingCommands();
		// the first captures of a new view lack the atmosphere tables and streamed data: warm up, then read
		// a material's shaders are compiled when a draw first asks for them: draw, wait, then draw what is read
		for (int32 I = 0; I < (bWarm ? 2 : 8); ++I)
		{
			Capture->CaptureScene();
			FlushRenderingCommands();
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}
		bWarm = true;
		TArray<FLinearColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
		return Pixels;
	}
};

inline double MeanLuminance(const TArray<FLinearColor>& Pixels)
{
	double Sum = 0.0;
	for (const FLinearColor& P : Pixels)
	{
		Sum += 0.2126 * P.R + 0.7152 * P.G + 0.0722 * P.B;
	}
	return Pixels.IsEmpty() ? 0.0 : Sum / Pixels.Num();
}

inline bool NeedsRenderer(FAutomationTestBase& Test)
{
	if (FApp::CanEverRender())
	{
		return true;
	}
	Test.AddInfo(TEXT("skipped: no renderer (-nullrhi). Run Scripts\\test.ps1 -Filter <the test> -Render"));
	return false;
}
/**
 * WP-UE-62: a fairing seen from outside. The panels' outer wall is wound to the front and light; a picture's middle (the camera looks at the fairing's
 * middle) is neutral and light, and not what is there with the panels hidden.
 */
namespace KspFairingLook
{
	inline void CheckFacing(FAutomationTestBase& Test, const UProceduralMeshComponent& Panel)
	{
		const FProcMeshSection* Section = const_cast<UProceduralMeshComponent&>(Panel).GetProcMeshSection(0);
		if (!Test.TestNotNull(TEXT("a panel has its triangles"), Section))
		{
			return;
		}
		int32 Front = 0, Back = 0;
		for (int32 T = 0; T + 2 < Section->ProcIndexBuffer.Num(); T += 3)
		{
			const FProcMeshVertex& A = Section->ProcVertexBuffer[Section->ProcIndexBuffer[T]];
			const FProcMeshVertex& B = Section->ProcVertexBuffer[Section->ProcIndexBuffer[T + 1]];
			const FProcMeshVertex& C = Section->ProcVertexBuffer[Section->ProcIndexBuffer[T + 2]];
			// Unreal's front face: the side cross(v2 - v0, v1 - v0) points to
			const FVector Face = FVector::CrossProduct(C.Position - A.Position, B.Position - A.Position);
			(FVector::DotProduct(Face, A.Normal + B.Normal + C.Normal) > 0.0 ? Front : Back) += 1;
		}
		Test.AddInfo(FString::Printf(TEXT("panel triangles: %d wound as their normals, %d against"), Front, Back));
		Test.TestTrue(TEXT("the panel's faces are wound as its normals"), Front > 2 * Back);   // the rest: the thin edge faces, whose normals are those of the wall
	}

	inline FVector MiddleColour(const TArray<FColor>& Pixels)
	{
		FVector Sum = FVector::ZeroVector;
		for (int32 Y = FKspShot::Height / 2 - 5; Y <= FKspShot::Height / 2 + 5; ++Y)
		{
			for (int32 X = FKspShot::Width / 2 - 5; X <= FKspShot::Width / 2 + 5; ++X)
			{
				const FColor& C = Pixels[Y * FKspShot::Width + X];
				Sum += FVector(C.R, C.G, C.B);
			}
		}
		return Sum / 121.0;
	}

	/** The share of the picture whose colour differs by more than `Levels` in one channel. */
	inline double ChangedShare(const TArray<FColor>& A, const TArray<FColor>& B, int32 Levels)
	{
		int32 Changed = 0;
		for (int32 K = 0; K < A.Num(); ++K)
		{
			const int32 Most = FMath::Max3(FMath::Abs(A[K].R - B[K].R), FMath::Abs(A[K].G - B[K].G), FMath::Abs(A[K].B - B[K].B));
			Changed += Most > Levels ? 1 : 0;
		}
		return double(Changed) / FMath::Max(1, A.Num());
	}

	/** `Shot` has just taken the closed fairing with its middle in the picture's middle. A payload can be as grey as the shell in front of it, so
	 *  the middle's change is held against that of two pictures of the same view, and the shell's outline must change the picture too. */
	inline void CheckSolid(FAutomationTestBase& Test, FKspShot& Shot, TConstArrayView<const UProceduralMeshComponent*> Panels)
	{
		const TArray<FColor> WithPixels = Shot.TakeFinal();
		const TArray<FColor> AgainPixels = Shot.TakeFinal();
		for (const UProceduralMeshComponent* Panel : Panels)
		{
			const_cast<UProceduralMeshComponent*>(Panel)->SetVisibility(false);
		}
		FlushRenderingCommands();
		const TArray<FColor> WithoutPixels = Shot.TakeFinal();
		for (const UProceduralMeshComponent* Panel : Panels)
		{
			const_cast<UProceduralMeshComponent*>(Panel)->SetVisibility(true);
		}
		if (!Test.TestTrue(TEXT("the pictures have one size"), WithPixels.Num() == AgainPixels.Num() && WithPixels.Num() == WithoutPixels.Num()))
		{
			return;
		}
		const FVector With = MiddleColour(WithPixels), Without = MiddleColour(WithoutPixels);
		const double Noise = FVector::Distance(With, MiddleColour(AgainPixels));
		const double Share = ChangedShare(WithPixels, WithoutPixels, 12), NoiseShare = ChangedShare(WithPixels, AgainPixels, 12);
		Test.AddInfo(FString::Printf(TEXT("the fairing's middle %s, without its panels %s (the same view twice: %.2f apart); %.2f %% of the picture changes (twice: %.2f %%)"),
			*With.ToCompactString(), *Without.ToCompactString(), Noise, 100.0 * Share, 100.0 * NoiseShare));
		Test.TestTrue(TEXT("two pictures of one view are alike"), Noise < 1.0 && NoiseShare < 0.001);
		Test.TestTrue(TEXT("the middle of the closed fairing is light"), With.GetMin() > 90.0);
		Test.TestTrue(TEXT("and white, not the gold inside or the payload"), With.GetMax() - With.GetMin() < 45.0);
		Test.TestTrue(TEXT("and it is the panels one sees there"), FVector::Distance(With, Without) > 4.0);
		Test.TestTrue(TEXT("and the shell covers part of the picture"), Share > 0.01);
	}
}
