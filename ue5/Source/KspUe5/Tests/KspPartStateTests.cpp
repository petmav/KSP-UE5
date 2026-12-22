// Automation tests of the model state on the part components (WP-UE-10, second half). Run:
//   Scripts\test.ps1 -Filter KspUe5.Parts.Node
// They fly on the repository's GameData mirror with its reduced models, which have rigs but no meshes: every rig node gets a component
// (UKspSimSubsystem::bBuildEveryPartNode), so transforms, parents and visibility are exercised; nothing is drawn.
#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "KspInputDevice.h"
#include "KspModel.h"
#include "KspPartModel.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Largest difference the comparison allows: relative for locations and scales (of max(1, |value|) cm), absolute for quaternion parts. */
	constexpr double NodeTolerance = 1e-6;

	double RelativeError(const FVector& A, const FVector& B)
	{
		return (A - B).GetAbsMax() / FMath::Max(1.0, B.GetAbsMax());
	}

	double QuatError(const FQuat& A, const FQuat& B)
	{
		const double Sign = (A | B) < 0.0 ? -1.0 : 1.0;
		return FMath::Max(FMath::Max(FMath::Abs(A.X - Sign * B.X), FMath::Abs(A.Y - Sign * B.Y)),
			FMath::Max(FMath::Abs(A.Z - Sign * B.Z), FMath::Abs(A.W - Sign * B.W)));
	}

	uint64 NodeKey(uint32 PartId, int32 Node) { return (uint64(PartId) << 32) | uint32(Node); }

	/** One flight on the mirror, and the comparison of every node component with the snapshot after each frame. */
	struct FNodeFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Subsystem = nullptr;
		/** Flight-scene frames run so far; the script is keyed on it. */
		int32 Frame = 0;
		/** Keys going down / up in a flight frame. */
		TMultiMap<int32, TPair<FKey, bool>> Keys;

		/** The part type's rig, read independently of the shell's template. */
		TMap<uint32, FKspPartRig> Rigs;
		TSet<uint64> ListedLast;
		int64 Compared = 0, Listed = 0, Hidden = 0, Reparented = 0, Scaled = 0, Restored = 0, Moved = 0, Errors = 0;
		double WorstLocation = 0.0, WorstRotation = 0.0, WorstScale = 0.0;

		explicit FNodeFlight(FAutomationTestBase& InT) : T(InT) {}

		~FNodeFlight()
		{
			if (Subsystem)
			{
				Subsystem->StopSim();
			}
			T.TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
		}

		bool Start(const TCHAR* Name, const FString& Craft)
		{
			const FKspGameConfig Config = KspTestPaths::MirrorGameConfig(Name);
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			Subsystem = World.World->GetSubsystem<UKspSimSubsystem>();
			FString Error;
			if (!Subsystem->StartSandboxFlight(Config, Name, Craft, TEXT("LaunchPad"), Error))
			{
				T.AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
				return false;
			}
			Subsystem->FixedFrameDt = 0.02;
			Subsystem->PresentOverride = true;
			Subsystem->bBuildEveryPartNode = true;
			Subsystem->InputSource = [this](FKspInputFrame& Input)
			{
				if (Subsystem->GetSim()->CurrentScene() != KspScene::Flight)
				{
					return false;
				}
				FKspInputDevice* Device = Subsystem->GetInputDevice();
				TArray<TPair<FKey, bool>> Now;
				Keys.MultiFind(Frame, Now, true);
				for (const TPair<FKey, bool>& Key : Now)
				{
					Key.Value ? Device->KeyDown(Key.Key) : Device->KeyUp(Key.Key);
				}
				Device->TakeFrame(Input, FIntPoint(1280, 720), FVector2D(0.0, 720.0), true, false, float(Frame) * 0.02f);
				return true;
			};
			World.Tick(0.02f);
			return T.TestNotNull(TEXT("the sim runs"), Subsystem->GetSim()) && T.TestEqual(TEXT("flight scene"), Subsystem->GetSim()->CurrentScene(), KspScene::Flight);
		}

		/** A key held from `From` up to (not including) `To`; To = From + 1 is a tap. */
		void Hold(const FKey& Key, int32 From, int32 To)
		{
			Keys.Add(From, TPair<FKey, bool>(Key, true));
			Keys.Add(To, TPair<FKey, bool>(Key, false));
		}

		bool RunTo(int32 End)
		{
			while (Frame < End)
			{
				World.Tick(0.02f);
				if (!Subsystem->GetSim())
				{
					T.AddError(FString::Printf(TEXT("the sim stopped at flight frame %d"), Frame));
					return false;
				}
				Compare();
				++Frame;
			}
			return true;
		}

		void Fail(const FString& What)
		{
			if (++Errors <= 10)
			{
				T.AddError(FString::Printf(TEXT("frame %d: %s"), Frame, *What));
			}
		}

		const FKspPartRig& Rig(uint32 ModelId)
		{
			if (FKspPartRig* Found = Rigs.Find(ModelId))
			{
				return *Found;
			}
			FKspPartRig& Out = Rigs.Add(ModelId);
			FKspModels::GetPartRig(ModelId, Out);
			return Out;
		}

		void Compare()
		{
			const FKspSim& Sim = *Subsystem->GetSim();
			TMap<uint64, const FKspNodeState*> States;
			for (const FKspNodeState& State : Sim.Nodes())
			{
				States.Add(NodeKey(State.PartId, State.Node), &State);
			}
			TSet<uint64> Seen;
			for (const FKspPartState& Part : Sim.Parts())
			{
				const FKspPartInstance* Instance = Subsystem->GetPartInstance(Part.Id);
				if (!Instance || !Instance->Root.IsValid())
				{
					Fail(FString::Printf(TEXT("part %u is not presented"), Part.Id));
					continue;
				}
				const FKspPartRig& Type = Rig(Part.ModelId);
				if (Instance->Nodes.Num() != Type.Nodes.Num())
				{
					Fail(FString::Printf(TEXT("part %u has %d node slots, its rig %d nodes"), Part.Id, Instance->Nodes.Num(), Type.Nodes.Num()));
					continue;
				}
				for (int32 N = 0; N < Type.Nodes.Num(); ++N)
				{
					const USceneComponent* Component = Instance->Nodes[N].Get();
					const FKspNodeState* const* Entry = States.Find(NodeKey(Part.Id, N));
					if (!Component)
					{
						Fail(FString::Printf(TEXT("part %u node %d has no component"), Part.Id, N));
						continue;
					}
					const FKspRigNode& Default = Type.Nodes[N];
					const USceneComponent* Parent = Default.Parent == INDEX_NONE ? Instance->Root.Get() : Instance->Nodes[Default.Parent].Get();
					FTransform Expected = Default.Local;
					bool bVisible = true;
					if (Entry)
					{
						const FKspNodeState& State = **Entry;
						Seen.Add(NodeKey(Part.Id, N));
						++Listed;
						Hidden += State.bHidden;
						Reparented += State.bReparented;
						Scaled += State.bHasScale && !State.Local.GetScale3D().Equals(Default.Local.GetScale3D(), 1e-6);
						Expected = State.Local;
						if (!State.bHasScale)
						{
							Expected.SetScale3D(Default.Local.GetScale3D());
						}
						bVisible = !State.bHidden;
						if (State.bReparented)
						{
							const FKspPartInstance* Other = Subsystem->GetPartInstance(State.ParentPartId);
							Parent = Other ? Other->Root.Get() : nullptr;
						}
						Moved += !Expected.Equals(Default.Local, 1e-6);
					}
					else if (ListedLast.Contains(NodeKey(Part.Id, N)))
					{
						++Restored;
					}
					++Compared;
					if (!Parent || Component->GetAttachParent() != Parent)
					{
						Fail(FString::Printf(TEXT("part %u node %d (%s): wrong parent"), Part.Id, N, *Default.Name));
						continue;
					}
					if (Component->GetVisibleFlag() != bVisible)
					{
						Fail(FString::Printf(TEXT("part %u node %d (%s): visible %d, expected %d"), Part.Id, N, *Default.Name, Component->GetVisibleFlag(), bVisible));
					}
					const FTransform Actual = Component->GetRelativeTransform();
					// the component's transform in the world must be the expected local one under its parent (nothing stale)
					const FTransform InWorld = Component->GetComponentTransform();
					const FTransform Want = Expected * Parent->GetComponentTransform();
					const double Location = FMath::Max(RelativeError(Actual.GetTranslation(), Expected.GetTranslation()),
						(InWorld.GetTranslation() - Want.GetTranslation()).GetAbsMax() / FMath::Max(1.0, Expected.GetTranslation().GetAbsMax()));
					const double Rotation = FMath::Max(QuatError(Actual.GetRotation(), Expected.GetRotation()), QuatError(InWorld.GetRotation(), Want.GetRotation()));
					const double Scale = FMath::Max(RelativeError(Actual.GetScale3D(), Expected.GetScale3D()), RelativeError(InWorld.GetScale3D(), Want.GetScale3D()));
					WorstLocation = FMath::Max(WorstLocation, Location);
					WorstRotation = FMath::Max(WorstRotation, Rotation);
					WorstScale = FMath::Max(WorstScale, Scale);
					if (Location > NodeTolerance || Rotation > NodeTolerance || Scale > NodeTolerance)
					{
						Fail(FString::Printf(TEXT("part %u node %d (%s): location %.3g, rotation %.3g, scale %.3g"), Part.Id, N, *Default.Name, Location, Rotation, Scale));
					}
				}
			}
			for (const FKspNodeState& State : Sim.Nodes())
			{
				if (!Seen.Contains(NodeKey(State.PartId, State.Node)))
				{
					Fail(FString::Printf(TEXT("listed node %d of part %u was not compared"), State.Node, State.PartId));
				}
			}
			ListedLast = MoveTemp(Seen);
		}

		/** The relative transform of every node component. */
		TMap<uint64, FTransform> Pose() const
		{
			TMap<uint64, FTransform> Out;
			for (const FKspPartState& Part : Subsystem->GetSim()->Parts())
			{
				const FKspPartInstance* Instance = Subsystem->GetPartInstance(Part.Id);
				for (int32 N = 0; Instance && N < Instance->Nodes.Num(); ++N)
				{
					if (const USceneComponent* Component = Instance->Nodes[N].Get())
					{
						Out.Add(NodeKey(Part.Id, N), Component->GetRelativeTransform());
					}
				}
			}
			return Out;
		}

		/** Nodes whose pose differs: turned by more than Degrees or moved by more than 0.1 cm. Names collects the part types. */
		int32 Differences(const TMap<uint64, FTransform>& A, const TMap<uint64, FTransform>& B, double Degrees, const TCHAR* PartFilter,
			TSet<FString>& Names, double& MaxDegrees) const
		{
			TMap<uint32, FString> NameOfPart;
			for (const FKspPartState& Part : Subsystem->GetSim()->Parts())
			{
				NameOfPart.Add(Part.Id, FKspGame::ModelName(Part.ModelId));
			}
			int32 Count = 0;
			MaxDegrees = 0.0;
			for (const TPair<uint64, FTransform>& Pair : A)
			{
				const FTransform* Other = B.Find(Pair.Key);
				const FString* Name = NameOfPart.Find(uint32(Pair.Key >> 32));
				if (!Other || !Name || (PartFilter && !Name->Contains(PartFilter)))
				{
					continue;
				}
				const double Angle = FMath::RadiansToDegrees(Pair.Value.GetRotation().AngularDistance(Other->GetRotation()));
				if (Angle > Degrees || FVector::Dist(Pair.Value.GetTranslation(), Other->GetTranslation()) > 0.1)
				{
					++Count;
					Names.Add(*Name);
					MaxDegrees = FMath::Max(MaxDegrees, Angle);
				}
			}
			return Count;
		}

		void Report()
		{
			const double Frames = FMath::Max<int64>(Subsystem->GetFrameCount(), 1);
			T.AddInfo(FString::Printf(TEXT("%d flight frames, %lld node comparisons: %lld listed entries (%.1f per frame; %lld hidden, %lld re-parented, ")
				TEXT("%lld scaled, %lld away from the default pose), %lld restores, %lld mismatches"), Frame, Compared, Listed, double(Listed) / Frames,
				Hidden, Reparented, Scaled, Moved, Restored, Errors));
			T.AddInfo(FString::Printf(TEXT("worst difference: location %.3g (relative), rotation %.3g (quaternion part), scale %.3g (relative); limit %.0e"),
				WorstLocation, WorstRotation, WorstScale, NodeTolerance));
			T.AddInfo(FString::Printf(TEXT("applying the node states: %.4f ms per frame"), 1000.0 * Subsystem->GetNodeSeconds() / Frames));
		}
	};

	FString JoinNames(const TSet<FString>& Names) { return FString::Join(Names.Array(), TEXT(", ")); }
}

