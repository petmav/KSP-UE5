#pragma once

#include "CoreMinimal.h"
#include "KspEditor.h"
#include "KspSim.h"
#include "KspEditorHall.h"
#include "KspEditorIcons.h"
#include "KspEditorScene.h"
#include "KspEditorUi.h"
#include "KspSimSubsystem.h"

class AKspCamera;
class SKspPartWindow;

/**
 * The editor scene of the shell (WP-UE-41): VAB or SPH on screen over core's editor (kspcore_editor.h). Per frame, before core's frame:
 * the camera (which every ray core casts comes from) and the text focus; after it: the parts, the hall and markers, the widgets.
 * Created by the scene director before kspcore_scene_loaded(EDITOR), destroyed when the next scene releases the views.
 */
class KSPSHELL_API FKspEditorScreen : public IKspSceneView
{
public:
	explicit FKspEditorScreen(UKspSimSubsystem& InSim);
	virtual ~FKspEditorScreen() override;

	// IKspSceneView
	virtual void BeforeFrame(const FKspInputFrame& Input, double Dt) override;
	virtual void Place() override;
	virtual bool IsPointerOverUi() const override;

	const FKspEditorView& View() const { return Data.View; }
	const FKspEditorUiData& UiData() const { return Data; }
	const FKspEditorDialog& Dialog() const { return Shown; }
	TSharedPtr<SKspEditorUi> Widget() const { return Ui; }
	/** The view shown: core's VABCamera / SPHCamera, or the view a test holds. */
	const FKspSceneCamera& Camera() const { return Shot; }
	/** Tests and screenshots: holds the view at this pose (UE axes and centimetres) in place of core's camera; false gives it back. */
	void HoldView(const FVector& Location, const FQuat& Rotation);
	void ReleaseView() { Held.Reset(); }
	const FKspEditorScene& Scene() const { return Hall; }
	/** The game's VAB or SPH interior; not built without the extraction. */
	const FKspEditorHall& Interior() const { return Inside; }
	const FKspEditorIcons& Icons() const { return PartIcons; }
	TSharedPtr<SKspPartWindow> PartWindow() const { return Window; }
	uint32 PartWindowId() const { return WindowPart; }

	/** One action of the widgets (the widgets call it; names in KspEditorUi.h). */
	void Act(FName Name, int32 A, int32 B, const FString& Text);

private:
	void Refresh();
	/** The level of the facility's building in a career; -1 (the highest) where buildings have no levels. */
	int32 BuildingLevel(int32 Facility) const;
	void EnterHall(UWorld* World);
	void RefreshList(bool bForce);
	void Ask(const FString& Title, const FString& Message, const TArray<TPair<FName, FString>>& Buttons);
	void CloseDialog() { Shown = FKspEditorDialog(); Pending = NAME_None; }
	/** What core refused, with its reason. */
	void Refused(const TCHAR* Title);
	void OpenBrowser(int32 Facility);
	void TryLaunch();
	void ShowCheck();
	void Load(const FString& Path, bool bMerge);
	void HandlePartWindow(const FKspInputFrame& Input);
	void UpdateWindow();
	/** The part window goes beside its part. */
	void PlaceWindow(const FKspSim& Core);
	/** Opens or closes the action group panel (core's screen with it). */
	void ShowActions(bool bOpen);
	void ShowWidgets();

	UKspSimSubsystem& Sim;
	FKspSceneCamera Shot;
	TOptional<FTransform> Held;
	FKspEditorScene Hall;
	FKspEditorHall Inside;
	/** ue5/GameAssets (-KspHallAssets=). */
	FString HallAssets;
	/** The facility the hall and camera are set up for. */
	int32 BuiltFacility = 0;
	FKspEditorIcons PartIcons;
	FKspEditorUiData Data;
	FKspEditorUiState State;
	FKspEditorDialog Shown;
	TSharedPtr<SKspEditorUi> Ui;
	TSharedPtr<SKspPartWindow> Window;
	/** The tools host's drop catcher under the window and its carried part over it (WP-UE-63). */
	TSharedPtr<class SBox> CatcherBox, CursorBox;
	/** The inventory tools: the part window's grids and the carried part, in the editor's layers. */
	void UpdateTools(const TSharedPtr<class FKspHudAssets>& Assets);
	TSharedPtr<class FKspHudAssets> ToolAssets;
	TSharedPtr<class SWidget> InViewport;
	TWeakObjectPtr<AKspCamera> CameraActor;
	bool bBuilt = false, bTextFocus = false, bListDirty = true;
	FString ListKey;
	uint32 WindowPart = 0;
	int32 HighlightConcern = -1;
	/** A right button went down over the scene: where and when. */
	double RightDown = -1.0;
	FVector2D RightAt = FVector2D::ZeroVector;
	FVector2D WindowAt = FVector2D::ZeroVector;
	/** What the open dialog confirms: New, Exit, Load. */
	FName Pending;
	FString PendingPath;
	bool bPendingMerge = false;
	bool bCheckShown = false;
	/** A part window was just opened: it has no place yet. */
	bool bPlaceWindow = false;
	/** The subassembly list is read again (the tab opens, one was saved or deleted). */
	bool bSubsDirty = true;
	/** The subassembly a dialog asks about. */
	int32 PendingSub = -1;
	int32 BrowserFacility = 1;
};
