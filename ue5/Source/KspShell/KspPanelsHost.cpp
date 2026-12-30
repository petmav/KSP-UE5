#include "KspPanelsHost.h"

#include "KspInteriorHost.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "KspEva.h"
#include "KspEvaHost.h"
#include "KspSceneFlow.h"
#include "KspHudAssets.h"
#include "KspPartWindowHost.h"
#include "KspScreenLayers.h"
#include "KspSim.h"

namespace
{
	constexpr int32 LeftButton = 1 << 0;
	constexpr double ClickSeconds = 0.4;
	constexpr int32 LeftShift = 304, RightShift = 303;   // UnityEngine.KeyCode
}

void FKspPanelsHost::HandleInput(const FKspInputFrame& Input, const FKspSim& Sim)
{
	const FKspCameraState& View = Sim.Camera();
	if (!bEditorOpen || !View.bValid || View.bMapValid || !Input.bHasFocus || Input.bUiHoverLock)
	{
		ClickStart = -1.0;
		return;
	}
	const double Now = double(Input.RealTimeSinceStartup);
	if (Input.MouseButtonsDown & LeftButton)
	{
		ClickStart = Now;
	}
	if (ClickStart < 0.0 || !(Input.MouseButtonsUp & LeftButton))
	{
		return;
	}
	const bool bClick = Now - ClickStart <= ClickSeconds;
	ClickStart = -1.0;
	const FVector2D Size(Input.ScreenWidth, Input.ScreenHeight);
	const FVector2D Pixel(Input.MousePosition.X, Size.Y - Input.MousePosition.Y);   // Unity's origin is the lower left corner
	if (bClick)
	{
		PickPart(FKspPartWindowHost::PickPart(Sim, Pixel, Size), Input.KeysHeld.Contains(LeftShift) || Input.KeysHeld.Contains(RightShift));
	}
}

void FKspPanelsHost::Apply(FKspSim& Sim, FKspEvaHost* Eva)
{
	for (const TPair<uint32, bool>& Pick : Picked)
	{
		FKspEditor::Command(Sim, KspEditorCmd::ActionPart, int32(Pick.Key), Pick.Value ? 1 : 0);
	}
	Picked.Reset();
	// a copy: a command may rebuild the widget, and a click in it would add to the list
	const TArray<FClick> Now = MoveTemp(Clicks);
	Clicks.Reset();
	for (const FClick& Click : Now)
	{
		if (Click.Name == "Command")
		{
			Sim.SubmitCommand(Click.A, Click.B, Click.Text == TEXT("1") ? 1 : 0);
		}
		else if (Click.Name == "Overlay")
		{
			FKspMapExtras::Submit(Sim, Click.A, Click.B, Click.Text);
		}
		else if (Click.Name == "Eva" && Eva)
		{
			Eva->Leave(uint32(Click.A), Click.B, FKspEva::AnyHatch);
		}
		else if (Click.Name == "CommMode")
		{
			CommMode = (CommMode + Click.A + KspCommMode::Count) % KspCommMode::Count;
			const TCHAR* Modes[] = { TEXT("#autoLOC_6003083"), TEXT("#autoLOC_6003084"), TEXT("#autoLOC_6003085"), TEXT("#autoLOC_6003086"), TEXT("#autoLOC_6003087") };
			const FString Name = FKspSceneFlow::Localize(Modes[CommMode], nullptr);
			// CommNetUI's screen message, 5 s at the top
			if (Eva)
			{
				Eva->Unsay(CommMessage);
				CommMessage = FKspSceneFlow::Localize(TEXT("#autoLOC_118530"), &Name);
				Eva->Say(CommMessage);
			}
		}
		else if (Click.Name == "Iva")
		{
			FKspPanels::IvaCamera(Sim, Click.Text);
		}
		else if (Click.Name == "KbApp")
		{
			OpenApp = Click.A;
		}
		else if (Click.Name == "ActionGroup")
		{
			FKspEditor::Command(Sim, KspEditorCmd::ActionGroup, Click.A, Click.B);
		}
		else if (Click.Name == "ActionAdd")
		{
			FKspEditor::Command(Sim, KspEditorCmd::ActionAdd, Click.A, Click.B, Click.Text);
		}
		else if (Click.Name == "ActionRemove")
		{
			FKspEditor::Command(Sim, KspEditorCmd::ActionRemove, Click.A, Click.B, Click.Text);
		}
		else if (Click.Name == "ActionReset")
		{
			FKspEditor::Command(Sim, KspEditorCmd::ActionReset, Click.A);
		}
	}
}

