#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

#include "KspInteriorView.h"

class FKspSim;
class SWidget;
class UKspPartAssets;
class UWorld;
struct FKspInputFrame;

/**
 * The cockpit view in a running flight (WP-UE-66): has core build the interiors, keeps UKspInteriorView up to date, lays its picture over the
 * flight's (under the HUD) and turns the mouse on a lever or button into core's clicks and drags.
 */
class FKspInteriorHost
{
public:
	~FKspInteriorHost() { Close(); }

	/** The input of the frame core runs next. True: the mouse is on a control of the cockpit, nothing else is to take it. */
	bool HandleInput(const FKspInputFrame& Input, FKspSim& Sim);
	/** After core's frame. */
	void Update(UWorld* World, FKspSim& Sim, UKspPartAssets& Assets, double Dt);
	void Close();

	bool IsInside() const { return View.IsValid() && View->IsInside(); }
	/** Null until the first Update of a flight. */
	UKspInteriorView* GetView() const { return View.Get(); }
	/** The control being held (tests), INDEX_NONE: none. */
	int32 GetHeld() const { return Held; }
	/** The picture's size when there is no viewport (tests). */
	TOptional<FIntPoint> ViewportOverride;

private:
	FIntPoint ViewportSize() const;

	TStrongObjectPtr<UKspInteriorView> View;
	TSharedPtr<SWidget> Widget;
	int32 Held = INDEX_NONE;
	/** Core was asked for the interiors of this flight. */
	bool bAsked = false;
};
