#pragma once

#include "CoreMinimal.h"
#include "KspMapExtras.h"
#include "Engine/EngineBaseTypes.h"
#include "InputCoreTypes.h"
#include "KspEngineSettings.h"
#include "KspPartModel.h"
#include "KspRenderAnchor.h"
#include "KspSim.h"
#include "Subsystems/WorldSubsystem.h"

#include "KspSimSubsystem.generated.h"

class AKspCamera;
class FKspHudAssets;
class FKspInputDevice;
class FKspEvaHost;
class FKspPanelsHost;
class FKspInteriorHost;
class FKspPartWindowHost;
class FKspToolsHost;
class FKspTutorialHost;
class SKspHud;
class UKspEffectsView;
class UKspEvaView;
class SKspMapView;
class UKspPartAssets;
class UKspSpaceObjects;
class UKspPartExtras;
class UKspSceneryView;
class UKspSceneLight;
class UKspSkyView;
class UKspSkyAssets;
class UKspTerrainView;
class UKspScatterView;
class UKspSimSubsystem;

/** The sim's tick: TG_PrePhysics, before cameras and rendering (ue5/DESIGN.md 1.3 "Per-frame sequence"). */
struct FKspSimTickFunction : public FTickFunction
{
	UKspSimSubsystem* Target = nullptr;

	virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override;
	virtual FString DiagnosticMessage() override { return TEXT("FKspSimTickFunction"); }
	virtual FName DiagnosticContext(bool bDetailed) override { return FName(TEXT("KspSim")); }
};

/** A scene the sim subsystem does not place itself (the editor, KspEditorScreen): it takes the frame's input and draws after core. */
struct IKspSceneView
{
	virtual ~IKspSceneView() = default;
	/** Before core's frame, after its input was set. */
	virtual void BeforeFrame(const FKspInputFrame& Input, double Dt) = 0;
	/** After core's frame, instead of the flight's placement. */
	virtual void Place() = 0;
	/** The pointer is over one of the view's widgets: core's input gets the UI hover lock. */
	virtual bool IsPointerOverUi() const = 0;
};

/**
 * Owns the simulation (one per process) and runs core's frame once per rendered frame (WP-UE-07):
 *
 *   input -> kspcore_frame -> snapshot -> events (scene loads) -> render anchor -> placement
 *
 * Placement today: one actor per loaded part with the part's own meshes and textures (UKspPartAssets, WP-UE-10), the sky (UKspSkyView,
 * WP-UE-12), the dominant body's terrain quads (UKspTerrainView, WP-UE-11) and the camera (AKspCamera, WP-UE-09),
 * which takes core's flight camera or, in map view, its map camera. In map view the flight-scale scene is hidden and SKspMapView
 * (WP-UE-15) draws core's orbit lines, patches and nodes over the sky's scaled bodies (cvar ksp.MapCaptions: every caption). Collider
 * proxies are a debug overlay (cvar ksp.DrawColliderProxies) and what a part without a readable model is drawn with.
 *
 * Command line of a game session (UnrealEditor.exe <uproject> <map> -game):
 *   -KspLaunch=<craft file>     start a sandbox game and launch the craft (absolute, or relative to the repository root)
 *   -KspSite=<LaunchPad|Runway> launch site, default LaunchPad
 *   -KspGameRoot=<dir>          game root, default <repository>/decompiled/KSP-dev
 *   -KspScatter=<0..1>          trees, grass and rocks with this density (cvar ksp.Scatter)
 *   -KspReducedModels=<dir>      reduced model data for a game root whose .mu files are stubs (core/tests/data for the mirror)
 *   -KspKeys=<frame>:<key>,...   press a key at a sim frame and release it five frames later, as Slate key events (Unreal key names:
 *                               "-KspKeys=100:Z,100:T,110:SpaceBar" is full throttle, SAS, stage)
 * The flight HUD (SKspHud, WP-UE-14) shows core's view-models of every presented frame; its clicks go back as core's commands and the
 * pointer over it is the input frame's UI hover lock. cvar ksp.Hud 0 hides it. Its art comes from ue5/GameAssets, or from
 * -KspHudAssets=<dir> (a directory without art shows the fallback).
 *
 *   -KspShot=<png file>         take a screenshot at sim frame -KspShotFrame=<n>[;<n>...] (default 300; later while shaders compile),
 *                               then quit; with several frames the files are <name>_<frame>.png
 */
