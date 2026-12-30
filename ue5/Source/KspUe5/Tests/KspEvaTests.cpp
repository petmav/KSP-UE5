// Kerbals outside their ship (WP-UE-32): the drawn model against poses that ue5/Tools/eva_pose_reference.py computed with code of its own,
// the hatch and the crew list, the way out, down the ladder, over the ground, up and back in, what is left after a change of scene, the
// jetpack in orbit, a missing extraction, the cost, and pictures.
//   Scripts\test.ps1 -Filter KspUe5.Eva            headless; needs ue5/GameAssets/eva (extract_eva_models.py, eva_pose_reference.py), else skipped
//   Scripts\test.ps1 -Filter KspUe5.Eva -Render    the pictures too: Saved/ksp/eva/shots (local only: the game's meshes and textures)
// Headless the pod is the repository's stand-in (core/tests/data/wp32b/pod.mu: a hatch and a ladder down to the ground) with the game's kerbals.
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "KspEffectsView.h"
#include "KspEva.h"
#include "KspEvaHost.h"
#include "KspEvaHud.h"
#include "KspEvaView.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspPartAssets.h"
#include "KspPartModel.h"
#include "KspPanelsHost.h"
#include "KspPartWindowHost.h"
#include "KspSceneFlow.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTestPaths.h"
#include "KspTestSave.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspView.h"
#include "Materials/MaterialInterface.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspEvaTest
{
	const FIntPoint ViewSize(1280, 720);

	FString EvaFolder()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("eva")));
	}

	/** The models and core's kerbal data are there; said when they are not. */
	bool HasExtraction(FAutomationTestBase& T)
	{
		if (FPaths::FileExists(FPaths::Combine(EvaFolder(), TEXT("models.json"))) && FPaths::FileExists(FPaths::Combine(EvaFolder(), TEXT("kerbals.json"))))
		{
			return true;
		}
		T.AddInfo(TEXT("skipped: needs ue5/GameAssets/eva (ue5/Tools/extract_eva_models.py, core/tools/wp32b/extract_eva_kerbals.py)"));
		return false;
	}

	FString ShotFolder()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("eva"), TEXT("shots")));
	}

	TSharedPtr<FJsonObject> ReadJson(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Out;
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out);
		}
		return Out;
	}

	void Texts(SWidget& Widget, TMap<FName, FString>& Out)
	{
		if (Widget.GetType() == FName("STextBlock") && !Widget.GetTag().IsNone())
		{
			Out.Add(Widget.GetTag(), static_cast<STextBlock&>(Widget).GetText().ToString());
		}
		FChildren* Children = Widget.GetChildren();
		for (int32 I = 0; I < Children->Num(); ++I)
		{
			Texts(Children->GetChildAt(I).Get(), Out);
		}
	}

	/** The texts of the HUD and of its message layer. */
	void HudTexts(SKspHud& Hud, TMap<FName, FString>& Out)
	{
		Texts(Hud, Out);
		Texts(Hud.GetMessageLayer().Get(), Out);
	}

	FString Text(const TSharedPtr<SWidget>& Widget, FName Tag)
	{
		TMap<FName, FString> All;
		if (Widget)
		{
			Texts(*Widget, All);
		}
		return All.FindRef(Tag);
	}

	/** A point of the kerbal's own frame at one place of a skinned mesh, as the component holds it. */
	const TArray<FProcMeshVertex>* Vertices(const TWeakObjectPtr<UProceduralMeshComponent>& Component)
	{
		FProcMeshSection* Section = Component.IsValid() ? Component->GetProcMeshSection(0) : nullptr;
		return Section ? &Section->ProcVertexBuffer : nullptr;
	}

	/** Everything that is shown of a kerbal, in its part's frame. */
	FBox Drawn(const FKspEvaFigure& Figure, bool& bFinite)
	{
		FBox Out(ForceInit);
		bFinite = true;
		for (const TWeakObjectPtr<UStaticMeshComponent>& Piece : Figure.Pieces)
		{
			if (Piece.IsValid() && Piece->IsVisible() && Piece->GetStaticMesh())
			{
				bFinite = bFinite && !Piece->GetRelativeTransform().ContainsNaN();
				Out += Piece->GetStaticMesh()->GetBoundingBox().TransformBy(Piece->GetRelativeTransform());
			}
		}
		for (const TWeakObjectPtr<UProceduralMeshComponent>& Skin : Figure.Skins)
		{
			const TArray<FProcMeshVertex>* List = Skin.IsValid() && Skin->IsVisible() ? Vertices(Skin) : nullptr;
			for (int32 V = 0; List && V < List->Num(); ++V)
			{
				bFinite = bFinite && !(*List)[V].Position.ContainsNaN();
				Out += (*List)[V].Position;
			}
		}
		return Out;
	}

	/** The skinned vertices, to see that a kerbal moves. */
	TArray<FVector> Skinned(const FKspEvaFigure& Figure)
	{
		TArray<FVector> Out;
		for (const TWeakObjectPtr<UProceduralMeshComponent>& Skin : Figure.Skins)
		{
			if (const TArray<FProcMeshVertex>* List = Vertices(Skin))
			{
				for (const FProcMeshVertex& V : *List)
				{
					Out.Add(V.Position);
				}
			}
		}
		return Out;
	}

	double Most(const TArray<FVector>& A, const TArray<FVector>& B)
	{
		double Out = A.Num() == B.Num() ? 0.0 : 1.0e9;
		for (int32 I = 0; I < A.Num() && A.Num() == B.Num(); ++I)
		{
			Out = FMath::Max(Out, FVector::Dist(A[I], B[I]));
		}
		return Out;
	}

	/** The craft file with nothing but its pod (core/tests/capi/capi_eva.c pod_alone). */
	FString PodAlone(const FString& Craft, const FString& Folder)
	{
		TArray<FString> Lines, Out;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Craft))
		{
			return FString();
		}
		int32 Part = 0, Depth = 0;
		for (const FString& Line : Lines)
		{
			const FString Word = Line.TrimStart();
			Part += Depth == 0 && Word.StartsWith(TEXT("PART")) ? 1 : 0;   // the first one is the root: the pod
			Depth -= Word.StartsWith(TEXT("}")) ? 1 : 0;
			if (Part <= 1 && !Word.StartsWith(TEXT("link =")) && !Word.StartsWith(TEXT("attN =")) && !Word.StartsWith(TEXT("sym =")))
			{
				Out.Add(Line);
			}
			Depth += Word.StartsWith(TEXT("{")) ? 1 : 0;
		}
		const FString File = FPaths::Combine(Folder, TEXT("pod_alone.craft"));
		return FFileHelper::SaveStringArrayToFile(Out, *File) ? File : FString();
	}

	/** A save with another universal time: the planet has turned further. */
	FString Later(const FString& Save, double Seconds)
	{
		TArray<FString> Lines;
		Save.ParseIntoArrayLines(Lines, false);
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			if (Word.StartsWith(TEXT("UT = ")))
			{
				Line = Line.Replace(*Word, *FString::Printf(TEXT("UT = %.17g"), FCString::Atod(*Word.Mid(5)) + Seconds));
				break;
			}
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	FString InOrbit(const FString& Save)
	{
		return KspTestSave::EditFirstVessel(Save,
			{ { TEXT("sit"), TEXT("ORBITING") }, { TEXT("landed"), TEXT("False") }, { TEXT("landedAt"), FString() }, { TEXT("displaylandedAt"), FString() } },
			{ { TEXT("REF"), TEXT("1") }, { TEXT("SMA"), TEXT("800000") }, { TEXT("ECC"), TEXT("0") }, { TEXT("INC"), TEXT("0") }, { TEXT("LPE"), TEXT("0") },
				{ TEXT("LAN"), TEXT("0") }, { TEXT("MNA"), TEXT("0") } });
	}

	/** A flight whose crew can leave, shown headless; this test's keys and mouse. */
	struct FOutside
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		FString Save, QuickSave;
		FVector2D Mouse = FVector2D(0.0, 0.0);
		double Clock = 0.0;
		int32 Kerbal = 0;
		uint32 Pod = 0;

		explicit FOutside(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FOutside() { Shell->StopSim(); }

		const FKspSim& Sim() const { return *Shell->GetSim(); }
		FKspEvaHost& Host() const { return *Shell->GetEvaHost(); }
		const UKspEvaView* View() const { return Shell->GetEva(); }
		TSharedPtr<SKspFlightPanels> Panels() const { return Shell->GetPanelsHost()->GetWidget(); }

		/** bRealGame: the parts of the game copy (-KspGameRoot) where there is one. */
		bool Start(const TCHAR* InSave, bool bPodAlone, bool bRealGame = false)
		{
			Save = InSave;
			FKspGameConfig Config = KspTestPaths::MirrorGameConfig(InSave);
			Config.ReducedModelDir = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("core"), TEXT("tests"), TEXT("data"), TEXT("wp32b"));
			Config.ExtractionRoot = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
			if (bRealGame)
			{
				const FKspGameConfig Real = UKspSimSubsystem::DefaultGameConfig();
				const bool bThere = FPaths::DirectoryExists(FPaths::Combine(Real.GameRoot, TEXT("GameData"), TEXT("Squad")));
				T.AddInfo(bThere ? FString::Printf(TEXT("parts of %s"), *Real.GameRoot) : FString(TEXT("no game copy (-KspGameRoot): the pod is not drawn")));
				if (bThere)
				{
					Config.GameRoot = Real.GameRoot;
					Config.ReducedModelDir.Reset();
				}
			}
			QuickSave = FPaths::Combine(Config.SavesDir, Save, TEXT("quicksave.sfs"));
			IFileManager::Get().Delete(*QuickSave, false, true, true);
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
			Craft = bPodAlone ? PodAlone(Craft, FPaths::Combine(Config.SavesDir, TEXT(".."))) : Craft;
			FString Error;
			if (!Shell->StartSandboxFlight(Config, Save, Craft, TEXT("LaunchPad"), Error))
			{
				T.AddError(Error);
				return false;
			}
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, Mouse, true, false, float(Clock));
				return true;
			};
			Step(100);
			return FindPod();
		}

		bool FindPod()
		{
			Pod = 0;
			for (const FKspPartState& Part : Shell->GetSim() ? Sim().Parts() : TConstArrayView<FKspPartState>())
			{
				Pod = FKspGame::ModelName(Part.ModelId) == TEXT("mk1-3pod") ? Part.Id : Pod;
			}
			return T.TestTrue(TEXT("a flight with a pod"), Pod != 0);
		}

		bool Resume(const FString& Text)
		{
			Kerbal = 0;
			if (!T.TestTrue(TEXT("the save resumes"), FFileHelper::SaveStringToFile(Text, *QuickSave) && FKspSceneFlow::ResumeQuickSave(*Shell->MutableSim(), Save)))
			{
				return false;
			}
			Step(150);
			return FindPod();
		}

		void Step(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
			{
				Clock += 0.02;
				World.Tick(0.02f);
			}
		}

		void Press(const FKey& Key) { Shell->GetInputDevice()->KeyDown(Key); }
		void Release(const FKey& Key) { Shell->GetInputDevice()->KeyUp(Key); }

		void Tap(const FKey& Key)
		{
			Press(Key);
			Step(2);
			Release(Key);
			Step(2);
		}

		FKspEvaState State() const
		{
			FKspEvaState Out;
			if (Shell->GetSim())
			{
				FKspEva::ReadState(Sim(), Kerbal, Out);
			}
			return Out;
		}

		/** Frames with a key held (EKeys::Invalid: none) until Done; false when it does not happen in time. */
		bool Until(const TCHAR* What, const FKey& Key, TFunctionRef<bool(const FKspEvaState&)> Done, int32 Limit)
		{
			if (Key.IsValid())
			{
				Press(Key);
			}
			bool bDone = Done(State());
			for (int32 I = 0; I < Limit && !bDone && Shell->GetSim(); ++I)
			{
				Step();
				bDone = Done(State());
			}
			if (Key.IsValid())
			{
				Release(Key);
			}
			const FKspEvaState Now = State();
			return T.TestTrue(FString::Printf(TEXT("%s (now \"%s\", clip %s, %.2f m above the ground)"), What, *Now.FsmState, *Now.Animation, Now.HeightFromGround), bDone);
		}

		bool Until(const TCHAR* FsmState, const FKey& Key = EKeys::Invalid, int32 Limit = 300)
		{
			return Until(FsmState, Key, [FsmState](const FKspEvaState& S) { return S.FsmState == FsmState; }, Limit);
		}

		/** Leaves through the portrait's button and waits until the kerbal is the active vessel. */
		bool Leave(int32 CrewIndex)
		{
			const TSharedPtr<SKspFlightPanels> Widget = Panels();
			const int32 Before = Host().GetLastKerbal();
			// the gallery shows a window of the crew: the arrow brings the others in
			const FName Button(*FString::Printf(TEXT("eva_%u_%d"), Pod, CrewIndex));
			for (int32 I = 0; I < 3 && Widget && !Widget->Control(Button).IsValid() && Widget->Press("portraits_right"); ++I)
			{
				Step(2);
			}
			if (!T.TestTrue(TEXT("the portraits are there"), Widget.IsValid()) ||
				!T.TestTrue(TEXT("its EVA button"), Widget->Press(FName(*FString::Printf(TEXT("eva_%u_%d"), Pod, CrewIndex)))))
			{
				return false;
			}
			Step();
			Kerbal = Host().GetLastKerbal();
			for (int32 I = 0; I < 10 && Shell->GetSim() && Sim().FrameState().ActiveVesselId != Kerbal; ++I)
			{
				Step();
			}
			return T.TestTrue(TEXT("a kerbal left"), Kerbal != 0 && Kerbal != Before) && T.TestEqual(TEXT("it is under control"), Sim().FrameState().ActiveVesselId, Kerbal);
		}

		/** It let go of the ladder: until it stands. */
		bool Stand()
		{
			for (int32 I = 0; I < 800 && State().FsmState != TEXT("Idle (Grounded)"); ++I)
			{
				if (State().FsmState == TEXT("Ragdoll") && I % 10 == 0)
				{
					Tap(EKeys::W);   // it gets up when it is told to move (KerbalEVA.cs:5664)
				}
				Step();
			}
			const bool bOut = T.TestEqual(TEXT("it stands"), State().FsmState, FString(TEXT("Idle (Grounded)")));
			Step(50);
			return bOut;
		}

		/** The kerbal is drawn: model, clips, meshes and materials are there, at the part's place, in a kerbal's size. */
		const FKspEvaFigure* Check(const TCHAR* When)
		{
			const FKspEvaFigure* Figure = View() ? View()->Find(Kerbal) : nullptr;
			if (!T.TestTrue(FString::Printf(TEXT("%s: the kerbal is drawn"), When), Figure && Figure->Model && Figure->Actor.IsValid()))
			{
				return nullptr;
			}
			T.TestTrue(FString::Printf(TEXT("%s: clips play"), When), Figure->Plays.size() > 0);
			T.TestEqual(FString::Printf(TEXT("%s: clips the extraction lacks (%s)"), When, *FString::Join(Figure->UnknownClips.Array(), TEXT(", "))), Figure->UnknownClips.Num(), 0);
			const TSet<FString>& Missing = const_cast<UKspEvaView*>(View())->GetAssets().GetMissing();
			T.TestEqual(FString::Printf(TEXT("%s: missing files (%s)"), When, *FString::Join(Missing.Array(), TEXT(", "))), Missing.Num(), 0);
			int32 Gone = 0, Bare = 0;
			auto Materials = [&Bare](const UMeshComponent& Component)
			{
				for (int32 M = 0; M < Component.GetNumMaterials(); ++M)
				{
					Bare += Component.IsVisible() && !Component.GetMaterial(M) ? 1 : 0;
				}
			};
			for (const TWeakObjectPtr<UStaticMeshComponent>& Piece : Figure->Pieces)
			{
				Gone += Piece.IsValid() && Piece->IsRegistered() && Piece->GetStaticMesh() ? 0 : 1;
				if (Piece.IsValid())
				{
					Materials(*Piece);
				}
			}
			for (const TWeakObjectPtr<UProceduralMeshComponent>& Skin : Figure->Skins)
			{
				Gone += Vertices(Skin) && Skin->IsRegistered() ? 0 : 1;
				if (Skin.IsValid())
				{
					Materials(*Skin);
				}
			}
			T.TestEqual(FString::Printf(TEXT("%s: components without a mesh"), When), Gone, 0);
			T.TestEqual(FString::Printf(TEXT("%s: shown surfaces without a material"), When), Bare, 0);
			bool bFinite = false;
			const FBox Box = Drawn(*Figure, bFinite);
			const FVector Size = Box.GetSize();
			T.TestTrue(FString::Printf(TEXT("%s: a kerbal's size (%.0f x %.0f x %.0f cm)"), When, Size.X, Size.Y, Size.Z), bFinite && Size.GetMax() > 70.0 && Size.GetMax() < 250.0);
			for (const FKspPartState& Part : Sim().Parts())
			{
				if (Part.Id == Figure->PartId)
				{
					T.TestTrue(FString::Printf(TEXT("%s: at the part's place"), When), Figure->Actor->GetActorLocation().Equals(Shell->GetAnchor().ToWorld(Part.Position), 1.0e-3));
				}
			}
			return Figure;
		}

		/** Where a place of core's world is in the picture (origin top left). */
		bool Pixel(const FVector& At, FVector2D& Out) const
		{
			const FKspCameraState& Camera = Sim().Camera();
			const FVector D = Camera.Rotation.UnrotateVector(At - Camera.Position);
			const double Scale = 2.0 * FMath::Tan(0.5 * FMath::DegreesToRadians(double(Camera.VerticalFov))) / ViewSize.Y;
			Out = FVector2D(0.5 * ViewSize.X + D.Y / (D.X * Scale), 0.5 * ViewSize.Y - D.Z / (D.X * Scale));
			return D.X > 0.0 && Out.X > 0.0 && Out.Y > 0.0 && Out.X < ViewSize.X && Out.Y < ViewSize.Y;
		}

		/** Turns the camera until a hatch of the pod can be pointed at, and puts the mouse there. */
		bool PointAtHatch()
		{
			for (int32 Turn = 0; Turn < 120; ++Turn)
			{
				FVector2D Middle;
				const FKspPartState* Part = Sim().Parts().FindByPredicate([this](const FKspPartState& P) { return P.Id == Pod; });
				if (Part && Pixel(Part->Position, Middle))
				{
					const FKspCameraState& Camera = Sim().Camera();
					const double Scale = 2.0 * FMath::Tan(0.5 * FMath::DegreesToRadians(double(Camera.VerticalFov))) / ViewSize.Y;
					// 2.5 m about the pod
					const double Reach = 250.0 / (FVector::Dist(Part->Position, Camera.Position) * Scale), Pace = FMath::Max(1.0, Reach / 24.0);
					for (double Y = Middle.Y - Reach; Y <= Middle.Y + Reach; Y += Pace)
					{
						for (double X = Middle.X - Reach; X <= Middle.X + Reach; X += Pace)
						{
							const FVector Ray = Camera.Rotation.RotateVector(FVector(1.0, (X - 0.5 * ViewSize.X) * Scale, (0.5 * ViewSize.Y - Y) * Scale).GetSafeNormal());
							uint32 Hit = 0;
							int32 Hatch = 0;
							if (X > 0.0 && Y > 0.0 && X < ViewSize.X && Y < ViewSize.Y && FKspEva::PickHatch(Sim(), Camera.Position, Ray, Hit, Hatch) && Hit == Pod)
							{
								Mouse = FVector2D(X, Y);
								return true;
							}
						}
					}
				}
				Press(EKeys::Left);
				Step(5);
				Release(EKeys::Left);
				Step(5);
			}
			return false;
		}
	};

	/** What the flight screen shows over black, to Saved/ksp/eva/shots. */
	void ScreenShot(FOutside& F, const TCHAR* Name)
	{
		if (!FApp::CanEverRender())
		{
			return;
		}
		const TSharedRef<SOverlay> Screen = SNew(SOverlay);
		Screen->AddSlot()[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor(0.02f, 0.02f, 0.02f, 1.0f))];
		Screen->AddSlot()[F.Shell->GetHud().ToSharedRef()];
		Screen->AddSlot()[F.Shell->GetHud()->GetMessageLayer()];
		Screen->AddSlot()[F.Panels().ToSharedRef()];
		Screen->AddSlot()[F.Host().GetWidget().ToSharedRef()];
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
		Target->ClearColor = FLinearColor::Black;
		Target->InitCustomFormat(ViewSize.X, ViewSize.Y, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		for (int32 I = 0; I < 3; ++I)   // fonts and textures arrive with the first draws
		{
			Renderer.DrawWidget(Target.Get(), Screen, FVector2D(ViewSize), 0.02f);
			FlushRenderingCommands();
		}
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		for (FColor& P : Pixels)
		{
			P.A = 255;
		}
		const FString File = FPaths::Combine(ShotFolder(), FString(Name) + TEXT(".png"));
		F.T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), ViewSize.X, ViewSize.Y)));
	}
}
using namespace KspEvaTest;