// PhysProf-M2 flown through the input device: full throttle, SAS and launch, then pitch, yaw, roll, gear and a second stage press.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartsNodeFlightTest, "KspUe5.Parts.NodeFlight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartsNodeFlightTest::RunTest(const FString& Parameters)
{
	FNodeFlight Flight(*this);
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	if (!Flight.Start(TEXT("node_flight"), Craft))
	{
		return false;
	}
	Flight.Hold(EKeys::Z, 100, 101);
	Flight.Hold(EKeys::T, 100, 101);
	Flight.Hold(EKeys::SpaceBar, 100, 101);
	Flight.Hold(EKeys::W, 300, 360);
	Flight.Hold(EKeys::S, 420, 480);
	Flight.Hold(EKeys::A, 540, 600);
	Flight.Hold(EKeys::Q, 660, 720);
	Flight.Hold(EKeys::G, 750, 751);
	Flight.Hold(EKeys::SpaceBar, 900, 901);

	if (!Flight.RunTo(360))
	{
		return false;
	}
	const TMap<uint64, FTransform> Up = Flight.Pose();
	if (!Flight.RunTo(480))
	{
		return false;
	}
	TSet<FString> Names;
	double Degrees = 0.0;
	const int32 Turned = Flight.Differences(Up, Flight.Pose(), 0.2, nullptr, Names, Degrees);
	AddInfo(FString::Printf(TEXT("pitch up against pitch down: %d nodes differ, up to %.2f degrees, on %s"), Turned, Degrees, *JoinNames(Names)));
	TestTrue(TEXT("steering moves model nodes (gimbals / control surfaces)"), Turned > 0);
	if (!Flight.RunTo(1200))
	{
		return false;
	}
	Flight.Report();
	TestEqual(TEXT("mismatches between components and snapshot"), Flight.Errors, int64(0));
	TestTrue(TEXT("the snapshot listed nodes"), Flight.Listed > 0);
	return true;
}

