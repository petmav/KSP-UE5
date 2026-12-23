// Automation tests of the debug window (WP-UE-58): key routing, history, output list and row buttons as plain objects, then the window in a
// headless world on the repository's GameData mirror. Run:
//   Scripts\test.ps1 -Filter KspUe5.Debug
#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "KspDebug.h"
#include "KspDebugModel.h"
#include "KspDebugSubsystem.h"
#include "KspDebugWindow.h"
#include "KspInputDevice.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspDebugKeysTest, "KspUe5.Debug.Keys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspDebugKeysTest::RunTest(const FString&)
{
	FKspInputDevice Device;
	bool bTyping = false;
	Device.KeyboardCaptured = [&bTyping] { return bTyping; };
	auto Take = [&Device](FKspInputFrame& Out)
	{
		Device.TakeFrame(Out, FIntPoint(1280, 720), FVector2D::ZeroVector, true, false, 0.0f);
	};
	FKspInputFrame Frame;

	// F12 alone is a key like any other, Alt+F12 is the window's
	TestFalse(TEXT("F12 passes"), Device.KeyDown(EKeys::F12));
	Device.KeyUp(EKeys::F12);
	TestEqual(TEXT("no toggle"), Device.TakeDebugToggles(), 0);
	Take(Frame);
	TestTrue(TEXT("F12 reaches core"), Frame.KeysDown.Contains(293));
	Device.KeyDown(EKeys::LeftAlt);
	TestTrue(TEXT("Alt+F12 is taken"), Device.KeyDown(EKeys::F12));
	Device.KeyUp(EKeys::F12);
	Device.KeyUp(EKeys::LeftAlt);
	TestEqual(TEXT("one toggle"), Device.TakeDebugToggles(), 1);
	TestEqual(TEXT("read once"), Device.TakeDebugToggles(), 0);
	Take(Frame);
	TestTrue(TEXT("Alt reaches core, F12 does not"), Frame.KeysDown.Contains(308) && !Frame.KeysDown.Contains(293));

	// a key held when the text field takes the keyboard is released, and nothing typed reaches core
	Device.KeyDown(EKeys::W);
	Take(Frame);
	TestTrue(TEXT("W held"), Frame.KeysHeld.Contains(119));
	bTyping = true;
	Take(Frame);
	TestTrue(TEXT("W released"), Frame.KeysUp.Contains(119) && !Frame.KeysHeld.Contains(119));
	for (const FKey& Key : { EKeys::S, EKeys::SpaceBar, EKeys::Z, EKeys::Up, EKeys::Enter, EKeys::F9, EKeys::LeftShift })
	{
		TestFalse(TEXT("Slate keeps the key"), Device.KeyDown(Key));
		Take(Frame);
		TestTrue(*(Key.ToString() + TEXT(" does not reach core")), Frame.KeysDown.IsEmpty() && Frame.KeysHeld.IsEmpty());
		Device.KeyUp(Key);
	}
	Device.KeyDown(EKeys::LeftMouseButton);
	Take(Frame);
	TestTrue(TEXT("the mouse is not the keyboard"), Frame.KeysDown.Contains(323));
	Device.KeyUp(EKeys::LeftMouseButton);
	TestTrue(TEXT("Escape is taken"), Device.KeyDown(EKeys::Escape));
	TestEqual(TEXT("one escape"), Device.TakeDebugEscapes(), 1);
	Device.KeyDown(EKeys::RightAlt);
	TestTrue(TEXT("Alt+F12 while typing"), Device.KeyDown(EKeys::F12));
	TestEqual(TEXT("toggle while typing"), Device.TakeDebugToggles(), 1);
	Device.KeyUp(EKeys::RightAlt);

	bTyping = false;
	TestFalse(TEXT("Escape passes without the field"), Device.KeyDown(EKeys::Escape));
	Take(Frame);
	TestTrue(TEXT("and reaches core"), Frame.KeysDown.Contains(27));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspDebugModelTest, "KspUe5.Debug.Model",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspDebugModelTest::RunTest(const FString&)
{
	FKspConsoleHistory History;
	FString Line = TEXT("half");
	TestFalse(TEXT("nothing older"), History.Older(Line));
	TestFalse(TEXT("nothing newer"), History.Newer(Line));
	History.Add(TEXT("/help"));
	History.Add(TEXT("/funds 5"));
	History.Add(TEXT("/funds 5"));
	History.Add(FString());
	TestEqual(TEXT("repeats and empty lines are not kept"), History.Num(), 2);
	History.Older(Line);
	TestEqual(TEXT("newest"), Line, FString(TEXT("/funds 5")));
	History.Older(Line);
	TestEqual(TEXT("oldest"), Line, FString(TEXT("/help")));
	TestFalse(TEXT("stops at the oldest"), History.Older(Line));
	History.Newer(Line);
	History.Newer(Line);
	TestEqual(TEXT("back to the typed text"), Line, FString(TEXT("half")));
	TestFalse(TEXT("stops at the typed text"), History.Newer(Line));

	FKspConsoleLog Log;
	Log.Input(TEXT("/x"));
	Log.Reply({ KspConsoleStatus::Unknown, FString() });
	Log.Reply({ KspConsoleStatus::Ok, TEXT("a\nb\n") });
	TestEqual(TEXT("echo, the word for the status, two lines"), Log.GetLines().Num(), 4);
	TestEqual(TEXT("echo"), Log.GetLines()[0].Text, FString(TEXT("> /x")));
	TestEqual(TEXT("unknown"), Log.GetLines()[1].Text, FString(TEXT("unknown command")));
	for (int32 I = 0; I < FKspConsoleLog::Capacity; ++I)
	{
		Log.Input(TEXT("more"));
	}
	const uint32 Serial = Log.GetSerial();
	Log.Input(TEXT("last"));
	TestEqual(TEXT("capped"), Log.GetLines().Num(), FKspConsoleLog::Capacity);
	TestTrue(TEXT("the serial moves when full"), Log.GetSerial() != Serial);

	FKspDebugContract Contract;
	Contract.Index = 3;
	Contract.State = 1;
	Contract.bCanDecline = true;
	TArray<FKspDebugAction> Actions = KspDebugModel::ContractActions(Contract);
	TestTrue(TEXT("offered: accept, decline"), Actions.Num() == 2 && Actions[0].Command == TEXT("/contract accept 3") &&
		Actions[1].Command == TEXT("/contract decline 3"));
	Contract.State = 5;
	Contract.bCanCancel = false;
	Actions = KspDebugModel::ContractActions(Contract);
	TestTrue(TEXT("active, not cancellable: complete"), Actions.Num() == 1 && Actions[0].Command == TEXT("/contract complete 3"));
	Contract.bFinished = true;
	Actions = KspDebugModel::ContractActions(Contract);
	TestTrue(TEXT("finished: remove"), Actions.Num() == 1 && Actions[0].Command == TEXT("/contract remove 3"));
	FKspDebugKerbal Kerbal;
	Kerbal.Name = TEXT("Jebediah Kerman");
	TestEqual(TEXT("available: remove only"), KspDebugModel::KerbalActions(Kerbal).Num(), 1);
	Kerbal.Status = 2;
	TestEqual(TEXT("dead: respawn first"), KspDebugModel::KerbalActions(Kerbal)[0].Command, FString(TEXT("/kerbal respawn Jebediah Kerman")));

	double Number = 7.0;
	TestTrue(TEXT("a number"), KspDebugModel::ParseNumber(TEXT(" 2.5e3 "), Number) && Number == 2500.0);
	TestFalse(TEXT("not a number"), KspDebugModel::ParseNumber(TEXT("2x"), Number) || KspDebugModel::ParseNumber(FString(), Number));
	return true;
}

// The window over a running sim: console lines, a switch, the kerbal page, and the pages outside flight. No viewport: no key focus and no
// picture, which the first start of Unreal shows.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspDebugWindowTest, "KspUe5.Debug.Window",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FKspDebugWindowTest::RunTest(const FString&)
{
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("debugwindow"));
	IFileManager::Get().DeleteDirectory(*Config.SavesDir, false, true);
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	FKspTestWorld World;
	UKspSimSubsystem* Sim = World.World->GetSubsystem<UKspSimSubsystem>();
	UKspDebugSubsystem* Debug = World.World->GetSubsystem<UKspDebugSubsystem>();
	if (!TestNotNull(TEXT("sim subsystem"), Sim) || !TestNotNull(TEXT("debug subsystem"), Debug))
	{
		return false;
	}
	Debug->Open();
	TestFalse(TEXT("no sim: nothing opens"), Debug->IsOpen());
	FString Error;
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	if (!Sim->StartSandboxFlight(Config, TEXT("debug"), Craft, TEXT("LaunchPad"), Error))
	{
		AddError(Error);
		return false;
	}
	Sim->FixedFrameDt = 0.02;
	auto Tick = [&World](int32 Frames) { for (int32 I = 0; I < Frames; ++I) { World.Tick(0.02f); } };
	Tick(10);

	// Alt+F12 as the device sees it
	Sim->GetInputDevice()->KeyDown(EKeys::LeftAlt);
	Sim->GetInputDevice()->KeyDown(EKeys::F12);
	Sim->GetInputDevice()->KeyUp(EKeys::F12);
	Sim->GetInputDevice()->KeyUp(EKeys::LeftAlt);
	Tick(1);
	TestTrue(TEXT("Alt+F12 opens"), Debug->IsOpen());
	const TSharedPtr<SKspDebugWindow> Window = Debug->GetWindow();
	if (!Window)
	{
		AddError(TEXT("no window"));
		return false;
	}
	Window->SetInputText(TEXT("/help"));
	Window->Submit();
	TestTrue(TEXT("help answers"), Debug->GetLog().GetLines().Num() > 1 && Debug->GetLog().GetLines().Last().Status == KspConsoleStatus::Ok);
	TestTrue(TEXT("the input line is empty after Enter"), Window->GetInputText().IsEmpty());
	Window->Walk(true);
	TestEqual(TEXT("arrow up"), Window->GetInputText(), FString(TEXT("/help")));
	Window->SetInputText(TEXT("/nothing"));
	Window->Submit();
	TestEqual(TEXT("unknown command"), Debug->GetLog().GetLines().Last().Status, int32(KspConsoleStatus::Unknown));

	Window->ShowPage(EKspDebugPage::Cheats);
	TestTrue(TEXT("the switch is there"), Window->Press("cheat_infinitepropellant"));
	TestTrue(TEXT("infinite propellant on"), (FKspDebug::Cheats(*Sim->MutableSim()) & (1u << 3)) != 0);
	TestTrue(TEXT("pressing again"), Window->Press("cheat_infinitepropellant"));
	TestTrue(TEXT("off"), FKspDebug::Cheats(*Sim->MutableSim()) == 0u);

	Window->ShowPage(EKspDebugPage::Kerbals);
	TestTrue(TEXT("kerbal rows with a button"), FKspDebug::Kerbals(*Sim->MutableSim()).Num() > 0 && Window->Press("tab_kerbals"));
	Window->ShowPage(EKspDebugPage::Contracts);
	const FKspConsoleReply Contracts = FKspDebug::Execute(*Sim->MutableSim(), TEXT("/contracts"));
	TestEqual(TEXT("sandbox has no contract system"), Contracts.Status, int32(KspConsoleStatus::Unavailable));
	Window->ShowPage(EKspDebugPage::Physics);
	TestTrue(TEXT("physics globals in flight"), FKspDebug::Values(*Sim->MutableSim()).ContainsByPredicate(
		[](const FKspDebugValue& V) { return V.Group == TEXT("physics"); }));

	TestTrue(TEXT("X closes"), Window->Press("close"));
	TestFalse(TEXT("closed"), Debug->IsOpen());
	Debug->Toggle();
	TestTrue(TEXT("opens again with its history"), Debug->IsOpen() && Debug->GetLog().GetLines().Num() > 2);
	Sim->StopSim();
	Tick(1);
	TestFalse(TEXT("closes with the sim"), Debug->IsOpen());
	return true;
}

#endif