void FKspPanelsHost::Read(FKspSim& Sim, FKspFlightPanelsData& Data)
{
	const FKspCameraState& View = Sim.Camera();
	FKspPanels::Time(Sim, Data.Time);
	Data.CommNet = FKspCommNet::State(Sim);
	Data.CommMode = CommMode;
	Data.CommPath.Reset();
	if (Data.CommNet.bHasVessel)
	{
		FKspCommNet::Lines(Sim, true, Data.CommPath);
	}
	FKspPanels::Actions(Sim, Data.Actions);
	bEditorOpen = Data.Actions.bEditorOpen;
	if (bEditorOpen)
	{
		FKspEditor::Actions(Sim, true, Data.Editor);
	}
	Data.bMap = View.bValid && View.bMapValid;
	if (Data.bMap)
	{
		if (FKspPanels::Apps(Sim, Data.Apps))
		{
			// the app that is open stays open while the focus has it (KnowledgeBase.cs)
			if (Data.Apps.ContainsByPredicate([this](const FKspKbApp& App) { return App.Id == OpenApp; }))
			{
				Data.OpenApp = OpenApp;
				FKspPanels::Panel(Sim, OpenApp, Data.Rows);
				if (OpenApp == KspKbApp::PlanetResources && FKspMapExtras::Overlay(Sim, Overlay))
				{
					Data.OverlayResource = Overlay.Resource;
					Data.bOverlay = Overlay.bActive;
					Data.OverlayStyle = Overlay.Style;
					Data.OverlayColor = Overlay.ColorMode;
					Data.OverlayCutoff = Overlay.Cutoff;
				}
			}
		}
		return;   // no portraits and no temperature bars over the map
	}
	if (bEditorOpen)
	{
		return;
	}
	FKspPanels::Portraits(Sim, Data.Portraits);
	const UKspInteriorView* Inside = Interior ? Interior->GetView() : nullptr;
	Data.bInside = Inside && Inside->IsInside();
	for (const FKspPortrait& Portrait : Data.Portraits.Portraits)
	{
		Data.Faces.Add(Inside ? Inside->Portrait(Portrait.Name) : nullptr);
	}
	TArray<FKspEvaCrew> Crew;
	for (const FKspPortrait& Portrait : Data.Portraits.Portraits)
	{
		FKspEva::ReadCrew(Sim, Portrait.PartId, Crew);
		Data.CrewIndex.Add(Crew.IndexOfByPredicate([&Portrait](const FKspEvaCrew& Member) { return Member.Name == Portrait.Name; }));
	}

	FKspTemperatureView Temperature;
	if (!View.bValid || !FKspPanels::Temperature(Sim, Temperature) || !Temperature.bActive)
	{
		return;
	}
	const FIntPoint Size = GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport
		? GEngine->GameViewport->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
	const double Aspect = Size.Y > 0 ? double(Size.X) / Size.Y : 16.0 / 9.0;
	const double Half = FMath::Tan(0.5 * FMath::DegreesToRadians(double(View.VerticalFov)));
	TMap<uint32, FVector> Places;
	for (const FKspPartState& Part : Sim.Parts())
	{
		Places.Add(Part.Id, Part.Position);
	}
	TArray<TPair<double, FKspGaugePlace>> Sorted;
	for (const FKspGauge& Gauge : Temperature.Gauges)
	{
		const FVector* Place = Gauge.bShown ? Places.Find(Gauge.PartId) : nullptr;
		if (!Place)
		{
			continue;
		}
		// the camera looks along +X, Y right, Z up; the field of view is vertical
		const FVector Local = View.Rotation.UnrotateVector(*Place - View.Position);
		if (Local.X <= 0.0)
		{
			continue;
		}
		const FVector2D At(0.5 + 0.5 * Local.Y / (Local.X * Half * Aspect), 0.5 - 0.5 * Local.Z / (Local.X * Half));
		Sorted.Emplace(Local.SizeSquared(), FKspGaugePlace{ Gauge.PartId, At, Gauge.Value, Gauge.Colour });
	}
	Sorted.Sort([](const TPair<double, FKspGaugePlace>& A, const TPair<double, FKspGaugePlace>& B) { return A.Key < B.Key; });
	for (const TPair<double, FKspGaugePlace>& Entry : Sorted)
	{
		Data.Gauges.Add(Entry.Value);
	}
}

void FKspPanelsHost::Update(UWorld* World, FKspSim& Sim, const TSharedPtr<FKspHudAssets>& Assets, FKspEvaHost* Eva)
{
	if (!Assets || Assets.Get() != WidgetAssets)
	{
		RemoveWidget();
		Widget.Reset();
		WidgetAssets = Assets.Get();
		Clicks.Reset();
	}
	if (!Assets || !Sim.Camera().bValid)
	{
		RemoveWidget();
		bEditorOpen = false;
		return;
	}
	if (!Widget)
	{
		// kept for the next Update: a command must not come from inside a widget's own handler
		SAssignNew(Widget, SKspFlightPanels, Assets.ToSharedRef())
			.OnAction_Lambda([this](FName Name, int32 A, int32 B, const FString& Text) { Clicks.Add({ Name, A, B, Text }); });
	}
	Apply(Sim, Eva);
	FKspFlightPanelsData Data;
	Read(Sim, Data);
	Widget->Update(Data);
	if (!bInViewport && World && World->GetFirstPlayerController() && GEngine->GameViewport && World->GetGameViewport() == GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(Widget.ToSharedRef(), KspScreenLayer::Hud);
		bInViewport = true;
	}
}

void FKspPanelsHost::RemoveWidget()
{
	if (bInViewport && Widget && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
	}
	bInViewport = false;
}

void FKspPanelsHost::Close()
{
	RemoveWidget();
	Widget.Reset();
	WidgetAssets = nullptr;
	Clicks.Reset();
	Picked.Reset();
	OpenApp = 0;
	bEditorOpen = false;
}