/**
 * Every kerbal of the extraction in the poses of pose_reference.json (every clip at several times, and blends): where the drawn meshes are
 * and where the skinned vertices are, against numbers that a Python program computed from the same prefabs without the shell's code.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaPoseTest, "KspUe5.Eva.Pose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaPoseTest::RunTest(const FString& Parameters)
{
	const FString Folder = EvaFolder();
	const TSharedPtr<FJsonObject> Reference = ReadJson(FPaths::Combine(Folder, TEXT("pose_reference.json")));
	TArray<uint8> Bytes;
	if (!Reference || !FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Folder, TEXT("pose_reference.bin"))))
	{
		AddInfo(TEXT("skipped: needs ue5/GameAssets/eva with pose_reference.json (ue5/Tools/extract_eva_models.py, eva_pose_reference.py)"));
		return true;
	}
	const float* Values = reinterpret_cast<const float*>(Bytes.GetData());
	const int64 NumValues = Bytes.Num() / 4;
	// centimetres; the core test ue5.eva_pose holds the pose itself to 1e-3, here the components' transforms come on top
	constexpr double Tolerance = 5.0e-3;

	FKspTestWorld World;
	UKspEvaView* View = NewObject<UKspEvaView>(World.World);
	UKspPartAssets* Assets = NewObject<UKspPartAssets>(World.World);
	View->AssetFolder = Folder;
	int32 Number = 0;
	for (const auto& Pair : Reference->GetObjectField(TEXT("parts"))->Values)
	{
		const FString Kind(Pair.Key);
		const TSharedPtr<FJsonObject> Part = Pair.Value->AsObject();
		AActor* Actor = World.World->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		FKspEvaState State;
		State.PartName = Kind;
		State.PartId = uint32(++Number);
		State.Flags = KspEvaFlag::Ready | KspEvaFlag::Helmet | KspEvaFlag::NeckRing | KspEvaFlag::Lamp;
		FKspEvaLook Look;
		Look.Packs = KspEvaShow::Packs;
		TArray<int32> Rows;   // object of the rig -> its row in the reference
		const TArray<TSharedPtr<FJsonValue>>& Nodes = Part->GetArrayField(TEXT("nodes"));
		for (int32 I = 0; I < Nodes.Num(); ++I)
		{
			const int32 Node = int32(Nodes[I]->AsNumber());
			while (Rows.Num() <= Node)
			{
				Rows.Add(INDEX_NONE);
			}
			Rows[Node] = I;
		}
		int32 Poses = 0, Pieces = 0, Points = 0, Unknown = 0;
		double Place = 0.0, Skin = 0.0;
		FString Worst;
		for (const TSharedPtr<FJsonValue>& Entry : Part->GetArrayField(TEXT("cases")))
		{
			const TSharedPtr<FJsonObject> Case = Entry->AsObject();
			TArray<FKspEvaClip> Clips;
			bool bChute = false;
			for (const TSharedPtr<FJsonValue>& Play : Case->GetArrayField(TEXT("plays")))
			{
				const TSharedPtr<FJsonObject> P = Play->AsObject();
				bChute |= P->GetIntegerField(TEXT("on")) != 0;
				FKspEvaClip& Clip = Clips.AddDefaulted_GetRef();
				Clip.Name = P->GetStringField(TEXT("clip"));
				Clip.Time = float(P->GetNumberField(TEXT("time")));
				Clip.Weight = float(P->GetNumberField(TEXT("weight")));
			}
			if (bChute)
			{
				continue;   // the canopy's clips follow the parachute's state, not a list of clips (ctest ue5.eva_pose has them)
			}
			const FKspEvaFigure& Figure = View->Show(Number, *Actor, *Assets, State, Look, Clips);
			if (!TestTrue(Kind + TEXT(": the model"), Figure.Model != nullptr))
			{
				return false;
			}
			View->Draw(0.0, 1.0f);
			Unknown += Figure.UnknownClips.Num();
			++Poses;
			const int64 At = int64(Case->GetNumberField(TEXT("matrices")));
			for (int32 I = 0; I < Figure.Pieces.Num(); ++I)
			{
				const int32 Row = Rows.IsValidIndex(Figure.Model->Pieces[I].Node) ? Rows[Figure.Model->Pieces[I].Node] : INDEX_NONE;
				if (!Figure.Pieces[I].IsValid() || !Figure.Pieces[I]->IsVisible() || Row == INDEX_NONE || At + 12 * (Row + 1) > NumValues)
				{
					continue;
				}
				++Pieces;
				const float* M = Values + At + 12 * Row;
				const FTransform& Got = Figure.Pieces[I]->GetComponentTransform();
				for (const FVector& P : { FVector(0.0), FVector(20.0, 0.0, 0.0), FVector(0.0, 20.0, 0.0), FVector(0.0, 0.0, 20.0) })
				{
					const FVector Want(M[0] * P.X + M[1] * P.Y + M[2] * P.Z + M[3], M[4] * P.X + M[5] * P.Y + M[6] * P.Z + M[7], M[8] * P.X + M[9] * P.Y + M[10] * P.Z + M[11]);
					const double Off = FVector::Dist(Got.TransformPosition(P), Want);
					if (Off > Place)
					{
						Place = Off;
						Worst = FString::Printf(TEXT("object %s in %s at %.2f s"), UTF8_TO_TCHAR(Figure.Model->Rig.Nodes[Figure.Model->Pieces[I].Node].Name.c_str()), *Clips[0].Name, Clips[0].Time);
					}
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* Skins = nullptr;
			if (Case->TryGetArrayField(TEXT("skins"), Skins))
			{
				for (const TSharedPtr<FJsonValue>& S : *Skins)
				{
					const int32 Node = S->AsObject()->GetIntegerField(TEXT("node"));
					const int32 Which = Figure.Model->Skins.IndexOfByPredicate([Node](const FKspEvaSkin& K) { return K.Node == Node; });
					const TArray<FProcMeshVertex>* List = Which == INDEX_NONE || !Figure.Skins[Which]->IsVisible() ? nullptr : Vertices(Figure.Skins[Which]);
					const float* Want = Values + int64(S->AsObject()->GetNumberField(TEXT("values")));
					for (const TSharedPtr<FJsonValue>& V : S->AsObject()->GetArrayField(TEXT("vertices")))
					{
						const int32 Index = int32(V->AsNumber());
						if (List && List->IsValidIndex(Index))
						{
							const FVector Got = Figure.Skins[Which]->GetComponentTransform().TransformPosition((*List)[Index].Position);
							Skin = FMath::Max(Skin, FVector::Dist(Got, FVector(Want[0], Want[1], Want[2])));
							++Points;
						}
						Want += 3;
					}
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%s: %d poses, %d places of meshes off by at most %.2g cm (%s), %d skinned vertices off by at most %.2g cm"), *Kind, Poses, Pieces, Place,
			*Worst, Points, Skin));
		TestTrue(Kind + TEXT(": something was compared"), Poses > 300 && Pieces > 1000 && Points > 500);
		TestTrue(Kind + TEXT(": the meshes' places"), Place <= Tolerance);
		TestTrue(Kind + TEXT(": the skinned vertices"), Skin <= Tolerance);
		TestEqual(Kind + TEXT(": clips the shell does not find"), Unknown, 0);
	}
	const TSet<FString>& Missing = View->GetAssets().GetMissing();
	TestEqual(FString::Printf(TEXT("missing files (%s)"), *FString::Join(Missing.Array(), TEXT(", "))), Missing.Num(), 0);
	TestEqual(TEXT("eight kinds of kerbals"), Number, 8);
	View->Reset();
	return true;
}

/** Out by the crew list, down the ladder, over the ground, up, in; drawn at every step, and nothing left behind. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaWalkTest, "KspUe5.Eva.Walk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaWalkTest::RunTest(const FString& Parameters)
{
	if (!HasExtraction(*this))
	{
		return true;
	}
	FOutside F(*this);
	if (!F.Start(TEXT("eva_walk"), false) || !TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*F.Shell->MutableSim())))
	{
		return false;
	}
	F.Step(30);
	TArray<FKspEvaCrew> Crew;
	FKspEva::ReadCrew(F.Sim(), F.Pod, Crew);
	if (!TestTrue(TEXT("a crew in the pod"), Crew.Num() >= 2))
	{
		return false;
	}
	TestEqual(TEXT("a portrait for each of them"), F.Panels()->GetData().Portraits.Portraits.Num(), Crew.Num());
	TestEqual(TEXT("the first one's name"), Text(F.Panels(), FName(*FString::Printf(TEXT("eva_name_%u_0"), F.Pod))), Crew[0].Name);
	TestTrue(TEXT("nobody is outside: no view of kerbals"), F.View() == nullptr);

	if (!F.Leave(0) || !F.Check(TEXT("out")))
	{
		return false;
	}
	TestEqual(TEXT("it is the one of the button"), F.State().CrewName, Crew[0].Name);
	TestTrue(TEXT("no portrait with a button to send out: a kerbal has no crew"), !F.Panels()->Control(FName(*FString::Printf(TEXT("eva_%u_0"), F.Pod))).IsValid());
	TestTrue(TEXT("the kerbals' data is the game's"), !F.State().Has(KspEvaFlag::SyntheticData));
	F.Until(TEXT("Ladder (Idle)"));
	F.Step(10);
	F.Check(TEXT("on the ladder"));
	TestTrue(TEXT("the prompts are core's"), F.State().Prompts.Contains(TEXT("[B]")));
	{
		TMap<FName, FString> Shown;
		HudTexts(*F.Shell->GetHud(), Shown);
		FString First;
		F.State().Prompts.Split(TEXT("\n"), &First, nullptr);
		First = First.IsEmpty() ? F.State().Prompts : First;
		bool bFound = false;
		for (const TPair<FName, FString>& Line : Shown)
		{
			bFound |= Line.Key.ToString().StartsWith(TEXT("msg_")) && Line.Value == First;
		}
		TestTrue(FString::Printf(TEXT("\"%s\" is on the screen"), *First), bFound);
	}
	ScreenShot(F, TEXT("screen_ladder"));

	// down
	const TArray<FVector> Hanging = Skinned(*F.View()->Find(F.Kerbal));
	F.Press(EKeys::S);
	F.Step(60);
	F.Check(TEXT("climbs down"));
	TestEqual(TEXT("it climbs down"), F.State().FsmState, FString(TEXT("Ladder (Descend)")));
	const double Climbs = Most(Hanging, Skinned(*F.View()->Find(F.Kerbal)));
	TestTrue(FString::Printf(TEXT("its limbs move (%.1f cm)"), Climbs), Climbs > 5.0);
	double Height = F.Sim().ActiveVessel()->Altitude;
	for (int32 Still = 0, I = 0; I < 4000 && Still < 25 && F.State().FsmState == TEXT("Ladder (Descend)"); ++I)
	{
		F.Step();
		const double Now = F.Sim().ActiveVessel()->Altitude;
		Still = Height - Now < 0.002 ? Still + 1 : 0;
		Height = Now;
	}
	F.Release(EKeys::S);
	F.Tap(EKeys::SpaceBar);
	if (!F.Stand())
	{
		return false;
	}
	if (const FKspEvaFigure* Figure = F.Check(TEXT("stands")))
	{
		bool bFinite = false;
		const FBox Box = Drawn(*Figure, bFinite);
		const double Ground = -100.0 * F.State().HeightFromGround;
		AddInfo(FString::Printf(TEXT("the lowest drawn point is %.1f cm below the kerbal's origin, core's ground %.1f cm"), -Box.Min.Z, -Ground));
		TestTrue(TEXT("its soles are on the ground"), FMath::Abs(Box.Min.Z - Ground) < 6.0);
	}

	// over the ground and back to the ladder
	const FVector Foot = F.Sim().ActiveVessel()->Com;
	TArray<TArray<FVector>> Steps;
	F.Press(EKeys::W);
	F.Step(60);
	for (int32 I = 0; I < 5; ++I)
	{
		Steps.Add(Skinned(*F.View()->Find(F.Kerbal)));
		F.Step(8);
	}
	TestEqual(TEXT("it walks"), F.State().FsmState, FString(TEXT("Walk (Arcade)")));
	F.Check(TEXT("walks"));
	double Stride = 0.0;
	for (const TArray<FVector>& S : Steps)
	{
		Stride = FMath::Max(Stride, Most(Steps[0], S));
	}
	TestTrue(FString::Printf(TEXT("it swings its legs and arms (%.1f cm)"), Stride), Stride > 10.0);
	F.Step(100);
	F.Release(EKeys::W);
	const double Way = FVector::Dist(Foot, F.Sim().ActiveVessel()->Com);
	TestTrue(FString::Printf(TEXT("it got away (%.1f m)"), Way / 100.0), Way > 150.0);
	F.Until(TEXT("the ladder is in reach again"), EKeys::S, [](const FKspEvaState& S) { return S.Has(KspEvaFlag::LadderInReach); }, 2000);
	F.Step(5);
	F.Tap(EKeys::F);
	if (!F.Until(TEXT("it holds the ladder"), EKeys::Invalid, [](const FKspEvaState& S) { return S.FsmState == TEXT("Ladder (Idle)") || S.FsmState == TEXT("Ladder (End Reached)"); }, 200))
	{
		return false;
	}

	// up and in
	F.Until(TEXT("up to the hatch"), EKeys::W, [](const FKspEvaState& S) { return S.Has(KspEvaFlag::AirlockInReach); }, 4000);
	F.Check(TEXT("climbed up"));
	F.Until(TEXT("Ladder (Idle)"));
	F.Step(5);
	TArray<TWeakObjectPtr<UObject>> Held;
	if (const FKspEvaFigure* Figure = F.View()->Find(F.Kerbal))
	{
		for (const TWeakObjectPtr<UStaticMeshComponent>& Piece : Figure->Pieces)
		{
			Held.Add(Piece.Get());
		}
		for (const TWeakObjectPtr<UProceduralMeshComponent>& Skin : Figure->Skins)
		{
			Held.Add(Skin.Get());
		}
		Held.Add(Figure->Actor.Get());
	}
	auto Left = [&Held]()
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		int32 Out = 0;
		for (const TWeakObjectPtr<UObject>& Object : Held)
		{
			Out += Object.IsValid() ? 1 : 0;
		}
		return Out;
	};
	F.Tap(EKeys::B);
	F.Step(40);
	TestTrue(TEXT("the kerbal is not drawn any more"), F.View()->GetFigures().IsEmpty());
	TestTrue(TEXT("the ship is under control"), F.Sim().FrameState().ActiveVesselId != F.Kerbal);
	TestEqual(TEXT("the portraits show all of them again"), F.Panels()->GetData().Portraits.Portraits.Num(), Crew.Num());
	TestTrue(TEXT("something was held"), Held.Num() > 10);
	TestEqual(TEXT("objects left after boarding"), Left(), 0);

	// a change of scene with a kerbal outside
	if (!F.Leave(1) || !F.Check(TEXT("the second one")))
	{
		return false;
	}
	Held.Reset();
	const FKspEvaFigure* Second = F.View()->Find(F.Kerbal);
	for (const TWeakObjectPtr<UStaticMeshComponent>& Piece : Second->Pieces)
	{
		Held.Add(Piece.Get());
	}
	Held.Add(Second->Actor.Get());
	FString Before;
	if (!TestTrue(TEXT("the quicksave"), FFileHelper::LoadFileToString(Before, *F.QuickSave)) || !F.Resume(Before))
	{
		return false;
	}
	TestTrue(TEXT("nobody is outside in the save"), !F.View() || F.View()->GetFigures().IsEmpty());
	TestEqual(TEXT("objects left after the change of scene"), Left(), 0);
	return true;
}

/** The hatch under the mouse, its dialog, the kerbal's own part window. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaHatchTest, "KspUe5.Eva.Hatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaHatchTest::RunTest(const FString& Parameters)
{
	if (!HasExtraction(*this))
	{
		return true;
	}
	FOutside F(*this);
	if (!F.Start(TEXT("eva_hatch"), false))
	{
		return false;
	}
	F.Step(30);
	if (!TestTrue(TEXT("a hatch to point at"), F.PointAtHatch()))
	{
		return false;
	}
	F.Step(2);
	const TSharedPtr<SKspEvaHud> Widget = F.Host().GetWidget();
	const FString Tooltip = FKspSceneFlow::Localize(TEXT("#autoLOC_6002259"));
	TestTrue(TEXT("the game's text"), !Tooltip.IsEmpty() && !Tooltip.StartsWith(TEXT("#")));
	TestEqual(TEXT("the hatch's part"), F.Host().GetHoveredPart(), F.Pod);
	TestEqual(TEXT("the tooltip"), Text(Widget, "eva_tooltip"), Tooltip);
	const FKspPartInstance* Instance = F.Shell->GetPartInstance(F.Pod);
	TestTrue(TEXT("the part is highlighted"), Instance && Instance->RimColor == FLinearColor(0.0f, 1.0f, 0.0f, 1.0f));
	const FVector2D Hatch = F.Mouse;
	F.Mouse = FVector2D(5.0, 5.0);
	F.Step(2);
	TestEqual(TEXT("beside it: none"), F.Host().GetHoveredPart(), 0u);
	TestTrue(TEXT("no highlight"), Instance && Instance->RimColor.G == 0.0f);
	F.Mouse = Hatch;

	auto Click = [&F]()
	{
		F.Press(EKeys::LeftMouseButton);
		F.Step(2);
		F.Release(EKeys::LeftMouseButton);
		F.Step(2);
	};
	// a long press is a drag, not a click
	F.Press(EKeys::LeftMouseButton);
	F.Step(20);
	F.Release(EKeys::LeftMouseButton);
	F.Step(2);
	TestEqual(TEXT("held for 0.4 s: no dialog"), F.Host().GetMenuPart(), 0u);
	Click();
	TArray<FKspEvaCrew> Crew;
	FKspEva::ReadCrew(F.Sim(), F.Pod, Crew);
	TestEqual(TEXT("the hatch's dialog"), F.Host().GetMenuPart(), F.Pod);
	TestEqual(TEXT("one row for everybody in the pod"), Widget->GetData().Menu.Rows.Num(), Crew.Num());
	TestTrue(TEXT("somebody is in it"), Crew.Num() >= 2);
	TestEqual(TEXT("the second one's name"), Text(Widget, "menu_name_1"), Crew.Num() > 1 ? Crew[1].Name : FString());
	TestTrue(TEXT("no tooltip over the dialog"), Text(Widget, "eva_tooltip").IsEmpty());
	ScreenShot(F, TEXT("screen_hatch"));
	F.Mouse = FVector2D(5.0, 5.0);
	Click();
	TestEqual(TEXT("a press beside it closes it"), F.Host().GetMenuPart(), 0u);
	F.Mouse = Hatch;
	F.Step(2);
	Click();
	if (!TestTrue(TEXT("its EVA button"), Widget->Press("menu_1")))
	{
		return false;
	}
	F.Step(12);
	F.Kerbal = F.Host().GetLastKerbal();
	TestEqual(TEXT("the dialog is closed"), F.Host().GetMenuPart(), 0u);
	if (!F.Check(TEXT("through the hatch")))
	{
		return false;
	}
	TestEqual(TEXT("the second one is outside"), F.State().CrewName, Crew[1].Name);

	// the kerbal's part window: a click with the right button on it
	F.Until(TEXT("Ladder (Idle)"));
	F.Step(50);
	FVector2D At;
	if (TestTrue(TEXT("the camera shows the kerbal"), F.Pixel(F.Sim().ActiveVessel()->Com, At)))
	{
		TestEqual(TEXT("the kerbal is under the pointer"), FKspPartWindowHost::PickPart(F.Sim(), At, FVector2D(ViewSize)), F.State().PartId);
		F.Mouse = At;
		F.Step(2);
		F.Press(EKeys::RightMouseButton);
		F.Step(2);
		F.Release(EKeys::RightMouseButton);
		F.Step(3);
		TestEqual(TEXT("its part window"), F.Shell->GetPartWindow()->GetPartId(), F.State().PartId);
	}

	// nobody in the part: refused, and said
	uint32 Empty = 0;
	for (const FKspPartState& Part : F.Sim().Parts())
	{
		Empty = Part.Id != F.Pod && Part.Id != F.State().PartId ? Part.Id : Empty;
	}
	const int32 Last = F.Host().GetLastKerbal();
	F.Host().Leave(Empty, 0, FKspEva::AnyHatch);
	F.Step(4);
	TestEqual(TEXT("nobody left"), F.Host().GetLastKerbal(), Last);
	TMap<FName, FString> Shown;
	HudTexts(*F.Shell->GetHud(), Shown);
	int32 Lines = 0;
	for (const TPair<FName, FString>& Line : Shown)
	{
		Lines += Line.Key.ToString().StartsWith(TEXT("msg_")) && !Line.Value.IsEmpty() && !F.State().Prompts.Contains(Line.Value) ? 1 : 0;
	}
	TestTrue(TEXT("the refusal is on the screen"), Lines > 0);
	return true;
}

/** The dialogs by themselves: what the buttons send, a tourist, the question before boarding. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaWidgetTest, "KspUe5.Eva.Widget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaWidgetTest::RunTest(const FString& Parameters)
{
	const TSharedRef<FKspHudAssets> Assets = MakeShared<FKspHudAssets>(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"))));
	TArray<FString> Sent;
	const TSharedRef<SKspEvaHud> Widget = SNew(SKspEvaHud, &*Assets)
		.OnLeave_Lambda([&Sent](uint32 Part, int32 Index, bool bMenu) { Sent.Add(FString::Printf(TEXT("%u %d %d"), Part, Index, bMenu ? 1 : 0)); })
		.OnTransfer_Lambda([&Sent](uint32 Part, const FString& Kerbal) { Sent.Add(FString::Printf(TEXT("%u %s"), Part, *Kerbal)); })
		.OnAnswer_Lambda([&Sent](bool bYes) { Sent.Add(bYes ? TEXT("yes") : TEXT("no")); });
	FKspEvaHudData Data;
	Widget->Update(Data);
	TestFalse(TEXT("nothing to press at first"), Widget->Press("board_yes") || Widget->Press("menu_0"));
	Data.bMenu = true;
	Data.Menu.Rows = { { 7, 0, TEXT("Jeb"), TEXT("Pilot 5"), true }, { 7, 1, TEXT("Guest"), TEXT("Tourist 0"), false } };
	Data.bQuestion = true;
	Data.QuestionYes = TEXT("Board");
	Data.QuestionNo = TEXT("Cancel");
	Widget->Update(Data);
	const TSharedPtr<SButton> Before = Widget->Control("menu_0");
	Data.Pointer = FVector2D(0.5, 0.5);
	Widget->Update(Data);
	TestTrue(TEXT("the same dialog keeps its buttons"), Widget->Control("menu_0") == Before);
	TestTrue(TEXT("EVA in the dialog"), Widget->Press("menu_0"));
	TestFalse(TEXT("a tourist stays"), Widget->Press("menu_1"));
	TestTrue(TEXT("Transfer in the dialog, for a tourist too"), Widget->Press("menu_move_1"));
	TestTrue(TEXT("the question's answers"), Widget->Press("board_yes") && Widget->Press("board_no"));
	Data.bMenu = Data.bQuestion = false;
	Widget->Update(Data);
	TestFalse(TEXT("closed: nothing to press"), Widget->Press("board_yes") || Widget->Press("menu_0"));
	const TArray<FString> Want = { TEXT("7 0 1"), TEXT("7 Guest"), TEXT("yes"), TEXT("no") };
	TestEqual(TEXT("what was sent"), FString::Join(Sent, TEXT(", ")), FString::Join(Want, TEXT(", ")));
	return true;
}

/** Off the ladder in orbit: jetpack, puffs, lamp, helmet. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaOrbitTest, "KspUe5.Eva.Orbit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaOrbitTest::RunTest(const FString& Parameters)
{
	if (!HasExtraction(*this))
	{
		return true;
	}
	FOutside F(*this);
	FString Pad;
	if (!F.Start(TEXT("eva_orbit"), true) || !TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*F.Shell->MutableSim())))
	{
		return false;
	}
	F.Step(5);
	if (!TestTrue(TEXT("the quicksave is there"), FFileHelper::LoadFileToString(Pad, *F.QuickSave)) || !F.Resume(InOrbit(Pad)))
	{
		return false;
	}
	TestEqual(TEXT("in orbit"), F.Sim().ActiveVessel()->Situation, 32);
	if (!F.Leave(0))
	{
		return false;
	}
	F.Until(TEXT("Ladder (Idle)"));
	F.Tap(EKeys::SpaceBar);
	F.Until(TEXT("Idle (Floating)"));
	const FKspEvaFigure* Figure = F.Check(TEXT("floats"));
	if (!Figure)
	{
		return false;
	}
	TestEqual(TEXT("it carries its jetpack"), Figure->Look.Packs & KspEvaPack::Jetpack, KspEvaPack::Jetpack);
	F.Tap(EKeys::R);
	TestTrue(TEXT("the jetpack is on"), F.State().Has(KspEvaFlag::JetpackDeployed));
	auto Puffs = [&F]()
	{
		int32 Emitting = 0, Particles = 0;
		for (const TPair<uint64, FKspLegacySystem>& Pair : F.Shell->GetEffects()->GuestSystems())
		{
			Emitting += Pair.Value.bEmitting ? 1 : 0;
			Particles += Pair.Value.Sim.Particles.Num();
		}
		return FIntPoint(Emitting, Particles);
	};
	/** The groups that blow. Every nozzle blows when one of its groups does, and only then. */
	auto Groups = [&](const TCHAR* When)
	{
		TSet<FString> On;
		Figure = F.Check(When);
		for (int32 I = 0; Figure && I < Figure->Jets.Num(); ++I)
		{
			if (Figure->Jets[I].bOn)
			{
				On.Add(Figure->Jets[I].Group);
			}
		}
		TestEqual(FString::Printf(TEXT("%s: groups that core knows"), When), Figure ? Figure->Jets.Num() : 0, 12);
		int32 Wrong = 0, Found = 0;
		for (const TPair<uint64, FKspLegacySystem>& Pair : F.Shell->GetEffects()->GuestSystems())
		{
			const FKspEvaNozzle* Nozzle = Figure && Pair.Value.PartId == Figure->PartId
				? Figure->Model->Nozzles.FindByPredicate([&Pair](const FKspEvaNozzle& N) { return uint32(N.Node) == Pair.Value.Id; }) : nullptr;
			if (Nozzle)
			{
				++Found;
				Wrong += Nozzle->Groups.ContainsByPredicate([&On](const FString& G) { return On.Contains(G); }) == Pair.Value.bEmitting ? 0 : 1;
			}
		}
		TestEqual(FString::Printf(TEXT("%s: nozzles"), When), Found, Figure ? Figure->Model->Nozzles.Num() : 0);
		TestEqual(FString::Printf(TEXT("%s: nozzles that do not follow their groups (%s)"), When, *FString::Join(On.Array(), TEXT(" "))), Wrong, 0);
		return On;
	};
	// without a key it is not pushed; it may turn itself (KerbalEVA.UpdateOrientationPID, KerbalEVA.cs:4856), with the turning groups
	int32 Pushed = 0;
	for (int32 I = 0; I < 60; ++I)
	{
		F.Step();
		Figure = F.View()->Find(F.Kerbal);
		for (int32 J = 0; Figure && J < Figure->Jets.Num(); ++J)
		{
			const FKspEvaJets& Jet = Figure->Jets[J];
			Pushed += Jet.bOn && (Jet.Group.StartsWith(TEXT("X")) || Jet.Group.StartsWith(TEXT("Y+")) || Jet.Group.StartsWith(TEXT("Y-")) || Jet.Group.StartsWith(TEXT("Z"))) ? 1 : 0;
		}
	}
	TestEqual(TEXT("no key: frames with a push"), Pushed, 0);
	AddInfo(FString::Printf(TEXT("no key: %s on, %d nozzles blow"), *FString::Join(Groups(TEXT("floats without a key")).Array(), TEXT(" ")), Puffs().X));
	F.Press(EKeys::W);
	F.Step(6);
	const FIntPoint Blows = Puffs();
	const TSet<FString> Forward = Groups(TEXT("flies"));
	AddInfo(FString::Printf(TEXT("W: %s on, %d nozzles blow, %d particles"), *FString::Join(Forward.Array(), TEXT(" ")), Blows.X, Blows.Y));
	TestTrue(TEXT("W: Z+ blows, Z- does not"), Forward.Contains(TEXT("Z+")) && !Forward.Contains(TEXT("Z-")));
	TestTrue(TEXT("nozzles blow"), Blows.X > 0 && Blows.Y > 0);
	F.Release(EKeys::W);

	TestTrue(TEXT("the lamp is off"), Figure && Figure->Lamp.IsValid() && !Figure->Lamp->IsVisible());
	F.Tap(EKeys::U);
	F.Step(2);
	Figure = F.Check(TEXT("lamp"));
	TestTrue(TEXT("U: core's lamp"), F.State().Has(KspEvaFlag::Lamp));
	TestTrue(TEXT("the lamp shines"), Figure && Figure->Lamp->IsVisible() && Figure->Lamp->Intensity > 0.0f);
	F.Tap(EKeys::U);
	F.Step(2);
	TestTrue(TEXT("U again: off"), Figure && !Figure->Lamp->IsVisible());
	TestTrue(TEXT("it wears its helmet"), F.State().Has(KspEvaFlag::Helmet) && (Figure->Shown & KspEvaShow::Helmet) != 0);
	return true;
}

