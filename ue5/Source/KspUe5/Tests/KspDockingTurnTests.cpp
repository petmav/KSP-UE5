// WP-UE-72: an unlocked docking port turns its model (ModuleDockingNode.cs:1539), seen on the drawn part.
#include "Components/SceneCaptureComponent.h"
#include "HAL/FileManager.h"
#include "KspDebug.h"
#include "KspInputDevice.h"
#include "KspPartAssets.h"
#include "KspPartModel.h"
#include "KspPartWindow.h"
#include "KspPartWindowHost.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestShot.h"
#include "KspTestSlider.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspDockingTurnTest
{
	const FIntPoint ViewSize(1280, 720);

	/** A probe core with two docking ports on it, face to face: preattached (ModuleDockingNode.cs:795 lateFSMStart). */
	FString Craft()
	{
		auto Part = [](const TCHAR* Id, double Y, const TCHAR* Rotation, const TCHAR* Links)
		{
			return FString::Printf(TEXT("PART\n{\n\tpart = %s\n\tpartName = Part\n\tpos = 0,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = 0,%.9g,0\n\trot = %s\n")
				TEXT("\tattRot = 0,0,0,1\n\tattRot0 = %s\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n")
				TEXT("\tattm = 0\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n%s%s}\n"), Id, Y, Y, Rotation, Rotation, Links,
				// a craft the game wrote lists the part's modules; a port finds its attach node when its own block is loaded
				FCString::Strstr(Id, TEXT("dockingPort2")) ? TEXT("\tMODULE\n\t{\n\t\tname = ModuleDockingNode\n\t}\n") : TEXT(""));
		};
		const double Core = 0.1870818, Port = 0.2828832, Y = 2.0;
		return TEXT("ship = Ports\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n")
			+ Part(TEXT("probeCoreOcto.v2_100"), Y, TEXT("0,0,0,1"), TEXT("\tlink = dockingPort2_101\n\tattN = top,dockingPort2_101_0|0.1870818|0\n"))
			+ Part(TEXT("dockingPort2_101"), Y + Core, TEXT("0,0,0,1"),
				TEXT("\tlink = dockingPort2_102\n\tattN = bottom,probeCoreOcto.v2_100_0|0|0\n\tattN = top,dockingPort2_102_0|0.2828832|0\n"))
			+ Part(TEXT("dockingPort2_102"), Y + Core + 2.0 * Port, TEXT("1,0,0,0"), TEXT("\tattN = top,dockingPort2_101_0|0.2828832|0\n"));
	}

	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		TUniquePtr<FKspShot> Shot;
		double Clock = 0.0;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight()
		{
			Shell->StopSim();
			FKspGame::Shutdown();
		}
		const FKspSim& Sim() const { return *Shell->GetSim(); }

		void Picture(const TCHAR* Name, uint32 Part)
		{
			const FKspPartInstance* Instance = Shell->GetPartInstance(Part);
			if (!FApp::CanEverRender() || !Instance || !Instance->Root.IsValid())
			{
				return;
			}
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			// from the side of the port, a little above: the ring and what is painted on it
			const FVector At = Instance->Root->GetComponentLocation();
			const FVector From = At + (Instance->Root->GetRightVector() * 0.9 + Instance->Root->GetUpVector() * 0.35).GetSafeNormal() * 350.0;
			Shot->Take(World.World, From, (At - From).Rotation(), 40.0);
			Shot->SavePng(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue72"), FString(Name) + TEXT(".png")));
		}

		bool Start()
		{
			FKspGameConfig Config = UKspSimSubsystem::DefaultGameConfig();
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("portturn")));
			Config.SavesDir = FPaths::Combine(Dir, TEXT("saves"));
			Config.GuidSeed = 4242;
			IFileManager::Get().DeleteDirectory(*Dir, false, true);
			IFileManager::Get().MakeDirectory(*Dir, true);
			const FString File = FPaths::Combine(Dir, TEXT("ports.craft"));
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config))
			{
				FKspGame::Shutdown();
			}
			FString Error;
			if (!FFileHelper::SaveStringToFile(Craft(), *File) || !Shell->StartSandboxFlight(Config, TEXT("portturn"), File, TEXT("LaunchPad"), Error))
			{
				T.AddError(FString::Printf(TEXT("cannot fly %s: %s (a game copy is needed: -KspGameRoot)"), *File, *Error));
				return false;
			}
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, FVector2D::ZeroVector, true, false, float(Clock));
				return true;
			};
			Step(200);
			return T.TestNotNull(TEXT("the sim runs"), Shell->GetSim()) && T.TestNotNull(TEXT("an active vessel"), Shell->GetSim()->ActiveVessel());
		}

		void Step(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
			{
				Clock += 0.02;
				World.Tick(0.02f);
			}
		}

		bool Click(FName Name)
		{
			FKspPartWindowHost& Host = *Shell->GetPartWindow();
			const TSharedPtr<SWidget> Widget = Host.GetWindow() ? Host.GetWindow()->Control(Name) : nullptr;
			if (!T.TestTrue(FString::Printf(TEXT("the window has %s"), *Name.ToString()), Widget.IsValid()))
			{
				return false;
			}
			StaticCastSharedPtr<SButton>(Widget)->SimulateClick();
			Step(3);
			return true;
		}

		/** The part's "port" object against the part itself, as it is drawn. */
		bool Ring(uint32 Part, FQuat& Out) const
		{
			const FKspPartInstance* Instance = Shell->GetPartInstance(Part);
			if (!Instance || !Instance->Template || !Instance->Root.IsValid())
			{
				return false;
			}
			const int32 Node = Instance->Template->Nodes.IndexOfByPredicate([](const FKspPartNodeTemplate& N) { return N.Name == TEXT("port"); });
			FTransform Drawn;
			bool bShown = false;
			if (Node == INDEX_NONE || !Shell->FindPartNode(Part, Node, Drawn, bShown))
			{
				return false;
			}
			Out = Instance->Root->GetComponentQuat().Inverse() * Drawn.GetRotation();
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspDockingTurnTest, "KspUe5.PartState.DockingTurn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspDockingTurnTest::RunTest(const FString& Parameters)
{
	using namespace KspDockingTurnTest;
	FFlight F(*this);
	if (!F.Start())
	{
		return false;
	}
	// the upper port: the one with a parent that is a port, whose joint turns (ModuleDockingNode.cs:346)
	uint32 Port = 0;
	double Highest = -1e30;
	for (const FKspPartState& Part : F.Sim().Parts())
	{
		FQuat Ring;
		const FKspPartInstance* Instance = F.Shell->GetPartInstance(Part.Id);
		if (F.Ring(Part.Id, Ring) && Instance->Root->GetComponentLocation().Z > Highest)
		{
			Highest = Instance->Root->GetComponentLocation().Z;
			Port = Part.Id;
		}
	}
	if (!TestTrue(TEXT("a port that can be unlocked"), Port != 0))
	{
		return false;
	}
	FQuat Before, After;
	if (!TestTrue(TEXT("the port's ring is drawn"), F.Ring(Port, Before)))
	{
		return false;
	}
	// the angle and the lock are offered while the part's window is open (ModuleDockingNode.cs:1315 UpdatePAWUI)
	// "Rotation" of a port is an advanced tweakable
	TestTrue(TEXT("advanced tweakables on"), FKspGame::SetSetting(TEXT("ADVANCED_TWEAKABLES"), TEXT("True")));
	F.Picture(TEXT("port_before"), Port);
	FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
	Host.Open(Port, FVector2D(0.3, 0.2));
	F.Step(10);
	TArray<FKspPartWindowItem> Items;
	F.Sim().ReadPartWindow(Port, Items);
	for (const FKspPartWindowItem& I : Items)
	{
		AddInfo(FString::Printf(TEXT("port item %d [%s] %s"), I.Kind, *I.Name, *I.ValueText));
	}
	const FKspPartWindowItem* Locked = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("nodeIsLocked"); });
	if (!TestNotNull(TEXT("the port can be unlocked"), Locked))
	{
		return false;
	}
	const int32 Module = Locked->ModuleIndex;
	if (!F.Click(FName(*FString::Printf(TEXT("toggle_%d_nodeIsLocked"), Module))))
	{
		return false;
	}
	F.Step(10);
	const TSharedPtr<SKspPartWindow> Window = Host.GetWindow();
	const TSharedPtr<SWidget> Slider = Window ? Window->Control(FName(*FString::Printf(TEXT("slider_%d_targetAngle"), Module))) : nullptr;
	if (!TestTrue(TEXT("the target angle slider"), Window && KspTestSlider::ClickSlider(*Window, Slider, 1.0, ViewSize)))
	{
		return false;
	}
	F.Step(400);
	TestTrue(TEXT("the ring is still drawn"), F.Ring(Port, After));
	const double Turned = FMath::RadiansToDegrees(Before.AngularDistance(After));
	AddInfo(FString::Printf(TEXT("the drawn ring turned by %.2f degrees"), Turned));
	// a port goes to 15 degrees either way (hardMinMaxLimits, ModuleDockingNode.cs:138)
	TestTrue(TEXT("the drawn ring turned by 15 degrees"), FMath::Abs(Turned - 15.0) < 0.5);
	Host.Close();
	F.Step(3);
	F.Picture(TEXT("port_turned"), Port);
	return true;
}

#endif