UCLASS()
class KSPSHELL_API UKspSimSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** The run-time configuration: the game copy decompiled/KSP-dev, core/data, ue5/GameAssets when extracted, saves under Saved/ksp/saves. */
	static FKspGameConfig DefaultGameConfig();

	/**
	 * Initialises core (once per process), creates the sim with a new sandbox game and launches the craft. The flight scene starts within
	 * the next frames: core requests the scene load, the shell answers.
	 */
	bool StartSandboxFlight(const FKspGameConfig& Config, const FString& SaveName, const FString& CraftPath, const FString& LaunchSite, FString& OutError);
	// the scene director's part (KspSceneDirector, WP-UE-17)
	/** Initialises core (once per process) and creates the sim, with no game yet; StartSandboxFlight does this itself. */
	bool StartSim(const FKspGameConfig& Config, FString& OutError);
	FKspSim* MutableSim() { return Sim.Get(); }
	/** Takes over a requested scene load when it returns true; unbound, or false: the scene is loaded in the same frame. */
	TFunction<bool(int32 Scene)> SceneLoadHandler;
	/** No core frames (a scene is being built). */
	bool bHold = false;
	/** Releases what the sim's current scene shows; with bAll the HUD and the camera too. */
	void ReleaseSceneViews(bool bAll);
	/** kspcore_scene_loaded; false stops the sim. */
	bool CompleteSceneLoad(int32 Scene);
	/** Destroys the sim and logs the session's frame statistics. */
	void StopSim();

	/**
	 * The space center (WP-UE-46): core's snapshot has no body there, so the shell draws Kerbin's scenery and sky around the camera core
	 * moves (SpaceCenterCamera2, WP-UE-61).
	 */
	void PresentSpaceCenter();
	/** CameraMouseLook.SetMouseLook hides and locks the cursor. */
	void ApplyCursorLock(class APlayerController& InController);

	/** The sim while one runs, else null. */
	const FKspSim* GetSim() const { return Sim.Get(); }
	const FKspRenderAnchor& GetAnchor() const { return Anchor; }
	/** Frames run by the current sim. */
	int64 GetFrameCount() const { return FrameCount; }
	/** Seconds spent in input + kspcore_frame + snapshot copy over those frames. */
	double GetCoreSeconds() const { return CoreSeconds; }
	/** Seconds spent placing on the frames in which the anchor moved. */
	double GetReanchorSeconds() const { return ReanchorSeconds; }
	/** The camera; null before the first frame of a flight scene. */
	const AKspCamera* GetCamera() const { return Camera; }
	/** The flight HUD; null before the first presented frame of a sim. */
	TSharedPtr<SKspHud> GetHud() const { return Hud; }
	/** The art the HUD was built with; a test builds a widget of its own with it. Only while there is a HUD. */
	TSharedRef<FKspHudAssets> GetHudAssetsShared() const { return HudAssets.ToSharedRef(); }
	/** The map view's lines, nodes and gizmo (WP-UE-15); null until the map was shown once. */
	TSharedPtr<SKspMapView> GetMapView() const { return Map; }
	/** The part action window (WP-UE-14b); null without a sim. */
	FKspPartWindowHost* GetPartWindow() const { return PartWindow.Get(); }
	/** The maneuver tool, the inventories, placement and the construction panel (WP-UE-63). */
	FKspToolsHost* GetToolsHost() const { return ToolsHost.Get(); }
	/** A running lesson's window and instructor (WP-UE-57); null without a sim. */
	FKspTutorialHost* GetTutorial() const { return Tutorial.Get(); }
	/** Hatches, crew list and prompts of kerbals outside (WP-UE-32). */
	FKspEvaHost* GetEvaHost() const { return EvaHost.Get(); }
	FKspPanelsHost* GetPanelsHost() const { return PanelsHost.Get(); }
	/** The cockpit view (WP-UE-66). */
	FKspInteriorHost* GetInteriorHost() const { return InteriorHost.Get(); }
	/** Seconds spent updating the map view over the frames that showed it, and those frames. */
	double GetMapSeconds() const { return MapSeconds; }
	int64 GetMapFrames() const { return MapFrames; }
	/** Seconds spent reading and updating the flight HUD. */
	double GetHudSeconds() const { return HudSeconds; }
	/** Lamps, module colours and fairing panels (WP-UE-48); null before the first presented part. */
	const UKspPartExtras* GetPartExtras() const { return PartExtras; }
	/** The actors of the falling pieces (tests). */
	const TMap<uint32, TObjectPtr<AActor>>& GetDebrisActors() const { return DebrisActors; }
	/** The part models built so far; null before the first part is drawn. */
	const UKspPartAssets* GetPartAssets() const { return PartAssets; }
	/** The bodies of asteroids and comets; null before the first part was drawn. */
	const UKspSpaceObjects* GetSpaceObjects() const { return SpaceObjects; }
	/** The component tree of a presented part (the node states of WP-UE-10 are applied to it); null when the part is not presented. */
	const FKspPartInstance* GetPartInstance(uint32 PartId) const { return PartInstances.Find(PartId); }
	/** For the editor's highlight rim (KspPartModel::SetColours). */
	FKspPartInstance* MutablePartInstance(uint32 PartId) { return PartInstances.Find(PartId); }
	/** Seconds spent applying the node states over the sim's frames. */
	double GetNodeSeconds() const { return NodeSeconds; }
	/** The terrain of the dominant body; null before the first quad arrives. */
	const UKspTerrainView* GetTerrain() const { return Terrain; }
	/** The ocean surface of the dominant body (WP-UE-11c), null until a body with one is there. */
	const UKspTerrainView* GetOcean() const { return Ocean; }
	/** Trees, grass and rocks on the terrain (WP-UE-11d, cvar ksp.Scatter); null until a flight has them. */
	const UKspScatterView* GetScatter() const { return Scatter; }
	/** Plumes and sounds (WP-UE-16b); null before the first presented frame. */
	const UKspEffectsView* GetEffects() const { return Effects; }
	const class UKspAirFxView* GetAirFx() const { return AirFx; }
	const class UKspFireworkView* GetFireworks() const { return Fireworks; }
	/** The kerbals outside their ship (WP-UE-32); null until there is one. */
	const UKspEvaView* GetEva() const { return Eva; }
	/** Where a part's rig node is in the world (node INDEX_NONE: the part transform), false when the part is not presented. */
	bool FindPartNode(uint32 PartId, int32 Node, FTransform& OutWorld, bool& bOutShown) const;
	/** The space center; null before the first presented frame. */
	const UKspSceneryView* GetScenery() const { return Scenery; }
	/** The sky; null before the first presented frame. */
	const UKspSkyView* GetSky() const { return Sky; }
	const UKspSceneLight* GetSceneLight() const { return SceneLight; }

	/**
	 * Whether the scene is presented (part actors, terrain, light). Unset: when the process can render. Tests of the presentation set
	 * it to true to build the scene in a headless run.
	 */
	TOptional<bool> PresentOverride;
	/**
	 * Make a component for every rig node, also where nothing draws. Tests of the node states set it: the repository's reduced models
	 * have no meshes. Read when a part is spawned.
	 */
	bool bBuildEveryPartNode = false;
	/** Runs on the effects view when it is made (tests give it stand-ins for the mirror's empty asset files). */
	TFunction<void(UKspEffectsView&)> OnEffectsCreated;
	/** Runs on the view of the kerbals outside when it is made (tests give it another folder). */
	TFunction<void(UKspEvaView&)> OnEvaCreated;

	/** Parity gates and benchmarks: every frame passes exactly this delta to core instead of the world's delta time. */
	TOptional<double> FixedFrameDt;
	/**
	 * Fills the input of the next frame; false = no input is set for that frame. Unbound (the normal case): the input device's frame
	 * with the viewport's size, the cursor and the window's focus. Tests bind it to script the input.
	 */
	TFunction<bool(FKspInputFrame&)> InputSource;
	/** The input device of the running sim (keys and mouse as Slate delivers them); null without a sim. */
	FKspInputDevice* GetInputDevice() const { return InputDevice.Get(); }

	// the settings screens (WP-UE-50)
	/** The settings.cfg the shell owns: beside the saves folder, never in the game's folder. */
	FString GetSettingsFile() const;
	/** The engine's part of the loaded settings at a session's start (FKspEngineSettings::ApplyAll). Needs a sim. */
	void ApplyStartupSettings();
	/** The engine's part of the settings, as last applied. */
	FKspEngineSettings EngineSettings;
	/** Takes the frame's input while it returns true (the binding dialog); core then gets none of its keys, buttons or mouse moves. */
	TFunction<bool(const FKspInputFrame&)> InputCapture;
	/** While core's frames are held (main menu) nobody takes input: this hands one frame of it to InputCapture. */
	void PumpCapturedInput();

	// the editor's part (WP-UE-41)
	/** The view of a scene that is not the flight; null otherwise. The owner clears it before it dies. */
	IKspSceneView* SceneView = nullptr;
	/** Tests: the pointer in viewport pixels, origin top left (a world without a viewport has no cursor). */
	TOptional<FVector2D> PointerOverride;
	/** Parts from the snapshot at Unity world positions (no body, no render anchor): the editor's placement. */
	void PlaceEditorParts();
	UKspPartAssets& EnsurePartAssets();
	bool IsPresenting() const;

	/** One frame of the sequence above. The tick function calls it; public for callers that own the frame loop. */
	void RunFrame(double DtReal);

