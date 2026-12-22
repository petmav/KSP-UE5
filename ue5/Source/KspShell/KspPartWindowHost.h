#pragma once

#include "CoreMinimal.h"

class FKspHudAssets;
class FKspSim;
class SKspPartWindow;
struct FKspColliderProxy;
struct FKspInputFrame;

/**
 * The part action window of the flight (WP-UE-14b): a short right click on a part opens its window, one beside every part closes it
 * (UIPartActionController.cs:390-430; one window at a time, KSP's modifier for several is not there). The window follows core's list
 * every frame and closes when its part is gone. Parts have no physics bodies in the shell, so the pointer's ray is tested against
 * core's collider proxies, which are what KSP's own mouse ray hits.
 */
class KSPSHELL_API FKspPartWindowHost
{
public:
	~FKspPartWindowHost() { Close(); }

	/** The input of the frame core runs next. */
	void HandleInput(const FKspInputFrame& Input, const FKspSim& Sim);
	/** After core's frame: the window's list, and the clicks since the last call as commands. Assets: the HUD's, null hides the window. */
	void Update(UWorld* World, FKspSim& Sim, const FKspHudAssets* Assets);
	void Close();

	void Open(uint32 InPartId, const FVector2D& ViewFraction);
	/** The part whose window is open, 0: none. */
	uint32 GetPartId() const { return PartId; }
	TSharedPtr<SKspPartWindow> GetWindow() const { return Window; }
	bool IsPointerOver() const;

	/** The nearest loaded part under a pixel (origin top left) of the flight view, 0: none. */
	static uint32 PickPart(const FKspSim& Sim, const FVector2D& Pixel, const FVector2D& ViewSize);
	/** Distance along the ray (unit direction, collider's own frame) to the proxy, negative: missed. */
	static double RayDistance(const FKspColliderProxy& Proxy, const FVector& Origin, const FVector& Direction);

private:
	void RemoveWidget();

	uint32 PartId = 0;
	FVector2D Fraction = FVector2D::ZeroVector;
	TSharedPtr<SKspPartWindow> Window;
	bool bInViewport = false;
	/** Buttons pressed since the last Update: module index and event name. */
	TArray<TPair<int32, FString>> Pressed;
	/** Flow toggles pressed since then: resource name and the state asked for. */
	TArray<TPair<FString, bool>> Flows;
	/** Fields changed since then: module index, field name and the value asked for. */
	struct FFieldChange
	{
		int32 ModuleIndex = 0;
		FString Name;
		double Value = 0.0;
	};
	TArray<FFieldChange> Changes;
	bool bCloseRequested = false;
	/** The time a right button went down over the scene, negative: none is waiting. */
	double ClickStart = -1.0;
};