// The stock Kerbal X: G deploys the legs, the gimbals turn with the pitch key and come back, G stows the legs again.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartsNodeGimbalGearTest, "KspUe5.Parts.NodeGimbalGear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartsNodeGimbalGearTest::RunTest(const FString& Parameters)
{
	FNodeFlight Flight(*this);
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	if (!Flight.Start(TEXT("node_gimbal"), Craft))
	{
		return false;
	}
	// the gear group on the pad (366 frames for the legs, tests/data/wpue10_kerbal_x_model_state.txt gear_frames), then launch and steer
	Flight.Hold(EKeys::G, 30, 31);
	Flight.Hold(EKeys::Z, 430, 431);
	Flight.Hold(EKeys::SpaceBar, 430, 431);
	Flight.Hold(EKeys::W, 480, 520);
	Flight.Hold(EKeys::G, 620, 621);

	if (!Flight.RunTo(30))
	{
		return false;
	}
	const TMap<uint64, FTransform> Stowed = Flight.Pose();
	if (!Flight.RunTo(420))
	{
		return false;
	}
	TSet<FString> LegNames, GimbalNames, BackNames;
	double LegDegrees = 0.0, GimbalDegrees = 0.0, BackDegrees = 0.0;
	const int32 Legs = Flight.Differences(Stowed, Flight.Pose(), 0.5, TEXT("landingLeg"), LegNames, LegDegrees);
	AddInfo(FString::Printf(TEXT("G: %d leg nodes moved, up to %.1f degrees (%s)"), Legs, LegDegrees, *JoinNames(LegNames)));
	TestTrue(TEXT("G moves the legs"), Legs > 0);

	if (!Flight.RunTo(479))
	{
		return false;
	}
	const TMap<uint64, FTransform> Idle = Flight.Pose();
	if (!Flight.RunTo(520))
	{
		return false;
	}
	const int32 Gimbals = Flight.Differences(Idle, Flight.Pose(), 0.5, TEXT("Engine"), GimbalNames, GimbalDegrees);
	AddInfo(FString::Printf(TEXT("pitch key: %d engine nodes turned, up to %.2f degrees (%s)"), Gimbals, GimbalDegrees, *JoinNames(GimbalNames)));
	TestTrue(TEXT("gimbals deflect while steering"), Gimbals > 0);
	if (!Flight.RunTo(600))
	{
		return false;
	}
	const int32 Left = Flight.Differences(Idle, Flight.Pose(), 0.01, TEXT("Engine"), BackNames, BackDegrees);
	TestEqual(TEXT("engine nodes still deflected after the key was released"), Left, 0);

	if (!Flight.RunTo(1020))
	{
		return false;
	}
	TSet<FString> StowNames;
	double StowDegrees = 0.0;
	const int32 NotStowed = Flight.Differences(Stowed, Flight.Pose(), 0.5, TEXT("landingLeg"), StowNames, StowDegrees);
	TestEqual(TEXT("leg nodes not back at the stowed pose after the second G"), NotStowed, 0);
	Flight.Report();
	TestEqual(TEXT("mismatches between components and snapshot"), Flight.Errors, int64(0));
	TestTrue(TEXT("shrouds: hidden and re-parented nodes were listed"), Flight.Hidden > 0 && Flight.Reparented > 0);
	TestTrue(TEXT("nodes left the list and were put back"), Flight.Restored > 0);
	return true;
}

