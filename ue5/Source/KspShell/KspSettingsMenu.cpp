#include "KspSettingsMenu.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "KspEngineSettings.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspSceneFlow.h"
#include "KspShell.h"
#include "KspSimSubsystem.h"
#include "RHI.h"
#include "UnrealClient.h"

namespace
{
	/** Screen.resolutions: the display's full screen modes, width by height, once each, and the current size where there are none. */
	TArray<FIntPoint> Resolutions(const FIntPoint& Current)
	{
		TArray<FIntPoint> Out;
		FScreenResolutionArray Modes;
		if (FApp::CanEverRender() && RHIGetAvailableResolutions(Modes, true))
		{
			for (const FScreenResolutionRHI& Mode : Modes)
			{
				Out.AddUnique(FIntPoint(int32(Mode.Width), int32(Mode.Height)));
			}
		}
		if (Out.IsEmpty())
		{
			Out.Add(Current);
		}
		return Out;
	}
}

FKspSettingsMenu::FKspSettingsMenu(UKspSimSubsystem& InSim, TSharedRef<FKspHudAssets> InAssets)
	: Sim(InSim), Assets(InAssets)
{
}

FKspSettingsMenu::~FKspSettingsMenu()
{
	Close();
}

bool FKspSettingsMenu::Open(bool bInMini)
{
	Close();
	if (!Sim.MutableSim())
	{
		return false;
	}
	FKspSettingsParams Params;
	Params.bMini = bInMini;
	Params.SettingsFile = Sim.GetSettingsFile();
	Params.Screen = FIntPoint(1280, 720);
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		Params.Screen = GEngine->GameViewport->Viewport->GetSizeXY();
	}
	Params.Resolutions = Resolutions(Params.Screen);
	Params.bInFlight = bInMini;
	if (!FKspSettings::Open(*Sim.MutableSim(), Params))
	{
		return false;
	}
	View = FKspSettingsView();
	View.bMini = bInMini;
	FKspSettings::Pages(*Sim.MutableSim(), View.Pages);
	// the screen's own labels (the prefab's tags; the pause menu's are MiniSettings.cs:86-94)
	const auto Label = [this](const TCHAR* Name, const TCHAR* Tag) { View.Labels.Add(FName(Name), FKspSceneFlow::Localize(Tag)); };
	Label(TEXT("title"), bInMini ? TEXT("#autoLOC_149458") : TEXT("#autoLOC_900734"));
	Label(TEXT("apply"), bInMini ? TEXT("#autoLOC_149512") : TEXT("#autoLOC_900739"));
	Label(TEXT("accept"), TEXT("#autoLOC_149513"));
	Label(TEXT("close"), TEXT("#autoLOC_149514"));
	Label(TEXT("revert"), TEXT("#autoLOC_900735"));
	Label(TEXT("cancel"), TEXT("#autoLOC_190768"));
	Label(TEXT("reset"), TEXT("#autoLOC_900738"));
	Label(TEXT("reset_title"), TEXT("#autoLOC_900736"));
	Label(TEXT("reset_text"), TEXT("#autoLOC_900737"));
	Label(TEXT("reset_yes"), TEXT("#autoLOC_190328"));
	Label(TEXT("reset_no"), TEXT("#autoLOC_900535"));
	Label(TEXT("yes"), TEXT("#autoLOC_6001205"));
	Label(TEXT("no"), TEXT("#autoLOC_6001206"));
	Label(TEXT("primary"), TEXT("#autoLOC_900752"));
	Label(TEXT("secondary"), TEXT("#autoLOC_900751"));
	Label(TEXT("invert"), TEXT("#autoLOC_900748"));
	Label(TEXT("sensitivity"), TEXT("#autoLOC_900750"));
	Label(TEXT("deadzone"), TEXT("#autoLOC_900749"));
	Label(TEXT("clear"), TEXT("#autoLOC_148500"));
	Label(TEXT("bind_accept"), TEXT("#autoLOC_149513"));
	Label(TEXT("bind_cancel"), TEXT("#autoLOC_190768"));
	Label(TEXT("staging"), TEXT("#autoLOC_472284"));
	Label(TEXT("docktranslate"), TEXT("#autoLOC_472290"));
	Label(TEXT("dockrotate"), TEXT("#autoLOC_472296"));

	Widget = SNew(SKspSettings, Assets).OnAction_Lambda([this](const FKspSettingsAction& Action) { Act(Action); });
	FKspSettings::ShowPage(*Sim.MutableSim(), 0);
	Refresh();
	if (GEngine && GEngine->GameViewport && Sim.GetWorld()->GetGameViewport() == GEngine->GameViewport)
	{
		InViewport = Widget;
		GEngine->GameViewport->AddViewportWidgetContent(InViewport.ToSharedRef(), 30);
	}
	Sim.InputCapture = [this](const FKspInputFrame& Input) { return Capture(Input); };
	return true;
}

void FKspSettingsMenu::Close()
{
	if (!Widget)
	{
		return;
	}
	if (InViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
	}
	InViewport.Reset();
	Widget.Reset();
	View = FKspSettingsView();
	Sim.InputCapture = nullptr;
	if (Sim.MutableSim())
	{
		FKspSettings::Close(*Sim.MutableSim());
	}
}

