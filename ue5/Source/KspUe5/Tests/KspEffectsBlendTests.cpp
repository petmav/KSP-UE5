// The particles' pass (WP-UE-16e) against the game's blending computed on the CPU (KspFxReference.h). Both need a renderer:
//   Scripts\test.ps1 -Filter KspUe5.Effects.Blend -Render
//   Scripts\test.ps1 -Filter KspUe5.Effects.Climb -Render     needs the game's parts and ue5/GameAssets as well
#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "KspEffectsView.h"
#include "KspFxReference.h"
#include "KspInputDevice.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspTexture.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UObject/UObjectIterator.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** The window's picture: tone mapped, display values, 8 bit. The other targets a view can have as well. */
	struct FDisplayShot
	{
		static constexpr int32 Width = 1280, Height = 720;
		ASceneCapture2D* Actor = nullptr;
		UTextureRenderTarget2D* Window = nullptr;
		/** Holds linear values through an sRGB view: the targets of FKspShot::SavePng. */
		UTextureRenderTarget2D* Srgb = nullptr;
		UTextureRenderTarget2D* Float = nullptr;

		static UTextureRenderTarget2D* Make(ETextureRenderTargetFormat Format, float Gamma)
		{
			UTextureRenderTarget2D* T = NewObject<UTextureRenderTarget2D>();
			T->AddToRoot();
			T->RenderTargetFormat = Format;
			T->TargetGamma = Gamma;
			T->InitAutoFormat(Width, Height);
			return T;
		}

		explicit FDisplayShot(UWorld* World)
		{
			Window = Make(RTF_RGBA8, 2.2f);
			Srgb = Make(RTF_RGBA8_SRGB, 0.0f);
			Float = Make(RTF_RGBA32f, 0.0f);
			Actor = World->SpawnActor<ASceneCapture2D>();
			USceneCaptureComponent2D* C = Actor->GetCaptureComponent2D();
			C->bCaptureEveryFrame = false;
			C->bCaptureOnMovement = false;
			C->bAlwaysPersistRenderingState = true;
		}

		~FDisplayShot()
		{
			for (UTextureRenderTarget2D* T : { Window, Srgb, Float })
			{
				T->RemoveFromRoot();
			}
		}

		void Look(const FVector& Location, const FQuat& Rotation, double VerticalFov)
		{
			Actor->SetActorLocationAndRotation(Location, Rotation);
			Actor->GetCaptureComponent2D()->FOVAngle =
				float(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalFov) * 0.5) * Width / Height)));
		}

		void Capture(UTextureRenderTarget2D* Target, ESceneCaptureSource Source, int32 Times)
		{
			USceneCaptureComponent2D* C = Actor->GetCaptureComponent2D();
			C->TextureTarget = Target;
			C->CaptureSource = Source;
			Actor->GetWorld()->SendAllEndOfFrameUpdates();
			for (int32 I = 0; I < Times; ++I)
			{
				C->CaptureScene();
				FlushRenderingCommands();
				if (GShaderCompilingManager)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
			}
		}

		TArray<FVector3f> Display(UTextureRenderTarget2D* Target, int32 Times = 2, const FString& Png = FString())
		{
			Capture(Target, SCS_FinalColorLDR, Times);
			TArray<FColor> Pixels;
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
			TArray<FVector3f> Out;
			Out.Reserve(Pixels.Num());
			for (FColor& P : Pixels)
			{
				P.A = 255;
				Out.Emplace(P.R / 255.0f, P.G / 255.0f, P.B / 255.0f);
			}
			if (!Png.IsEmpty())
			{
				Save(Out, Png);
			}
			return Out;
		}

		static void Save(const TArray<FVector3f>& Pixels, const FString& Png)
		{
			TArray<FColor> Bytes;
			for (const FVector3f& P : Pixels)
			{
				Bytes.Emplace(uint8(FMath::RoundToInt(P.X * 255.0f)), uint8(FMath::RoundToInt(P.Y * 255.0f)), uint8(FMath::RoundToInt(P.Z * 255.0f)), 255);
			}
			TArray64<uint8> File;
			FImageUtils::PNGCompressImageArray(Width, Height, TArrayView64<const FColor>(Bytes.GetData(), Bytes.Num()), File);
			FFileHelper::SaveArrayToFile(File, *Png);
		}

		/** Centimetres along the view axis. */
		TArray<float> Depth()
		{
			Capture(Float, SCS_SceneDepth, 2);
			TArray<FLinearColor> Pixels;
			Float->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
			TArray<float> Out;
			Out.Reserve(Pixels.Num());
			for (const FLinearColor& P : Pixels)
			{
				Out.Add(P.R > 0.0f ? P.R : 1e12f);
			}
			return Out;
		}
	};

	FVector3f MeanOf(const TArray<FVector3f>& Pixels, const FIntPoint& Middle, int32 Half = 12)
	{
		FVector3f Sum = FVector3f::ZeroVector;
		for (int32 Y = Middle.Y - Half; Y < Middle.Y + Half; ++Y)
		{
			for (int32 X = Middle.X - Half; X < Middle.X + Half; ++X)
			{
				Sum += Pixels[Y * FDisplayShot::Width + X];
			}
		}
		return Sum / float(4 * Half * Half);
	}

	float Largest(const FVector3f& V) { return FMath::Max3(FMath::Abs(V.X), FMath::Abs(V.Y), FMath::Abs(V.Z)); }

	UTexture2D* Plain(const FColor& Color, bool bSrgb)
	{
		TArray<FColor> Texels;
		Texels.Init(Color, 16);
		const TConstArrayView64<uint8> Level(reinterpret_cast<const uint8*>(Texels.GetData()), Texels.Num() * 4);
		return KspTexture::Create(4, 4, PF_B8G8R8A8, MakeArrayView(&Level, 1), bSrgb, TA_Wrap, TA_Wrap);
	}
}