// The cost of the node states on the largest craft of the repository (PhysProf-L2).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartsNodeCostTest, "KspUe5.Parts.NodeCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartsNodeCostTest::RunTest(const FString& Parameters)
{
	FNodeFlight Flight(*this);
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-L2.craft"));
	if (!Flight.Start(TEXT("node_cost"), Craft))
	{
		return false;
	}
	Flight.Hold(EKeys::Z, 100, 101);
	Flight.Hold(EKeys::T, 100, 101);
	Flight.Hold(EKeys::SpaceBar, 100, 101);
	Flight.Hold(EKeys::W, 150, 250);
	// without the comparison: only the shell's own work is timed
	while (Flight.Frame < 400)
	{
		Flight.World.Tick(0.02f);
		++Flight.Frame;
		if (!Flight.Subsystem->GetSim())
		{
			AddError(TEXT("the sim stopped"));
			return false;
		}
	}
	const FKspSim& Sim = *Flight.Subsystem->GetSim();
	int32 Components = 0;
	for (const FKspPartState& Part : Sim.Parts())
	{
		const FKspPartInstance* Instance = Flight.Subsystem->GetPartInstance(Part.Id);
		for (int32 N = 0; Instance && N < Instance->Nodes.Num(); ++N)
		{
			Components += Instance->Nodes[N].IsValid();
		}
	}
	const double Frames = double(Flight.Subsystem->GetFrameCount());
	const double NodeMs = 1000.0 * Flight.Subsystem->GetNodeSeconds() / Frames;
	// the same list applied again: the cost of a frame in which nothing changes
	TMap<uint32, FKspPartInstance> Copy;
	for (const FKspPartState& Part : Sim.Parts())
	{
		if (const FKspPartInstance* Instance = Flight.Subsystem->GetPartInstance(Part.Id))
		{
			Copy.Add(Part.Id, *Instance);
		}
	}
	const double T0 = FPlatformTime::Seconds();
	for (int32 I = 0; I < 1000; ++I)
	{
		KspPartModel::Apply(Copy, Sim.Nodes());
	}
	const double SteadyMs = (FPlatformTime::Seconds() - T0);
	AddInfo(FString::Printf(TEXT("PhysProf-L2: %d parts, %d node components, %d listed nodes; applying the states %.4f ms per frame over %.0f frames ")
		TEXT("(unchanged list: %.4f ms); core %.3f ms per frame"), Sim.Parts().Num(), Components, Sim.Nodes().Num(), NodeMs, Frames, SteadyMs,
		1000.0 * Flight.Subsystem->GetCoreSeconds() / Frames));
	return true;
}

