#pragma once

#include "CoreMinimal.h"

class FKspHudAssets;
class FKspSim;
class SKspPartWindow;
struct FKspColliderProxy;
struct FKspInputFrame;

/**
 * The part action windows of the flight (WP-UE-14b, -14f): a short right click on a part opens its window and closes the others, one beside
 * every part closes them (UIPartActionController.cs:390-560). With the modifier key (GameSettings.MODIFIER_KEY, Alt) the others stay, and a
 * pinned window always does. The windows follow core's lists every frame and close when their part is gone. Core knows which are open:
 * while two or more have a resource in common it can be moved between them. Parts have no physics bodies in the shell, so the pointer's ray
 * is tested against core's collider proxies, which are what KSP's own mouse ray hits.
 */
class KSPSHELL_API FKspPartWindowHost
{
public:
	~FKspPartWindowHost() { Close(); }

	/** The input of the frame core runs next. */
	void HandleInput(const FKspInputFrame& Input, const FKspSim& Sim);
	/** After core's frame: the windows' lists, and the clicks since the last call as commands. Assets: the HUD's, null hides the windows. */
	void Update(UWorld* World, FKspSim& Sim, const FKspHudAssets* Assets);
	/** Every window, pinned or not. */
	void Close();

	/** What a part's window shows under its rows (the inventory grids, WP-UE-63); null or unset: nothing. */
	TFunction<TSharedPtr<SWidget>(uint32)> Extra;

	/** bKeepOthers: as a click with the modifier key held. A window that is open already stays as it is. */
	void Open(uint32 InPartId, const FVector2D& ViewFraction, bool bKeepOthers = false);
	/** The part whose window was opened last of those that are open, 0: none. */
	uint32 GetPartId() const { return Windows.IsEmpty() ? 0 : Windows.Last()->PartId; }
	/** Its window, or the one of a part; null: not open or not drawn yet. */
	TSharedPtr<SKspPartWindow> GetWindow() const { return Windows.IsEmpty() ? nullptr : Windows.Last()->Widget; }
	TSharedPtr<SKspPartWindow> GetWindow(uint32 OfPart) const;
	/** The parts with an open window, in the order they were opened. */
	TArray<uint32> GetOpenParts() const;
	bool IsPointerOver() const;

	/** The nearest loaded part under a pixel (origin top left) of the flight view, 0: none. */
	static uint32 PickPart(const FKspSim& Sim, const FVector2D& Pixel, const FVector2D& ViewSize);
	/** Where a point of the world is in the view, as a fraction from the upper left corner (Aspect: width over height); false behind the camera. */
	static bool Project(const FVector& Point, const FVector& CameraAt, const FQuat& CameraRotation, double VerticalFov, double Aspect, FVector2D& OutFraction);
	/** Distance along the ray (unit direction, collider's own frame) to the proxy, negative: missed. */
	static double RayDistance(const FKspColliderProxy& Proxy, const FVector& Origin, const FVector& Direction);

private:
	/** Fields changed since the last Update: module index, field name and the value asked for. */
	struct FFieldChange
	{
		int32 ModuleIndex = 0;
		FString Name;
		double Value = 0.0;
	};
	struct FOpenWindow
	{
		uint32 PartId = 0;
		FVector2D Fraction = FVector2D::ZeroVector;
		/** It opens to the left of its place. */
		bool bLeft = false;
		TSharedPtr<SKspPartWindow> Widget;
		bool bInViewport = false;
		/** The window has been given its place beside the part. */
		bool bPlaced = false;
		/** Buttons pressed since the last Update: module index and event name. */
		TArray<TPair<int32, FString>> Pressed;
		/** Flow toggles pressed since then: resource name and the state asked for. */
		TArray<TPair<FString, bool>> Flows;
		/** Transfer buttons pressed since then: resource name and KspTransfer::*. */
		TArray<TPair<FString, int32>> Transfers;
		TArray<FFieldChange> Changes;
		/** Colours picked since then: module index and colour; the last one per module. */
		TMap<int32, FLinearColor> Colours;
		bool bCloseRequested = false;
	};

	/** UIPartActionController.Deselect: all but the pinned ones. */
	void Deselect();
	static void RemoveWidget(FOpenWindow& Window);
	void MakeWidget(FOpenWindow& Window, const FKspHudAssets* Assets);

	/** In the order they were opened. Shared: the widgets' handlers hold on to their entry's address. */
	TArray<TSharedPtr<FOpenWindow>> Windows;
	/** Core was told of open windows. */
	bool bTold = false;
	/** Width over height of the view, from the last input frame. */
	double Aspect = 16.0 / 9.0;
	/** The time a right button went down over the scene, negative: none is waiting. */
	double ClickStart = -1.0;
};