/**
 * Known stacks of layers over a bright and a dark background. The backgrounds are what the picture shows without the layers, so the test
 * holds whatever the tone curve does. The layers are made up here (no game data).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsBlendTest, "KspUe5.Effects.Blend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsBlendTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	FKspTestWorld World;
	FDisplayShot Shot(World.World);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Unlit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspUnlit.M_KspUnlit"));
	if (!TestNotNull(TEXT("the engine's cube"), Cube) || !TestNotNull(TEXT("M_KspUnlit"), Unlit))
	{
		return false;
	}
	auto Block = [&](const FVector& At, const FVector& Metres, uint8 Grey)
	{
		AStaticMeshActor* Actor = World.World->SpawnActor<AStaticMeshActor>();
		Actor->SetMobility(EComponentMobility::Movable);
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Unlit, Actor);
		Material->SetTextureParameterValue(TEXT("MainTex"), Plain(FColor(Grey, Grey, uint8(FMath::Min(255, Grey + 12)), 255), true));
		Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
		Actor->GetStaticMeshComponent()->SetMaterial(0, Material);
		Actor->SetActorLocation(At);
		Actor->SetActorScale3D(Metres);
	};
	// the camera at the origin looks along +X: a dark wall on the left, a bright one on the right, 50 m away, and a pillar in front, 5 m away
	Shot.Look(FVector::ZeroVector, FQuat::Identity, 60.0);
	Block(FVector(5000.0, -5000.0, 0.0), FVector(1.0, 100.0, 100.0), 60);
	Block(FVector(5000.0, 5000.0, 0.0), FVector(1.0, 100.0, 100.0), 200);
	Block(FVector(500.0, 0.0, 0.0), FVector(0.5, 0.5, 20.0), 120);

	const TSharedRef<FKspFxViewExtension, ESPMode::ThreadSafe> Pass = FSceneViewExtensions::NewExtension<FKspFxViewExtension>(World.World);
	const FColor Texel(200, 220, 240, 160);
	// the same bytes in a texture marked sRGB and in one that is not: the pass reads what is stored
	UTexture2D* Textures[2] = { Plain(Texel, true), Plain(Texel, false) };
	const TSharedPtr<const FKspFxTexture, ESPMode::ThreadSafe> Views[2] = { FKspFxTexture::Make(Textures[0]), FKspFxTexture::Make(Textures[1]) };
	const FVector4f Stored = FVector4f(Texel.R, Texel.G, Texel.B, Texel.A) / 255.0f;

	struct FStack
	{
		const TCHAR* Name;
		/** Blend, layers, vertex colour, tint. */
		struct FLayer
		{
			EKspFxBlend Blend;
			int32 Count;
			FColor Color;
			FLinearColor Tint;
		};
		TArray<FLayer> Layers;
		FKspFxSmokeLook Look;
	};
	const TArray<FStack> Stacks = {
		{ TEXT("soft additive x 10, thin"), { { EKspFxBlend::AdditiveSoft, 10, FColor(255, 255, 255, 28), FLinearColor(1, 1, 1, 1) } } },
		{ TEXT("soft additive x 10, thick"), { { EKspFxBlend::AdditiveSoft, 10, FColor(255, 255, 255, 80), FLinearColor(1, 1, 1, 1) } } },
		{ TEXT("additive x 5"), { { EKspFxBlend::Additive, 5, FColor(255, 160, 60, 64), FLinearColor(0.5f, 0.5f, 0.5f, 0.39f) } } },
		{ TEXT("alpha x 6"), { { EKspFxBlend::Alpha, 6, FColor(220, 220, 230, 90), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f) } } },
		{ TEXT("smoke behind a flame"), { { EKspFxBlend::Alpha, 4, FColor(200, 200, 200, 120), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f) },
			{ EKspFxBlend::Additive, 6, FColor(255, 200, 120, 90), FLinearColor(0.54f, 0.54f, 0.54f, 0.39f) } } },
		{ TEXT("flame behind smoke"), { { EKspFxBlend::Additive, 6, FColor(255, 200, 120, 90), FLinearColor(0.54f, 0.54f, 0.54f, 0.39f) },
			{ EKspFxBlend::Alpha, 4, FColor(200, 200, 200, 120), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f) } } },
		// the shell's deviation: it changes the smoke and leaves the flame
		{ TEXT("flame behind denser, lifted smoke"), { { EKspFxBlend::Additive, 6, FColor(255, 200, 120, 90), FLinearColor(0.54f, 0.54f, 0.54f, 0.39f) },
			{ EKspFxBlend::Alpha, 6, FColor(140, 140, 150, 40), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f) } }, { 2.0f, 1.8f } },
	};
	auto MakeList = [&](const FStack& Stack, double Distance)
	{
		const TSharedRef<FKspFxDrawList, ESPMode::ThreadSafe> List = MakeShared<FKspFxDrawList, ESPMode::ThreadSafe>();
		int32 Which = 0;
		for (const FStack::FLayer& Layer : Stack.Layers)
		{
			FKspFxBatch& Batch = List->Batches.AddDefaulted_GetRef();
			// the layers behind come first: an earlier batch is farther away
			Batch.Base = Batch.Middle = FVector(Distance - 10.0 * Which, 0.0, 0.0);
			Batch.Texture = Views[Which & 1];
			Batch.Source = Textures[Which & 1];
			Batch.Tint = Layer.Tint;
			Batch.Blend = Layer.Blend;
			Batch.First = List->Quads.Num();
			Batch.Num = Layer.Count;
			++Which;
			for (int32 I = 0; I < Layer.Count; ++I)
			{
				FKspFxQuad& Quad = List->Quads.AddDefaulted_GetRef();
				Quad.Centre = FVector3f(float(-I), 0.0f, 0.0f);
				Quad.Right = FVector3f(0.0f, float(Distance * 0.8), 0.0f);
				Quad.Top = FVector3f(0.0f, 0.0f, float(Distance * 0.3));
				Quad.Uv = FVector2f::ZeroVector;
				Quad.UvSize = FVector2f(1.0f, 1.0f);
				Quad.Color = Layer.Color;
			}
		}
		// shuffled on purpose: Sort has to put the far batch first again
		Algo::Reverse(List->Batches);
		List->Sort(FVector::ZeroVector);
		return List;
	};
	auto Show = [&](TSharedPtr<const FKspFxDrawList, ESPMode::ThreadSafe> List, UTextureRenderTarget2D* Target, int32 Times = 2, const FKspFxSmokeLook& Look = FKspFxSmokeLook())
	{
		Pass->Submit(MoveTemp(List), Look);
		return Shot.Display(Target, Times);
	};

	// the three places: dark wall, bright wall, the pillar (which hides the layers behind it); a last one above the layers
	const FIntPoint Dark(300, 360), Bright(980, 360), Pillar(640, 360), Above(980, 60);
	TArray<FVector3f> Bare;
	for (UTextureRenderTarget2D* Target : { Shot.Srgb, Shot.Window })
	{
		Bare = Show(nullptr, Target, 8);
		const TCHAR* TargetName = Target == Shot.Window ? TEXT("window") : TEXT("sRGB");
		const FVector3f Under[2] = { MeanOf(Bare, Dark), MeanOf(Bare, Bright) };
		AddInfo(FString::Printf(TEXT("%s target, backgrounds: dark %.3f %.3f %.3f, bright %.3f %.3f %.3f, pillar %.3f"), TargetName, Under[0].X, Under[0].Y, Under[0].Z,
			Under[1].X, Under[1].Y, Under[1].Z, MeanOf(Bare, Pillar).X));
		TestTrue(TEXT("a dark and a bright background"), Under[0].X > 0.1f && Under[0].X < 0.6f && Under[1].X > 0.6f && Under[1].X < 0.97f);
		// The graphics card stores each layer in 8 bits, up or down: the game's value is known to an interval, every layer rounded down to
		// every layer rounded up. On top one step for the background; the sRGB target stores linear light in 8 bits, half a step of which
		// is 2.1 display steps at its dark wall (0.15), once when the background is read and once when the result is written.
		const float Step = Target == Shot.Window ? 1.0f / 255.0f : 4.2f / 255.0f;
		for (const FStack& Stack : Stacks)
		{
			const TArray<FVector3f> Picture = Show(MakeList(Stack, 1000.0), Target, 2, Stack.Look);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				FVector3f Low = Under[Side], High = Under[Side];
				FKspFxReference::FPixel Pixel = FKspFxReference::Begin(FKspFxReference::EMode::LinearLight, Under[Side]);
				for (const FStack::FLayer& Layer : Stack.Layers)
				{
					FVector4f Fragment = FKspFxReference::Fragment(Layer.Blend, FVector4f(Layer.Color.R, Layer.Color.G, Layer.Color.B, Layer.Color.A) / 255.0f, Layer.Tint, Stored);
					Fragment = Layer.Blend == EKspFxBlend::Alpha ? FKspFxReference::Look(Fragment, Stack.Look) : Fragment;
					for (int32 I = 0; I < Layer.Count; ++I)
					{
						FKspFxReference::Blend(FKspFxReference::EMode::LinearLight, Layer.Blend, Fragment, Pixel);
						for (int32 K = 0; K < 3; ++K)
						{
							Low[K] = FMath::FloorToFloat(FMath::Clamp(FKspFxReference::Over(Layer.Blend, Low[K], Fragment[K], Fragment.W), 0.0f, 1.0f) * 255.0f) / 255.0f;
							High[K] = FMath::CeilToFloat(FMath::Clamp(FKspFxReference::Over(Layer.Blend, High[K], Fragment[K], Fragment.W), 0.0f, 1.0f) * 255.0f) / 255.0f;
						}
					}
				}
				const FVector3f Light = FKspFxReference::End(FKspFxReference::EMode::LinearLight, Under[Side], Pixel);
				const FVector3f Got = MeanOf(Picture, Side == 0 ? Dark : Bright);
				const FString What = FString::Printf(TEXT("%s, %s, %s target"), Stack.Name, Side == 0 ? TEXT("dark") : TEXT("bright"), TargetName);
				AddInfo(FString::Printf(TEXT("%s: drawn %.3f %.3f %.3f, the game %.3f..%.3f %.3f..%.3f %.3f..%.3f, blended as light %.3f %.3f %.3f"), *What, Got.X, Got.Y,
					Got.Z, Low.X, High.X, Low.Y, High.Y, Low.Z, High.Z, Light.X, Light.Y, Light.Z));
				bool bWithin = true;
				for (int32 K = 0; K < 3; ++K)
				{
					bWithin = bWithin && Got[K] >= Low[K] - Step && Got[K] <= High[K] + Step;
				}
				TestTrue(What + TEXT(": the game's value"), bWithin);
			}
			TestTrue(FString(Stack.Name) + TEXT(": the pillar hides the layers"), Largest(MeanOf(Picture, Pillar) - MeanOf(Bare, Pillar)) <= Step);
			TestTrue(FString(Stack.Name) + TEXT(": nothing outside the layers changes"), Largest(MeanOf(Picture, Above) - MeanOf(Bare, Above)) <= Step);
		}
	}

	// in front of the pillar they are drawn over it
	const FVector3f Over = MeanOf(Show(MakeList(Stacks[1], 300.0), Shot.Window), Pillar);
	TestTrue(TEXT("layers in front of the pillar"), Over.X > MeanOf(Bare, Pillar).X + 0.1f);

	// the sea: a sphere of 600 km whose surface is 10 m below the camera. A ray that goes down by more than 10 m on its way to the layer,
	// 49 m ahead, meets it first: there the layer is hidden.
	{
		const TSharedRef<FKspFxDrawList, ESPMode::ThreadSafe> List = MakeList(Stacks[1], 4900.0);
		List->OceanRadius = 60000000.0;
		List->OceanCentre = FVector(0.0, 0.0, -60000000.0 - 1000.0);
		const TArray<FVector3f> Picture = Show(List, Shot.Window);
		const double Focal = 360.0 / FMath::Tan(FMath::DegreesToRadians(30.0));
		const int32 Line = 360 + int32(Focal * 1000.0 / 4900.0);
		const FVector3f Higher = MeanOf(Picture, FIntPoint(980, Line - 14), 6) - MeanOf(Bare, FIntPoint(980, Line - 14), 6);
		const FVector3f Lower = MeanOf(Picture, FIntPoint(980, Line + 14), 6) - MeanOf(Bare, FIntPoint(980, Line + 14), 6);
		AddInfo(FString::Printf(TEXT("the sea's edge at row %d: change above it %.3f, below it %.4f"), Line, Higher.X, Lower.X));
		TestTrue(TEXT("above the water line the layer is drawn"), Higher.X > 0.05f);
		TestTrue(TEXT("below it the sea hides the layer"), Largest(Lower) <= 1.5f / 255.0f);
	}
	Pass->Submit(nullptr);
	FlushRenderingCommands();
	return true;
}