// The application logic alone, on a hand-made pair of parts: a re-parented node rides on the other part, comes back when it leaves the
// list, and goes with the other part when that one's actor is destroyed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartsNodeApplyTest, "KspUe5.Parts.NodeApply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartsNodeApplyTest::RunTest(const FString& Parameters)
{
	FKspTestWorld TestWorld;
	// node 0 under the part, node 1 under node 0; node 1 sits near the pole of a rotator and moves by less than the engine's thresholds
	FKspPartTemplate Template;
	Template.Nodes.SetNum(2);
	Template.Nodes[1].Parent = 0;
	Template.Nodes[1].Local = FTransform(FQuat(FVector::RightVector, UE_DOUBLE_PI / 2.0), FVector(100.0, 0.0, 0.0));
	TMap<uint32, FKspPartInstance> Parts;
	AActor* Actors[2];
	for (uint32 Id = 1; Id <= 2; ++Id)
	{
		AActor* Actor = TestWorld.World->SpawnActor<AActor>();
		Actors[Id - 1] = Actor;
		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldLocation(FVector(1000.0 * Id, 0.0, 0.0));
		FKspPartInstance& Instance = Parts.Add(Id);
		Instance.Template = &Template;
		Instance.Root = Root;
		for (int32 N = 0; N < 2; ++N)
		{
			USceneComponent* Component = NewObject<USceneComponent>(Actor);
			Component->SetupAttachment(N == 0 ? Root : Instance.Nodes[0].Get());
			KspPartModel::SetLocal(*Component, Template.Nodes[N].Local);
			Component->RegisterComponent();
			Instance.Nodes.Add(Component);
		}
	}
	USceneComponent* Node = Parts[1].Nodes[1].Get();
	TestTrue(TEXT("template rotation kept exactly at the pole"), QuatError(Node->GetRelativeTransform().GetRotation(), Template.Nodes[1].Local.GetRotation()) < 1e-12);

	FKspNodeState State;
	State.PartId = 1;
	State.Node = 1;
	State.bHidden = true;
	State.bHasScale = true;
	State.bReparented = true;
	State.ParentPartId = 2;
	State.Local = FTransform(FQuat(FVector::UpVector, 1e-7), FVector(2.0, 3.0, 4.00001), FVector(2.0, 1.0, 1.0));
	KspPartModel::Apply(Parts, MakeArrayView(&State, 1));
	TestTrue(TEXT("rides on the other part"), Node->GetAttachParent() == Parts[2].Root.Get());
	TestTrue(TEXT("hidden"), !Node->GetVisibleFlag());
	TestTrue(TEXT("world position under the other part"), Node->GetComponentLocation().Equals(FVector(2002.0, 3.0, 4.00001), 1e-9));
	TestTrue(TEXT("scale"), Node->GetRelativeScale3D() == FVector(2.0, 1.0, 1.0));
	State.Local.SetTranslation(FVector(2.0, 3.0, 4.00002));
	KspPartModel::Apply(Parts, MakeArrayView(&State, 1));
	TestTrue(TEXT("a move of 1e-5 cm is applied"), Node->GetRelativeLocation() == FVector(2.0, 3.0, 4.00002));

	// quaternions this close to the pole share one rotator: each must still be applied
	for (const double Angle : { 1e-4, 3e-4, 0.0 })
	{
		State.Local.SetRotation(Template.Nodes[1].Local.GetRotation() * FQuat(FVector::UpVector, Angle));
		KspPartModel::Apply(Parts, MakeArrayView(&State, 1));
		TestTrue(TEXT("rotation next to the pole applied"), QuatError(Node->GetRelativeTransform().GetRotation(), State.Local.GetRotation()) < 1e-12);
	}
	KspPartModel::Apply(Parts, TConstArrayView<FKspNodeState>());
	TestTrue(TEXT("back under its rig parent"), Node->GetAttachParent() == Parts[1].Nodes[0].Get());
	TestTrue(TEXT("visible again"), Node->GetVisibleFlag());
	TestTrue(TEXT("back at the template transform"), Node->GetRelativeTransform().Equals(Template.Nodes[1].Local, 1e-9));

	KspPartModel::Apply(Parts, MakeArrayView(&State, 1));
	KspPartModel::Release(Parts[2]);
	Actors[1]->Destroy();
	Parts.Remove(2);
	TestFalse(TEXT("the node went with the part it rode on"), Parts[1].Nodes[1].IsValid());
	TestTrue(TEXT("the rest of the owner stays"), Parts[1].Nodes[0].IsValid());
	KspPartModel::Apply(Parts, TConstArrayView<FKspNodeState>());
	TestTrue(TEXT("nothing left to put back"), Parts[1].Changed.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