private:
	bool DefaultInput(FKspInputFrame& Input);
	void Place();
	void DrawColliderProxies();
	void UpdatePartActors();
	void UpdatePartExtras();
	void UpdateDebris();
	AActor* SpawnPartActor(const FKspPartState& Part);
	void DestroyPartActors();
	void UpdateSky();
	void UpdateEffects();
	void UpdateEva();
	void UpdateScenery(bool bHidden);
	void UpdateCamera();
	/** The network's links of the chosen display mode, for the map. */
	void AddNetworkLines(struct FKspMapFrame& Frame) const;
	void UpdateMap();
	void SendBodyOrbitRatios();
	void CycleMapFocus(const FKspInputFrame& Input);
	void RemoveMap();
	void SubmitMapCommand(int32 Kind, int32 I0, int32 I1, double D0);
	bool QueryMapMenu(int32 Kind, int32 Id, double Ut, struct FKspMapActions& Out);
	void UpdateHud();
	/** The interface pictures, made when the first screen asks: a lesson's window can be up before any flight. */
	TSharedPtr<FKspHudAssets> EnsureHudAssets();
	void RemoveHud();
	void SubmitHudCommand(int32 Kind, int32 I0);

	FKspSimTickFunction TickFunction;
	TUniquePtr<FKspSim> Sim;
	TSharedPtr<FKspInputDevice> InputDevice;
	bool bHadFocus = true;
	TSharedPtr<SKspHud> Hud;
	/** The mission dialog's button was pressed. */
	bool bCloseMissionDialog = false;
	TSharedPtr<FKspHudAssets> HudAssets;
	/** The HUD is in the game viewport, with the cursor shown for its buttons. */
	bool bHudInViewport = false;
	TSharedPtr<FKspPartWindowHost> PartWindow;
	TSharedPtr<FKspToolsHost> ToolsHost;
	TSharedPtr<FKspEvaHost> EvaHost;
	TSharedPtr<FKspTutorialHost> Tutorial;
	TSharedPtr<FKspPanelsHost> PanelsHost;
	TSharedPtr<FKspInteriorHost> InteriorHost;
	TSharedPtr<SKspMapView> Map;
	bool bMapInViewport = false;
	FKspMapOverlay MapOverlay;
	double MapSeconds = 0.0;
	double HudSeconds = 0.0;
	int64 MapFrames = 0;
	/** The real delta of the frame being placed (the effects' particle time). */
	double FrameDt = 0.0;
	FKspRenderAnchor Anchor;
	/** Collider proxies per part id (they do not change while a part lives). */
	TMap<uint32, TArray<FKspColliderProxy>> ColliderCache;

	int64 FrameCount = 0;
	double CoreSeconds = 0.0;
	double ReanchorSeconds = 0.0;
	double NodeSeconds = 0.0;
	double StartSeconds = 0.0;

	/** The cursor is hidden because core's mouse look is locked; the controller's setting before that. */
	bool bCursorLocked = false;
	bool bCursorWasShown = false;
	/** The camera mode and view last logged. */
	int32 LoggedCameraMode = -1;
	bool bLoggedMapView = false;

	// the command-line session
	FString ShotFile;
	/** Scripted key presses of the command-line session: sim frame and key. */
	TArray<TPair<int64, FKey>> ScriptedKeys;
	/** -KspShotFrame: one frame, or a list "300;900" with one file per frame (<name>_<frame>.png). */
	TArray<int64> ShotFrames = { 300 };
	int32 NextShot = 0;
	int64 ShotTakenFrame = -1;

	UPROPERTY(Transient)
	TObjectPtr<AKspCamera> Camera;

	UPROPERTY(Transient)
	TObjectPtr<UKspPartAssets> PartAssets;
	/** The bodies of asteroids and comets (WP-UE-61). */
	UPROPERTY(Transient)
	TObjectPtr<UKspSpaceObjects> SpaceObjects;

	UPROPERTY(Transient)
	TObjectPtr<UKspPartExtras> PartExtras;

	/** Part id -> the actor that draws it. */
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<AActor>> PartActors;

	/** Piece serial -> the actor that draws a thrown-off or broken-off piece (WP-UE-62). */
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<AActor>> DebrisActors;

	/** Part id -> the nodes of that actor. */
	TMap<uint32, FKspPartInstance> PartInstances;

	/** Parts whose model draws nothing: shown as their collider proxies. */
	TSet<uint32> PartsWithoutModel;

	/** Plumes and sounds (WP-UE-16b). */
	UPROPERTY(Transient)
	TObjectPtr<UKspEffectsView> Effects;

	UPROPERTY(Transient)
	TObjectPtr<class UKspAirFxView> AirFx;
	UPROPERTY(Transient)
	TObjectPtr<class UKspFireworkView> Fireworks;
	/** Kerbals outside their ship (WP-UE-32). */
	UPROPERTY(Transient)
	TObjectPtr<UKspEvaView> Eva;
	/** The Kerbal Space Center's render meshes (WP-UE-13). */
	UPROPERTY(Transient)
	TObjectPtr<UKspSceneryView> Scenery;

	/** Scaled bodies, skybox, sunlight and atmosphere (WP-UE-12). */
	UPROPERTY(Transient)
	TObjectPtr<UKspSkyView> Sky;

	UPROPERTY(Transient)
	TObjectPtr<UKspSceneLight> SceneLight;

	UPROPERTY(Transient)
	TObjectPtr<UKspTerrainView> Terrain;

	UPROPERTY(Transient)
	TObjectPtr<UKspTerrainView> Ocean;

	UPROPERTY(Transient)
	TObjectPtr<UKspSkyAssets> SurfaceAssets;

	/** The name of a body by its FlightGlobals index, from the extracted scaled bodies; empty when it is not among them. */
	FString SurfaceBodyName(int32 BodyId);
	/** The terrain quads of the frame, with the ground material of their body; vertex colours alone where it was not extracted. */
	void ApplyTerrain();
	/** The ocean quads of the frame, with the water material of their body; nothing is drawn where it was not extracted. */
	void ApplyOcean();
	/** The scatter quads of the frame (WP-UE-11d). */
	void ApplyScatter();
	/** Before a scene is loaded: puts ksp.Scatter into the game's settings, which core reads when a sphere starts, and asks for the space center's ground. */
	void PrepareSurface();
	UPROPERTY(Transient)
	TObjectPtr<UKspScatterView> Scatter;
	int32 GroundMaterialBody = INDEX_NONE;
	bool bGroundHasTextures = false;
	int32 OceanMaterialBody = INDEX_NONE;
	bool bOceanHasMaterial = false;
};