void FKspSettingsMenu::Refresh()
{
	FKspSim& Core = *Sim.MutableSim();
	FKspSettings::Sections(Core, View.Page, View.Sections);
	FKspSettings::PageRows(Core, View.Page, View.Rows);
	View.Binding = FKspSettings::Binding(Core);
	View.Popup = FKspSettings::Popup(Core, View.PopupText);
	// a rebuild may release the widget's old content while its click is running: the widget keeps itself
	const TSharedRef<SKspSettings> Keep = Widget.ToSharedRef();
	Keep->Update(View);
}

bool FKspSettingsMenu::Capture(const FKspInputFrame& Input)
{
	if (!Widget || !View.Binding.bActive || !Sim.MutableSim())
	{
		return false;
	}
	if (FKspSettings::BindUpdate(*Sim.MutableSim(), Input))
	{
		Refresh();
	}
	return true;
}

void FKspSettingsMenu::Tick()
{
	if (Widget && Sim.MutableSim() && FKspSettings::IsClosed(*Sim.MutableSim()))
	{
		Close();
		if (Closed)
		{
			// the callee may destroy this object
			const TFunction<void()> Told = Closed;
			Told();
		}
	}
}

void FKspSettingsMenu::Cancel()
{
	if (Widget)
	{
		Act({ FName("cancel") });
		Tick();
	}
}

void FKspSettingsMenu::CarryOut()
{
	TArray<FKspSettingsChange> Changes;
	FKspSettings::Changes(*Sim.MutableSim(), Changes);
	bool bVolumes = false;
	for (const FKspSettingsChange& Change : Changes)
	{
		bVolumes |= Change.Name.EndsWith(TEXT("_VOLUME"));
		if (Change.bEngine)
		{
			UE_LOG(LogKspShell, Log, TEXT("settings: %s = %s"), *Change.Name, *Change.Value);
			Sim.EngineSettings.Apply(Change.Name);
		}
	}
	if (bVolumes)
	{
		FKspSettings::ReapplyVolumes(*Sim.MutableSim());
	}
}

void FKspSettingsMenu::Act(const FKspSettingsAction& Action)
{
	if (!Widget || bActing || !Sim.MutableSim())
	{
		return;
	}
	TGuardValue<bool> Guard(bActing, true);
	FKspSim& Core = *Sim.MutableSim();
	const FName Verb = Action.Verb;
	if (Verb == FName("page"))
	{
		if (View.Pages.IsValidIndex(Action.Row) && FKspSettings::ShowPage(Core, Action.Row))
		{
			View.Page = Action.Row;
		}
	}
	else if (Verb == FName("set") || Verb == FName("toggle"))
	{
		FKspSettings::SetValue(Core, Action.Row, Action.Value);
	}
	else if (Verb == FName("press"))
	{
		FKspSettings::Press(Core, Action.Row, int32(Action.Value));
	}
	else if (Verb == FName("invert"))
	{
		FKspSettings::AxisInvert(Core, Action.Row, Action.Variant, Action.Value != 0.0);
	}
	else if (Verb == FName("sens"))
	{
		FKspSettings::AxisSensitivity(Core, Action.Row, Action.Variant, float(Action.Value));
	}
	else if (Verb == FName("dead"))
	{
		FKspSettings::AxisDeadzone(Core, Action.Row, Action.Variant, float(Action.Value));
	}
	else if (Verb == FName("bind"))
	{
		if (FKspSettings::BindBegin(Core, Action.Row, Action.Variant))
		{
			// what was pressed before the dialog opened is not an assignment
			if (FKspInputDevice* Device = Sim.GetInputDevice())
			{
				Device->Forget();
			}
		}
	}
	else if (Verb == FName("bind_mode"))
	{
		FKspSettings::BindMode(Core, Action.Variant);
	}
	else if (Verb == FName("bind_clear"))
	{
		FKspSettings::BindClear(Core);
	}
	else if (Verb == FName("bind_accept"))
	{
		FKspSettings::BindAccept(Core);
	}
	else if (Verb == FName("bind_cancel"))
	{
		FKspSettings::BindCancel(Core);
	}
	else if (Verb == FName("popup"))
	{
		FKspSettings::PopupAnswer(Core, Action.Value != 0.0);
	}
	else if (Verb == FName("apply"))
	{
		if (FKspSettings::Apply(Core))
		{
			CarryOut();
		}
	}
	else if (Verb == FName("accept"))
	{
		if (FKspSettings::Accept(Core))
		{
			CarryOut();
		}
	}
	else if (Verb == FName("revert"))
	{
		FKspSettings::Revert(Core);
	}
	else if (Verb == FName("cancel"))
	{
		FKspSettings::Cancel(Core);
	}
	else if (Verb == FName("reset"))
	{
		View.bResetAsked = true;
	}
	else if (Verb == FName("reset_answer"))
	{
		View.bResetAsked = false;
		if (Action.Value != 0.0 && FKspSettings::Reset(Core))
		{
			CarryOut();
		}
	}
	// accept, cancel and reset close core's screen: the next Tick takes the widget away
	if (!FKspSettings::IsClosed(Core))
	{
		Refresh();
	}
}