/** Without the extraction: one warning, no kerbal, no crash. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaMissingTest, "KspUe5.Eva.Missing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaMissingTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("kerbals outside: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FOutside F(*this);
	F.Shell->OnEvaCreated = [](UKspEvaView& View) { View.AssetFolder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("no_such_folder")); };
	if (!F.Start(TEXT("eva_missing"), false) || !F.Leave(0))
	{
		return false;
	}
	F.Step(50);
	const FKspEvaFigure* Figure = F.View() ? F.View()->Find(F.Kerbal) : nullptr;
	TestTrue(TEXT("the kerbal is there, and nothing is drawn for it"), Figure && !Figure->Model && Figure->Pieces.IsEmpty() && Figure->Skins.IsEmpty());
	int32 Meshes = 0;
	if (Figure && Figure->Actor.IsValid())
	{
		TArray<UPrimitiveComponent*> Components;
		Figure->Actor->GetComponents(Components);
		Meshes = Components.Num();
	}
	TestEqual(TEXT("components on its actor"), Meshes, 0);
	F.Tap(EKeys::B);
	F.Step(10);
	TestTrue(TEXT("it still boards"), F.Sim().FrameState().ActiveVesselId != F.Kerbal);
	F.Shell->OnEvaCreated = nullptr;
	return true;
}

/** What 1 and 20 kerbals cost on the game thread. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaCostTest, "KspUe5.Eva.Cost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaCostTest::RunTest(const FString& Parameters)
{
	if (!HasExtraction(*this))
	{
		return true;
	}
	FKspTestWorld World;
	UKspEvaView* View = NewObject<UKspEvaView>(World.World);
	UKspPartAssets* Assets = NewObject<UKspPartAssets>(World.World);
	View->AssetFolder = EvaFolder();
	TArray<FString> Parts = View->GetAssets().PartNames();
	Parts.Sort();
	if (!TestTrue(TEXT("kerbals"), Parts.Num() > 0))
	{
		return false;
	}
	TArray<AActor*> Actors;
	for (int32 I = 0; I < 20; ++I)
	{
		AActor* Actor = World.World->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocation(FVector(0.0, 150.0 * I, 0.0));
		Actors.Add(Actor);
	}
	for (const int32 Count : { 1, 20 })
	{
		View->Reset();
		FKspEvaCost Sum;
		double Whole = 0.0, Render = 0.0;
		constexpr int32 Warm = 20, Frames = 200;
		for (int32 Frame = 0; Frame < Warm + Frames; ++Frame)
		{
			double Clock = FPlatformTime::Seconds();
			for (int32 I = 0; I < Count; ++I)
			{
				FKspEvaState State;
				State.PartName = Parts[I % Parts.Num()];
				State.PartId = uint32(I + 1);
				State.Flags = KspEvaFlag::Ready | KspEvaFlag::Helmet | KspEvaFlag::NeckRing | KspEvaFlag::Lamp;
				FKspEvaLook Look;
				Look.Packs = KspEvaPack::Jetpack | KspEvaPack::Backpack;
				// in the middle of a change from standing to walking: two clips
				TArray<FKspEvaClip> Clips;
				Clips.AddDefaulted(2);
				Clips[0].Name = TEXT("idle");
				Clips[1].Name = TEXT("wkC_forward");
				Clips[0].Weight = Clips[1].Weight = 0.5f;
				Clips[0].Time = Clips[1].Time = 0.02f * Frame + 0.1f * I;
				View->Show(I + 1, *Actors[I], *Assets, State, Look, Clips);
			}
			View->Draw(0.02, 1.0f);
			World.World->SendAllEndOfFrameUpdates();
			const double Game = FPlatformTime::Seconds() - Clock;
			Clock = FPlatformTime::Seconds();
			FlushRenderingCommands();
			if (Frame >= Warm)
			{
				const FKspEvaCost& Cost = View->GetCost();
				Sum.Vertices = Cost.Vertices;
				Sum.PoseMs += Cost.PoseMs / Frames;
				Sum.SkinMs += Cost.SkinMs / Frames;
				Sum.ApplyMs += Cost.ApplyMs / Frames;
				Whole += 1000.0 * Game / Frames;
				Render += 1000.0 * (FPlatformTime::Seconds() - Clock) / Frames;
			}
		}
		AddInfo(FString::Printf(TEXT("%d kerbals, %d skinned vertices: animation %.3f ms, skinning %.3f ms, components %.3f ms; with the engine's end-of-frame updates %.3f ms ")
			TEXT("on the game thread, then %.3f ms until the render thread is done"), Count, Sum.Vertices, Sum.PoseMs, Sum.SkinMs, Sum.ApplyMs, Whole, Render));
		TestEqual(TEXT("all of them are drawn"), View->GetCost().Figures, Count);
		TestTrue(TEXT("less than a frame"), Whole < 16.0);
	}
	View->Reset();
	return true;
}

/** Beside the pod on the launch pad, on the ladder, the hatch and its window, all eight kinds in a row, with the jetpack in orbit, and at night with the lamp. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEvaPicturesTest, "KspUe5.Eva.Pictures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEvaPicturesTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this) || !HasExtraction(*this))
	{
		return true;
	}
	AddExpectedMessage(TEXT("effects: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FOutside F(*this);
	FString Pad;
	if (!F.Start(TEXT("eva_pictures"), true, true) || !TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*F.Shell->MutableSim())))
	{
		return false;
	}
	F.Step(5);
	if (!TestTrue(TEXT("the quicksave is there"), FFileHelper::LoadFileToString(Pad, *F.QuickSave)))
	{
		return false;
	}
	FKspShot Shot(F.World.World);
	auto Look = [&](const TCHAR* Name, const FVector& Eye, const FVector& At, const FVector& Above, double Fov)
	{
		Shot.Take(F.World.World, Eye, FRotationMatrix::MakeFromXZ(At - Eye, Above).Rotator(), Fov);
		TestTrue(FString::Printf(TEXT("picture %s"), Name), Shot.SavePng(FPaths::Combine(ShotFolder(), FString(Name) + TEXT(".png"))));
	};
	/** From the kerbal's own axes: metres ahead, to its right, above it. */
	auto Near = [&](const TCHAR* Name, const FVector& From, const FVector& To, double Fov = 45.0)
	{
		const FKspEvaFigure* Figure = F.Check(Name);
		if (Figure)
		{
			const FTransform& Kerbal = Figure->Actor->GetActorTransform();
			Look(Name, Kerbal.TransformPosition(From * 100.0), Kerbal.TransformPosition(To * 100.0), Kerbal.GetUnitAxis(EAxis::Z), Fov);
		}
	};
	auto Player = [&](const TCHAR* Name)
	{
		const FKspCameraState& View = F.Sim().Camera();
		Shot.Take(F.World.World, F.Shell->GetAnchor().ToWorld(View.Position), View.Rotation.Rotator(), View.VerticalFov);
		TestTrue(FString::Printf(TEXT("picture %s"), Name), Shot.SavePng(FPaths::Combine(ShotFolder(), FString(Name) + TEXT(".png"))));
		ScreenShot(F, *(FString(TEXT("screen_")) + Name));
	};

	// the crew list, the hatch under the pointer and its window
	if (TestTrue(TEXT("a hatch to point at"), F.PointAtHatch()))
	{
		F.Step(2);
		Player(TEXT("hatch_player"));
		F.Press(EKeys::LeftMouseButton);
		F.Step(2);
		F.Release(EKeys::LeftMouseButton);
		F.Step(2);
		TestEqual(TEXT("the hatch's window"), F.Host().GetMenuPart(), F.Pod);
		ScreenShot(F, TEXT("screen_hatch_window"));
		F.Mouse = FVector2D(5.0, 5.0);
		F.Press(EKeys::LeftMouseButton);
		F.Step(2);
		F.Release(EKeys::LeftMouseButton);
		F.Step(2);
		TestEqual(TEXT("closed again"), F.Host().GetMenuPart(), 0u);
	}

	// on the ladder at the hatch, then on the pad beside the pod, which it faces
	if (!F.Leave(0) || !F.Until(TEXT("Ladder (Idle)")))
	{
		return false;
	}
	F.Step(50);
	Near(TEXT("ladder_behind"), FVector(-2.2, 1.4, 0.7), FVector(0.3, 0.0, 0.1));
	Near(TEXT("ladder_side"), FVector(-0.3, 2.2, 0.2), FVector(0.2, 0.0, 0.1));
	Player(TEXT("ladder_player"));
	F.Tap(EKeys::SpaceBar);
	if (!F.Stand())
	{
		return false;
	}
	Near(TEXT("pad_face"), FVector(0.9, 0.15, 0.45), FVector(0.0, 0.0, 0.3), 30.0);
	Near(TEXT("pad_back"), FVector(-2.0, -0.9, 0.7), FVector(0.0, 0.0, 0.1));
	F.Tap(EKeys::O);   // the helmet comes off where there is air to breathe
	F.Step(50);
	AddInfo(FString::Printf(TEXT("O: helmet %s"), F.State().Has(KspEvaFlag::Helmet) ? TEXT("on") : TEXT("off")));
	Near(TEXT("pad_no_helmet"), FVector(1.2, 0.3, 0.5), FVector(0.0, 0.0, 0.25), 35.0);
	F.Tap(EKeys::O);
	F.Step(20);
	F.Press(EKeys::S);
	F.Step(90);
	Near(TEXT("pad_walks"), FVector(1.2, 2.2, 0.4), FVector(0.0, 0.0, 0.0));
	F.Release(EKeys::S);
	F.Until(TEXT("Idle (Grounded)"));
	Near(TEXT("pad_front"), FVector(2.4, 0.5, 0.5), FVector(0.0, 0.0, 0.1));   // it has turned its back to the pod
	Player(TEXT("pad_player"));

	// its shaded side with the shell's older light and with the game's (WP-UE-11f)
	if (IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Light")))
	{
		const int32 WasOn = Switch->GetInt();
		for (int32 I = 0; I < 2; ++I)
		{
			Switch->Set(I, ECVF_SetByCode);
			F.Step(2);
			if (const FKspEvaFigure* Figure = F.Check(TEXT("shade")))
			{
				const FTransform& Kerbal = Figure->Actor->GetActorTransform();
				const FVector Above = Kerbal.GetUnitAxis(EAxis::Z);
				const FVector Level = FVector::VectorPlaneProject(F.Sim().SunDirection(), Above).GetSafeNormal();
				Look(I ? TEXT("shade_after") : TEXT("shade_before"), Kerbal.GetLocation() - Level * 220.0 + Above * 40.0, Kerbal.GetLocation() + Above * 5.0, Above, 45.0);
			}
		}
		Switch->Set(WasOn, ECVF_SetByCode);
		F.Step(2);
	}

	// all kinds in a row, with everything they can carry shown one after the other
	if (const FKspEvaFigure* Figure = F.View()->Find(F.Kerbal))
	{
		UKspEvaView* Row = NewObject<UKspEvaView>(F.World.World);
		UKspPartAssets* Assets = NewObject<UKspPartAssets>(F.World.World);
		Row->AssetFolder = EvaFolder();
		TArray<FString> Parts = Row->GetAssets().PartNames();
		Parts.Sort();
		const FTransform Kerbal = Figure->Actor->GetActorTransform();
		TArray<AActor*> Actors;
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			AActor* Actor = F.World.World->SpawnActor<AActor>();
			USceneComponent* Root = NewObject<USceneComponent>(Actor);
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
			Actor->SetActorLocationAndRotation(Kerbal.TransformPosition(FVector(150.0, 85.0 * (I - 0.5 * (Parts.Num() - 1)), 0.0)), Kerbal.GetRotation());
			Actors.Add(Actor);
			FKspEvaState State;
			State.PartName = Parts[I];
			State.PartId = uint32(I + 1);
			State.Flags = KspEvaFlag::Ready | (I % 2 ? KspEvaFlag::NeckRing : KspEvaFlag::Helmet | KspEvaFlag::NeckRing);
			FKspEvaLook Dress;
			Dress.Packs = I % 4 < 2 ? KspEvaPack::Jetpack : KspEvaPack::BackpackAlone;
			Dress.FlagUrl = TEXT("Squad/Flags/default");
			TArray<FKspEvaClip> Clips;
			Clips.AddDefaulted();
			Clips[0].Name = I % 2 ? TEXT("wkC_forward") : TEXT("idle");
			Clips[0].Weight = 1.0f;
			Clips[0].Time = 0.35f;
			Row->Show(I + 1, *Actor, *Assets, State, Dress, Clips);
			AddInfo(FString::Printf(TEXT("row, from its left: %s, %s, %s"), *Parts[I], *Clips[0].Name, I % 4 < 2 ? TEXT("jetpack") : TEXT("backpack")));
		}
		Row->Draw(0.0, F.Shell->GetSky() ? F.Shell->GetSky()->SunFactor() : 1.0f);
		Look(TEXT("row_front"), Kerbal.TransformPosition(FVector(750.0, 0.0, 60.0)), Kerbal.TransformPosition(FVector(150.0, 0.0, 0.0)), Kerbal.GetUnitAxis(EAxis::Z), 42.0);
		for (AActor* Actor : Actors)   // the pod is behind them: they turn round
		{
			Actor->SetActorRotation(Actor->GetActorQuat() * FQuat(FVector::UpVector, UE_DOUBLE_PI));
		}
		Row->Draw(0.0, F.Shell->GetSky() ? F.Shell->GetSky()->SunFactor() : 1.0f);
		Look(TEXT("row_back"), Kerbal.TransformPosition(FVector(750.0, 0.0, 60.0)), Kerbal.TransformPosition(FVector(150.0, 0.0, 0.0)), Kerbal.GetUnitAxis(EAxis::Z), 42.0);
		Row->Reset();
		for (AActor* Actor : Actors)
		{
			Actor->Destroy();
		}
	}

	// night: half a day after the start, which is shortly after noon there
	if (!F.Resume(Later(Pad, 10800.0)) || !F.Leave(0))
	{
		return false;
	}
	F.Until(TEXT("Ladder (Idle)"));
	F.Tap(EKeys::SpaceBar);
	F.Stand();
	F.Tap(EKeys::U);
	F.Step(5);
	TestTrue(TEXT("the lamp is on"), F.State().Has(KspEvaFlag::Lamp));
	TestTrue(TEXT("it is night"), F.Shell->GetSky() && F.Shell->GetSky()->SunFactor() == 0.0f);
	Near(TEXT("night_beam"), FVector(-1.8, 1.6, 0.9), FVector(1.5, 0.0, 0.0));   // on the pod, which it faces
	F.Press(EKeys::S);
	F.Step(90);
	F.Release(EKeys::S);
	F.Until(TEXT("Idle (Grounded)"));
	Near(TEXT("night_front"), FVector(2.4, 0.8, 0.4), FVector(0.0, 0.0, 0.1));
	Player(TEXT("night_player"));

	// the jetpack in orbit
	if (!F.Resume(InOrbit(Pad)) || !F.Leave(0))
	{
		return false;
	}
	F.Until(TEXT("Ladder (Idle)"));
	F.Tap(EKeys::SpaceBar);
	F.Until(TEXT("Idle (Floating)"));
	F.Tap(EKeys::R);
	F.Press(EKeys::S);
	F.Step(60);
	Near(TEXT("orbit_jets"), FVector(1.2, 1.9, 0.5), FVector(0.0, 0.0, 0.0));
	Near(TEXT("orbit_back"), FVector(-1.8, 1.0, 0.5), FVector(0.0, 0.0, 0.0));
	F.Release(EKeys::S);
	F.Press(EKeys::LeftShift);
	F.Step(10);
	Near(TEXT("orbit_up"), FVector(1.6, 1.4, 0.2), FVector(0.0, 0.0, 0.0));
	Player(TEXT("orbit_player"));
	F.Release(EKeys::LeftShift);
	AddInfo(FString::Printf(TEXT("pictures in %s"), *ShotFolder()));
	return true;
}

#endif
