#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"
#include "KspView.h"
#include "Widgets/SLeafWidget.h"
#include "KspCommNet.h"
#include "KspMapExtras.h"

class FKspHudAssets;

/**
 * The icon of a vessel's map node: the sprite of KSP's orbit icon atlas for MapNode.GetIconIndex's vessel cases
 * (KSP/UI/Screens/Mapview/MapNode.cs:786-842). The prefab's index-to-sprite array is not extracted, so the sprite is chosen by its
 * name; the deployed ground part's (index 29) has none among them and shows the unknown icon, as KSP's default does.
 */
KSPUI_API const TCHAR* KspMapVesselSprite(int32 VesselType);

/** A click that becomes one of core's commands: kind, i0, i1, d0. */
DECLARE_DELEGATE_FourParams(FKspMapCommand, int32, int32, int32, double);
/** Asks core what a click offers (WP-UE-71): kind (KspMapMenu), id, ut; false: core has no menu. */
DECLARE_DELEGATE_RetVal_FourParams(bool, FKspMapMenuQuery, int32, int32, double, FKspMapActions&);

/** What the map view draws of one frame: core's view (FKspMapData), the snapshot's vessels and bodies and the map camera. */
struct FKspMapFrame
{
	FKspMapData Data;
	TArray<FKspVesselState> Vessels;
	TArray<FKspBodyState> Bodies;
	int32 ActiveVesselId = 0;
	/** PlanetariumCamera in Unreal units (one scaled unit = 100), relative to the dominant body's centre. */
	FVector CameraPosition = FVector::ZeroVector;
	FQuat CameraRotation = FQuat::Identity;
	double VerticalFov = 60.0;
	/** Show every node's caption (cvar ksp.MapCaptions); otherwise hovered and pinned nodes only, as KSP does. */
	bool bAllCaptions = false;
	/** CommNet's links of the chosen display mode, ends relative to the dominant body's centre (UE centimetres). */
	TArray<FKspCommNetLine> CommLines;
	/** COMMNET_LOWCOLOR_BRIGHTNESSFACTOR: the red of a link without strength. */
	float CommLowBrightness = 0.5f;
	/** The launch site, KSC and waypoint nodes and the contracts' target orbits (WP-UE-71). */
	FKspMapExtrasData Extras;
};

struct FKspMapLine
{
	FName Tag;
	/** Unreal units in scaled space: core's sample / 6000. */
	TArray<FVector> Points;
	/** A patch line as drawn: a spline through Points, SplineSteps pieces each. Empty: Points themselves are drawn. */
	TArray<FVector> Curve;
	static constexpr int32 SplineSteps = 8;
	FLinearColor Color = FLinearColor::White;
	/** A flight plan patch (KSP's dotted line material). */
	bool bDashed = false;
};

struct FKspMapNode
{
	FName Tag;
	FVector Position = FVector::ZeroVector;
	/** Sprite name of ui/flight_hud.json. */
	FString Sprite;
	/** Core's caption, lines separated by '\n'; empty: none. */
	FString Caption;
	FLinearColor Color = FLinearColor::White;
	float PixelSize = 32.0f;
	/** The map's target index this node focuses on a double click, -1: none. */
	int32 TargetIndex = INDEX_NONE;
	/** The maneuver node it is, -1: none. */
	int32 Maneuver = INDEX_NONE;
	/** The snapshot body or vessel this node is the icon of. */
	int32 BodyId = INDEX_NONE;
	int32 VesselId = 0;
	bool bCaptionShown = false;
	/** What a click asks core for (KspMapMenu and its id), -1: nothing. */
	int32 MenuKind = INDEX_NONE;
	int32 MenuId = 0;
	FLinearColor TextColor = FLinearColor::White;
};

/** A line of the menu a click in the map opens. */
struct FKspMapMenuEntry
{
	FString Label;
	/** The command it sends. */
	int32 Command = 0;
	int32 I0 = 0;
	double D0 = 0.0;
	bool bEnabled = true;
};

/** A handle of the maneuver gizmo, in viewport pixels. */
struct FKspMapHandle
{
	FName Name;
	FString Sprite;
	FVector2D Position = FVector2D::ZeroVector;
	/** Screen direction the handle is pulled in. */
	FVector2D Axis = FVector2D(1.0, 0.0);
	/** ManeuverNode.DeltaV component (0 radial, 1 normal, 2 prograde) and its sign. */
	int32 Component = 0;
	double Sign = 1.0;
};

/**
 * The map view (WP-UE-15): orbit lines from core's samples, the conic patches and flight plan, the nodes and their captions, and the
 * maneuver gizmo, drawn in Slate over the scaled-space scene. Every position and caption is core's; the shell projects them with the
 * map camera. Lines are hidden behind the bodies; core decides which orbit lines and icons show and how opaque a line is. A click on
 * the orbit offers a maneuver, one on a body or vessel its menu (focus or switch to it, set or unset it as the target); the target's
 * markers (nodes, intersects, closest approach) are nodes of the map. Everything the player does goes back to core as a command.
 */