/**
 * The stock Kerbal X on its way up with the game's parts: at three frames the picture with its particles against the reference drawn by the
 * CPU over the picture without them. Local only.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsClimbTest, "KspUe5.Effects.Climb",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsClimbTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	FKspGameConfig Config = UKspSimSubsystem::DefaultGameConfig();
	if (!FPaths::DirectoryExists(FPaths::Combine(Config.GameRoot, TEXT("GameData"))) || Config.ExtractionRoot.IsEmpty() ||
		!FPaths::FileExists(FPaths::Combine(Config.ExtractionRoot, TEXT("fx"), TEXT("particles.json"))))
	{
		AddInfo(TEXT("skipped: needs the game's parts (-KspGameRoot) and ue5/GameAssets/fx"));
		return true;
	}
	Config.SavesDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("effects_climb"), TEXT("saves")));
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	AddExpectedMessage(TEXT("effects: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	const FString Out = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("effects_climb"), TEXT("shots")));
	{
		FKspTestWorld World;
		UKspSimSubsystem* Subsystem = World.World->GetSubsystem<UKspSimSubsystem>();
		FString Error;
		if (!Subsystem->StartSandboxFlight(Config, TEXT("effects_climb"), FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft")),
				TEXT("LaunchPad"), Error))
		{
			AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
			return false;
		}
		Subsystem->FixedFrameDt = 0.02;
		Subsystem->PresentOverride = true;
		int32 Frame = 0;
		Subsystem->InputSource = [&Frame, Subsystem](FKspInputFrame& Input)
		{
			FKspInputDevice* Device = Subsystem->GetInputDevice();
			if (!Device || Subsystem->GetSim()->CurrentScene() != KspScene::Flight)
			{
				return false;
			}
			if (Frame >= 20 && Frame < 50 && Frame % 5 == 0)
			{
				Device->MouseWheel(-1.0f);
			}
			for (const TPair<int32, FKey>& Key : TArray<TPair<int32, FKey>>{ { 100, EKeys::Z }, { 100, EKeys::T }, { 120, EKeys::SpaceBar } })
			{
				if (Frame == Key.Key)
				{
					Device->KeyDown(Key.Value);
				}
				if (Frame == Key.Key + 5)
				{
					Device->KeyUp(Key.Value);
				}
			}
			Device->TakeFrame(Input, FIntPoint(1280, 720), FVector2D(0.0, 720.0), true, false, float(Frame) * 0.02f);
			return true;
		};
		FDisplayShot Shot(World.World);
		IConsoleVariable* Drawn = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Effects"));
		IConsoleVariable* Density = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.SmokeDensity"));
		IConsoleVariable* Lift = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.SmokeLift"));
		const float Shell[2] = { Density->GetFloat(), Lift->GetFloat() };
		auto SetLook = [&](float D, float L)
		{
			Density->Set(D, ECVF_SetByCode);
			Lift->Set(L, ECVF_SetByCode);
		};
		ON_SCOPE_EXIT
		{
			SetLook(Shell[0], Shell[1]);
			Drawn->Set(1, ECVF_SetByCode);
		};
		for (const int32 At : { 330, 900, 2300 })
		{
			while (Frame < At && Subsystem->GetSim())
			{
				World.Tick(0.02f);
				++Frame;
			}
			if (!Subsystem->GetSim() || !Subsystem->GetEffects() || !Subsystem->GetEffects()->GetDrawList())
			{
				AddError(FString::Printf(TEXT("no flight or no effects at frame %d"), Frame));
				return false;
			}
			const FKspCameraState& View = Subsystem->GetSim()->Camera();
			const FVector Eye = Subsystem->GetAnchor().ToWorld(View.Position);
			Shot.Look(Eye, View.Rotation, View.VerticalFov);
			// the same frame without its particles and with them: the list is resubmitted, the simulation stands still
			UKspEffectsView* Effects = const_cast<UKspEffectsView*>(Subsystem->GetEffects());
			const FString Name = FPaths::Combine(Out, FString::Printf(TEXT("%04d"), At));
			auto Picture = [&](int32 Mode, const TCHAR* Suffix)
			{
				Drawn->Set(Mode, ECVF_SetByCode);
				Effects->Resubmit();
				return Shot.Display(Shot.Window, At == 330 && Mode == 0 ? 12 : 3, Name + Suffix);
			};
			SetLook(1.0f, 1.0f);   // first as the game draws it
			const TArray<FVector3f> Bare = Picture(0, TEXT("_none.png"));
			const TArray<float> Depth = Shot.Depth();
			const TArray<FVector3f> Got = Picture(1, TEXT("_drawn.png"));
			const TArray<FVector3f> Again = Picture(0, TEXT("_none2.png"));

			const FKspFxDrawList& List = *Effects->GetDrawList();
			const FKspFxReference::FCamera Camera = { Eye, View.Rotation, View.VerticalFov, FDisplayShot::Width, FDisplayShot::Height };
			const FKspFxReference::FResult Want = FKspFxReference::Render(FKspFxReference::EMode::Game, List, Camera, Bare, Depth);
			FDisplayShot::Save(Want.Pixels, Name + TEXT("_game.png"));
			TestEqual(TEXT("particle textures the reference cannot read"), Want.Unread, 0);

			// pixels at an edge of the depth are left out: there half a pixel decides whether a particle is hidden
			auto Compare = [&](const TArray<FVector3f>& A, const TArray<FVector3f>& B, const TCHAR* What)
			{
				double Sum = 0.0, Signed = 0.0;
				int64 Count = 0, Off = 0;
				float Most = 0.0f;
				for (int32 Y = 1; Y + 1 < Camera.Height; ++Y)
				{
					for (int32 X = 1; X + 1 < Camera.Width; ++X)
					{
						const int32 I = Y * Camera.Width + X;
						if (Want.Layers[I] == 0)
						{
							continue;
						}
						float Near = Depth[I], Far = Depth[I];
						for (const int32 N : { I - 1, I + 1, I - Camera.Width, I + Camera.Width })
						{
							Near = FMath::Min(Near, Depth[N]);
							Far = FMath::Max(Far, Depth[N]);
						}
						if (Far > 1.1f * Near)
						{
							continue;
						}
						const FVector3f D = A[I] - B[I];
						Sum += (FMath::Abs(D.X) + FMath::Abs(D.Y) + FMath::Abs(D.Z)) / 3.0f;
						Signed += (D.X + D.Y + D.Z) / 3.0f;
						Most = FMath::Max(Most, Largest(D));
						Off += Largest(D) > 4.0f / 255.0f ? 1 : 0;
						++Count;
					}
				}
				AddInfo(FString::Printf(TEXT("frame %d: %s: mean error %.4f (signed %+.4f), largest %.3f, %.2f %% of %lld pixels off by more than 4 / 255"), At, What,
					Sum / FMath::Max<int64>(1, Count), Signed / FMath::Max<int64>(1, Count), Most, 100.0 * Off / FMath::Max<int64>(1, Count), Count));
				return Count > 0 ? Sum / Count : 1.0;
			};
			AddInfo(FString::Printf(TEXT("frame %d: altitude %.0f m, %d particles in %d systems, %lld fragments"), At, Subsystem->GetSim()->ActiveVessel()->Altitude,
				List.Quads.Num(), List.Batches.Num(), Want.Fragments));
			for (const FKspFxBatch& B : List.Batches)
			{
				AddInfo(FString::Printf(TEXT("frame %d:   queue %d, blend %d, %d particles, tint %s, %.1f m from the camera"), At, B.Queue, int32(B.Blend), B.Num,
					*B.Tint.ToString(), FVector::Dist(Eye, B.Middle) / 100.0));
			}
			// TEMP-OLD: where the main engine's flame starts
			for (const TPair<uint64, FKspLegacySystem>& Pair : Effects->LegacySystems())
			{
				const FKspLegacySystem& S = Pair.Value;
				if (!S.Def->Prefab.Contains(TEXT("yellow_medium")) && !S.Def->Prefab.Contains(TEXT("yellow_mini"))) { continue; }
				const FVector Down = S.Rotation.RotateVector(FVector(0, 0, -1));
				double Lowest = -1e9; FString Which;
				for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
				{
					if (It->GetWorld() != World.World || !It->IsVisible() || !It->GetStaticMesh() || FVector::Dist(It->Bounds.Origin, S.Location) > 400.0) { continue; }
					const FBox Box = It->GetStaticMesh()->GetBoundingBox();
					FVector Corner[8]; Box.GetVertices(Corner);
					double Far = -1e9; for (const FVector& C : Corner) { Far = FMath::Max(Far, (It->GetComponentTransform().TransformPosition(C) - S.Location) | Down); }
					AddInfo(FString::Printf(TEXT("frame %d: NOZZLE %s: mesh %s of %s reaches %.0f cm along -Z of the emitter, %.0f along +Z"), At, *S.Def->Prefab, *It->GetName(), *It->GetOwner()->GetName(), Far,
						[&] { double N = -1e9; for (const FVector& C : Corner) { N = FMath::Max(N, -((It->GetComponentTransform().TransformPosition(C) - S.Location) | Down)); } return N; }()));
				}
			}
			// TEMP-OLD end
			Compare(Bare, Again, TEXT("two pictures without particles"));
			Compare(Bare, Want.Pixels, TEXT("no particles at all against the game"));
			const double Drawing = Compare(Got, Want.Pixels, TEXT("drawn against the game"));
			TestTrue(FString::Printf(TEXT("frame %d: particles are in the picture"), At), Want.Fragments > 1000);
			TestTrue(FString::Printf(TEXT("frame %d: the picture is the game's"), At), Drawing <= 2.0 / 255.0);
			// and with the smoke as the shell shows it
			SetLook(Shell[0], Shell[1]);
			const TArray<FVector3f> Shown = Picture(1, TEXT("_shown.png"));
			const FKspFxReference::FResult WantShown = FKspFxReference::Render(FKspFxReference::EMode::Game, List, Camera, Bare, Depth, Effects->SmokeLook());
			TestTrue(FString::Printf(TEXT("frame %d: the shell's smoke is drawn as set"), At), Compare(Shown, WantShown.Pixels, TEXT("the shell's smoke against its reference")) <= 2.0 / 255.0);
			Compare(Shown, Want.Pixels, TEXT("the shell's smoke against the game"));
			// TEMP-OLD
			for (const FVector2f& L : { FVector2f(1, 2), FVector2f(2, 1), FVector2f(2, 1.5f), FVector2f(3, 2), FVector2f(4, 2), FVector2f(3, 3) })
			{
				SetLook(L.X, L.Y);
				Picture(1, *FString::Printf(TEXT("_look_%.0f_%.1f.png"), L.X, L.Y));
			}
			SetLook(Shell[0], Shell[1]);
			{
				const TArray<FVector3f> Old = Picture(2, TEXT("_old.png"));
				Compare(Old, Want.Pixels, TEXT("OLD meshes against the game"));
				for (const FKspFxReference::EMode Mode : { FKspFxReference::EMode::LinearLight, FKspFxReference::EMode::PerParticle, FKspFxReference::EMode::Gathered })
				{
					const FKspFxReference::FResult R = FKspFxReference::Render(Mode, List, Camera, Bare, Depth);
					FDisplayShot::Save(R.Pixels, Name + FString::Printf(TEXT("_model%d.png"), int32(Mode)));
					Compare(R.Pixels, Want.Pixels, Mode == FKspFxReference::EMode::LinearLight ? TEXT("MODEL linear light") : Mode == FKspFxReference::EMode::PerParticle ? TEXT("MODEL per particle (b)") : TEXT("MODEL gathered (a)"));
					if (Mode == FKspFxReference::EMode::LinearLight) { Compare(Old, R.Pixels, TEXT("OLD meshes against the linear model")); }
				}
				Picture(1, TEXT("_drawn2.png"));
			}
			// TEMP-OLD end
		}
		Subsystem->StopSim();
	}
	return TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
}

#endif   // WITH_DEV_AUTOMATION_TESTS
