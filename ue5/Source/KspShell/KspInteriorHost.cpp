#include "KspInteriorHost.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "KspScreenLayers.h"
#include "KspSim.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/Images/SImage.h"

FIntPoint FKspInteriorHost::ViewportSize() const
{
	if (ViewportOverride.IsSet())
	{
		return ViewportOverride.GetValue();
	}
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		return GEngine->GameViewport->Viewport->GetSizeXY();
	}
	return FIntPoint(1280, 720);
}

bool FKspInteriorHost::HandleInput(const FKspInputFrame& Input, FKspSim& Sim)
{
	if (!IsInside())
	{
		Held = INDEX_NONE;
		return false;
	}
	const bool bDown = (Input.MouseButtonsDown & 1u) != 0, bUp = (Input.MouseButtonsUp & 1u) != 0, bHeld = (Input.MouseButtonsHeld & 1u) != 0;
	if (Held == INDEX_NONE && bDown && !Input.bUiHoverLock)
	{
		// Unity's screen origin is the bottom left
		Held = View->ButtonAt(FVector2D(Input.MousePosition.X, Input.ScreenHeight - Input.MousePosition.Y), FIntPoint(Input.ScreenWidth, Input.ScreenHeight));
		if (Held != INDEX_NONE)
		{
			FKspInterior::Button(Sim, Held, KspIvaButton::Down);
		}
	}
	if (Held == INDEX_NONE)
	{
		return false;
	}
	if (bHeld && (Input.AxisMouseX != 0.0f || Input.AxisMouseY != 0.0f))
	{
		FKspInterior::Button(Sim, Held, KspIvaButton::Drag, Input.AxisMouseX, Input.AxisMouseY);
	}
	if (bUp || !bHeld && !bDown)
	{
		FKspInterior::Button(Sim, Held, KspIvaButton::Up);
		Held = INDEX_NONE;
	}
	return true;
}

void FKspInteriorHost::Update(UWorld* World, FKspSim& Sim, UKspPartAssets& Assets, double Dt)
{
	FKspInteriorState State;
	if (!FKspInterior::State(Sim, State))
	{
		// no flight: the next one is asked for anew
		Close();
		return;
	}
	if (!bAsked)
	{
		// Vessel.SpawnCrew: KSP has the interiors and their kerbals from the start of a flight (the portraits are their pictures)
		bAsked = true;
		FKspInterior::Open(Sim);
	}
	if (!View.IsValid())
	{
		View.Reset(NewObject<UKspInteriorView>());
		FString Folder = FPaths::ProjectDir() / TEXT("GameAssets/iva");
		FParse::Value(FCommandLine::Get(), TEXT("KspIvaKerbals="), Folder);
		View->KerbalFolder = FPaths::ConvertRelativePathToFull(Folder);
	}
	View->Tick(Sim, Assets, World, Dt, Sim.FrameState().bPaused, ViewportSize(), FApp::CanEverRender());
	const bool bShow = View->Overlay() != nullptr && GEngine && GEngine->GameViewport;
	if (bShow && !Widget)
	{
		const TWeakObjectPtr<UKspInteriorView> Weak = View.Get();
		Widget = SNew(SImage).Visibility(EVisibility::HitTestInvisible).Image_Lambda([Weak]() -> const FSlateBrush*
		{
			return Weak.IsValid() ? Weak->Overlay() : nullptr;
		});
		// over the flight and under the HUD
		GEngine->GameViewport->AddViewportWidgetContent(Widget.ToSharedRef(), KspScreenLayer::Interior);
	}
	else if (!bShow && Widget)
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
		}
		Widget.Reset();
	}
}

void FKspInteriorHost::Close()
{
	if (Widget && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
	}
	Widget.Reset();
	if (View.IsValid())
	{
		View->Release();
		View.Reset();
	}
	Held = INDEX_NONE;
	bAsked = false;
}