class KSPUI_API SKspMapView : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspMapView) {}
		SLATE_EVENT(FKspMapCommand, OnCommand)
		SLATE_EVENT(FKspMapMenuQuery, OnMenu)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	void Update(const FKspMapFrame& InFrame);

	const TArray<FKspMapLine>& Lines() const { return LineList; }
	const TArray<FKspMapNode>& Nodes() const { return NodeList; }
	const TArray<FKspMapHandle>& Handles() const { return HandleList; }
	const FKspMapNode* FindNode(FName NodeTag) const;
	/** The selected maneuver node (its gizmo is shown), -1. */
	int32 SelectedManeuver() const { return Selected; }
	bool IsAddMenuOpen() const;
	/** The open menu's lines from MenuPosition down, each MenuSize large; empty: closed. */
	const TArray<FKspMapMenuEntry>& MenuEntries() const { return Menu; }
	/** The title above the open menu (core's), empty: none. */
	const FString& MenuTitle() const { return MenuHeader; }
	/** Where the captions of the last paint went, by node tag: kept off the icons and off each other. */
	const TMap<FName, FBox2D>& CaptionRects() const { return Captions; }
	bool IsPinned(FName NodeTag) const { return Pinned.Contains(NodeTag); }
	static constexpr double MenuWidth = 230.0;
	static constexpr double MenuRow = 26.0;
	/** The first line of a menu is not above this and its last not within BottomOfMenu of the bottom (the HUD's places). */
	static constexpr double TopOfMenu = 130.0;
	static constexpr double BottomOfMenu = 265.0;
	FVector2D AddMenuPosition() const { return MenuPosition; }
	/** The UT the "Add Maneuver" button adds at. */
	double AddMenuUt() const { return MenuUt; }

	/** The pointer is on the gizmo or the add button (KSP's maneuver gizmo mouse focus: the wheel does not zoom). */
	bool HasMouseFocus() const;
	bool IsDragging() const { return DragHandle.IsSet(); }

	/** World position (scaled Unreal units) to viewport pixels; false behind the camera. */
	bool Project(const FVector& World, const FVector2D& ViewSize, FVector2D& Out) const;

	/** The pointer, in the widget's own pixels. ViewSize: the widget's size. Press returns true when it consumed the click. */
	bool Press(const FVector2D& At, const FVector2D& ViewSize, bool bDoubleClick);
	/** The right button let go over a node: its caption stays (MapNode.cs:525-531). False: no node there. */
	bool Pin(const FVector2D& At, const FVector2D& ViewSize);
	void Move(const FVector2D& At, const FVector2D& ViewSize);
	void Release();

	/** The UT of the point of patch 0 nearest to the pointer within 8 pixels; false when there is none or it is not derivable. */
	bool PickOrbit(const FVector2D& At, const FVector2D& ViewSize, double& OutUt) const;

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	bool Occluded(const FVector& World) const;
	void BuildLines();
	void BuildNodes();
	void BuildTargetMarkers();
	/** The site, waypoint and contract orbit nodes and lines. */
	void BuildExtras();
	/** Core's menu for a node; leaves Menu empty when it offers nothing. */
	void OpenObjectMenu(const FKspMapNode& Node);
	void PlaceMenu(const FVector2D& At, const FVector2D& ViewSize);
	void FillMenu(int32 Kind, int32 Id, double Ut, int32 TargetIndex);
	/** The topmost node under a point, -1. */
	int32 NodeAt(const FVector2D& At, const FVector2D& ViewSize) const;
	/** The menu line under a point, -1. */
	int32 MenuEntryAt(const FVector2D& At) const;
	void BuildGizmo(const FVector2D& ViewSize);
	FVector ToScaled(const FVector& Core) const;
	const FKspBodyState* Body(int32 Id) const;

	TSharedPtr<FKspHudAssets> Assets;
	FKspMapCommand OnCommand;
	FKspMapMenuQuery OnMenu;
	FString MenuHeader;
	mutable TMap<FName, FBox2D> Captions;
	/** Where the right button went down on a node; unset: not on one. */
	TOptional<FVector2D> RightDown;
	FKspMapFrame Frame;
	TArray<FKspMapLine> LineList;
	TArray<FKspMapNode> NodeList;
	TArray<FKspMapHandle> HandleList;
	TSet<FName> Pinned;
	FName Hovered;
	int32 Selected = INDEX_NONE;
	TArray<FKspMapMenuEntry> Menu;
	FVector2D MenuPosition = FVector2D::ZeroVector;
	double MenuUt = 0.0;
	TOptional<FKspMapHandle> DragHandle;
	FVector2D GrabAt = FVector2D::ZeroVector;
	FVector2D Pointer = FVector2D(-1.0e9, -1.0e9);
	mutable FVector2D LastViewSize = FVector2D(1280.0, 720.0);
};
