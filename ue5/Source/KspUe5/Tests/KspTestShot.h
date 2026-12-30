#pragma once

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
