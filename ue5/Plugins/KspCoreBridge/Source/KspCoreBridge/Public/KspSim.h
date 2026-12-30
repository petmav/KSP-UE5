#pragma once

#include "CoreMinimal.h"

struct kspcore_sim;
struct FKspAirFx;
struct FKspCrewTransfer;
struct FKspFxFrame;
struct FKspHudData;
struct FKspMapData;
struct FKspPartResourceRow;
struct FKspPartWindowItem;

/**
 * Unit and axis conversion between core and Unreal (ue5/DESIGN.md 1.3, the one place it lives).
 *
 * Core uses Unity's axes: left-handed, Y up, metres. Unreal is left-handed, Z up, centimetres.
 *   UE (X, Y, Z) = Unity (Z, X, Y) x 100
 * The axis map is a cyclic permutation (determinant +1), so a rotation keeps its sense and a quaternion converts by permuting its
 * vector part. "Unity" values travel in FVector / FQuat as plain (x, y, z[, w]) containers.
 */
struct KSPCOREBRIDGE_API FKspAxis
{
	static constexpr double CmPerMetre = 100.0;

	/** Unity metres -> UE centimetres. */
	static FVector PositionToUe(const FVector& Unity);
	/** UE centimetres -> Unity metres. */
	static FVector PositionToUnity(const FVector& Ue);
	/** Axis map without the unit scale (directions, half extents, angular quantities). */
	static FVector DirectionToUe(const FVector& Unity);
	static FVector DirectionToUnity(const FVector& Ue);
	static FQuat RotationToUe(const FQuat& Unity);
	static FQuat RotationToUnity(const FQuat& Ue);
};

/** GameScenes numbers of core's HighLogic.LoadedScene. */
namespace KspScene
{
	inline constexpr int32 MainMenu = 2;
	inline constexpr int32 SpaceCenter = 5;
	inline constexpr int32 Editor = 6;
	inline constexpr int32 Flight = 7;
	inline constexpr int32 TrackStation = 8;
}

/** Snapshot event kinds (kspcore_frame.h KSPCORE_EVENT_*). */
namespace KspEvent
{
	inline constexpr int32 SceneLoadRequested = 1;
	inline constexpr int32 VesselCreated = 2;
	inline constexpr int32 VesselDestroyed = 3;
	inline constexpr int32 VesselSwitched = 4;
	inline constexpr int32 PartDied = 5;
	inline constexpr int32 PartExploded = 6;
	inline constexpr int32 StructureChanged = 7;
	inline constexpr int32 FrameChange = 8;
	inline constexpr int32 FloatingOriginRebase = 9;
	inline constexpr int32 ScreenMessage = 10;
	inline constexpr int32 SoundCue = 11;
	inline constexpr int32 SceneLoaded = 12;
}

/** Vessel flag bits (KSPCORE_VESSEL_*). */
namespace KspVesselFlag
{
	inline constexpr uint32 Loaded = 1;
	inline constexpr uint32 Packed = 2;
	inline constexpr uint32 Active = 4;
	inline constexpr uint32 Landed = 8;
	inline constexpr uint32 Splashed = 16;
}

/** Body flag bits (KSPCORE_BODY_*). */
namespace KspBodyFlag
{
	inline constexpr uint32 PqsActive = 1;
	inline constexpr uint32 ScaledVisible = 2;
	inline constexpr uint32 Dominant = 4;
}

/** Process initialisation of core (kspcore_game_config). Paths are absolute. */
struct FKspGameConfig
{
	/** The folder holding GameData/ (decompiled/KSP-dev at run time, the repository's mirror in gates). */
	FString GameRoot;
	/** core/data of the repository (terrain maps, scenery colliders, engine thrust transforms). */
	FString DataDir;
	/** ue5/GameAssets; empty when there is none. */
	FString ExtractionRoot;
	/** A save is <SavesDir>/<save name>/<file>.sfs. */
	FString SavesDir;
	/** Reduced model data for a game root whose .mu files are stubs (the mirror); empty for a real game root. */
	FString ReducedModelDir;
	int32 PqsHeightThreads = 0;
	int32 PhysicsThreads = 0;
	/** kspcore_game_config.guid_seed: 0 (the game) = ids unique over play sessions; tests set a seed to repeat a run. */
	uint32 GuidSeed = 0;

	bool operator==(const FKspGameConfig& Other) const = default;
};

/** The process-wide part of core: one initialisation and one game database per process. */
class KSPCOREBRIDGE_API FKspGame
{
public:
	/** kspcore_game_init + kspcore_game_load_database. True at once when core is already initialised with an equal configuration. */
	static bool Init(const FKspGameConfig& Config, FString& OutError);
	/** kspcore_game_shutdown. False (nothing done) while a FKspSim exists. */
	static bool Shutdown();
	static bool IsInitialised();
	static const FKspGameConfig& GetConfig();
	/** Parts of the game database; their model ids are 1 .. PartCount. */
	static int32 PartCount();
	/** The AvailablePart name of a snapshot part's model id, empty when unknown. */
	static FString ModelName(uint32 ModelId);
	/** One of the game's settings (settings.cfg) by its C# field name and in the file's own format; empty / false when there is none. */
	static FString GetSetting(const FString& Name);
	static bool SetSetting(const FString& Name, const FString& Value);
};

/** Command kinds (kspcore_frame.h KSPCORE_CMD_*) the shell submits. */
namespace KspCommand
{
	inline constexpr int32 Stage = 1;
	/** Toggles a KSPActionGroup bit: RCS 8, SAS 16. */
	inline constexpr int32 ActionGroup = 6;
	inline constexpr int32 MapView = 8;
	/** i0: VesselAutopilot.AutopilotMode. */
	inline constexpr int32 SasMode = 3;
	/** i0: index into the map's target list. */
	inline constexpr int32 MapSetTarget = 39;
	/** d0: UT. */
	inline constexpr int32 ManeuverAdd = 51;
	/** i0: node, i1: 0 radial / 1 normal / 2 prograde, d0: m/s. */
	inline constexpr int32 ManeuverSetDv = 52;
	/** i0: node. */
	inline constexpr int32 ManeuverRemove = 53;
	inline constexpr int32 CycleSpeedMode = 48;
	inline constexpr int32 AltimeterMode = 49;
	inline constexpr int32 ResourceMode = 50;
	/** i0: snapshot vessel id. */
	inline constexpr int32 SetActiveVessel = 7;
	/** i0: snapshot vessel id / body id; ClearTarget has none. */
	inline constexpr int32 SetTargetVessel = 54;
	inline constexpr int32 SetTargetBody = 55;
	inline constexpr int32 ClearTarget = 56;
	/** i0: -1 / +1, the burn-before buttons. */
	inline constexpr int32 BurnPercent = 57;
	/** i0: 1 shows the start burn read-outs, 0 hides them. */
	inline constexpr int32 BurnExtended = 58;
	inline constexpr int32 BurnDismiss = 59;
	inline constexpr int32 WarpToManeuver = 60;
	/** i0: a KspMapFilter bit. */
	inline constexpr int32 MapFilterToggle = 61;
	inline constexpr int32 MapFilterSolo = 62;
	/** i0: KspFlightUi::Staging, Docking or ManeuverInfo; i1: 1 the press of that mode's button (it toggles), 0 the mode wanted. */
	inline constexpr int32 FlightUiMode = 405;
	/** i0: 1 the docking mode's keys turn the ship, 0 they move it. */
	inline constexpr int32 DockingRotation = 406;
}

/**
 * The editor's or the space center's camera as core moves it (kspcore_scene_camera_info). Editor: Position / Rotation in the hall's
 * frame; space center: relative to Kerbin's centre in the body's own (fixed) frame. UE axes and centimetres.
 */
struct FKspSceneCamera
{
	bool bValid = false;
	/** KSPCORE_SCENE_CAMERA_*: 1 VAB, 2 SPH, 3 space center. */
	int32 Kind = 0;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	/** Degrees, vertical. */
	float VerticalFov = 60.0f;
	/** Metres; 0 where core leaves it to the scene (the editor). */
	float NearClip = 0.0f;
	/** As core counts them: degrees and metres. */
	float PitchDegrees = 0.0f, HeadingDegrees = 0.0f, Distance = 0.0f;
};

/**
 * The snapshot's camera block (kspcore_camera_state), converted. Position / Rotation: the flight camera, UE axes and centimetres,
 * relative to the centre of the dominant body. MapPosition / MapRotation: PlanetariumCamera in KSP's scaled space (metres / 6000),
 * relative to the dominant body's scaled position, one scaled unit = 100 Unreal units. The Unity* members are the values as core sent
 * them (core axes and units), for the tests that check the conversion.
 */
struct FKspCameraState
{
	/** A flight scene runs; nothing else is meaningful while false. */
	bool bValid = false;
	/** FlightCamera.Modes: 0 auto, 1 free, 2 orbital, 3 chase, 4 locked. */
	int32 Mode = 0;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	/** Degrees, vertical (Unity's Camera.fieldOfView). */
	float VerticalFov = 0.0f;
	/** Metres. */
	float NearClip = 0.0f;
	/** The map is shown: the view is the map camera's. */
	bool bMapValid = false;
	FVector MapPosition = FVector::ZeroVector;
	FQuat MapRotation = FQuat::Identity;
	double UnityPosition[3] = {};
	double UnityRotation[4] = {};
	double UnityMapPosition[3] = {};
	double UnityMapRotation[4] = {};
};

/** Raw device state of one frame (kspcore_input_frame). Key numbers are UnityEngine.KeyCode values. */
struct FKspInputFrame
{
	TArray<int32> KeysDown;
	TArray<int32> KeysUp;
	TArray<int32> KeysHeld;
	/** Pixels, origin bottom-left as Unity. */
	FVector2D MousePosition = FVector2D::ZeroVector;
	FVector2f MouseDelta = FVector2f::ZeroVector;
	uint32 MouseButtonsHeld = 0;
	uint32 MouseButtonsDown = 0;
	uint32 MouseButtonsUp = 0;
	float MouseWheel = 0.0f;
	/** Unity input-manager axes "Mouse X", "Mouse Y", "Mouse ScrollWheel" (Input.GetAxis): what the camera controllers read. */
	float AxisMouseX = 0.0f;
	float AxisMouseY = 0.0f;
	float AxisScrollWheel = 0.0f;
	int32 ScreenWidth = 0;
	int32 ScreenHeight = 0;
	bool bHasFocus = true;
	bool bUiHoverLock = false;
	/** Time.realtimeSinceStartup. */
	float RealTimeSinceStartup = 0.0f;
};

struct FKspFrameState
{
	double Ut = 0.0;
	uint64 FrameCount = 0;
	uint64 FixedSteps = 0;
	uint32 FixedStepsLast = 0;
	float WarpRate = 1.0f;
	int32 WarpIndex = 0;
	int32 WarpMode = 0;
	bool bPaused = false;
	int32 Scene = -1;
	/** 0 rotating (body-fixed axes), 1 inertial. */
	int32 FrameKind = 0;
	int32 DominantBodyId = -1;
	uint32 FrameChangeSerial = 0;
	int32 ActiveVesselId = 0;
};

/** Positions are in UE axes and centimetres, relative to the centre of the dominant body (invariant under core's own rebases). */
struct FKspVesselState
{
	int32 Id = 0;
	uint32 Flags = 0;
	int32 Situation = 0;
	FVector Com = FVector::ZeroVector;
	FVector RootPosition = FVector::ZeroVector;
	FQuat RootRotation = FQuat::Identity;
	uint32 FirstPart = 0;
	uint32 PartCount = 0;
	/** Metres above sea level (the root part). */
	double Altitude = 0.0;
	/** m/s. */
	float SurfaceSpeed = 0.0f;
	float Mach = 0.0f;
	float VerticalSpeed = 0.0f;
	/** KspVesselType. */
	int32 VesselType = 0;
};

struct FKspPartState
{
	uint32 Id = 0;
	int32 VesselId = 0;
	uint32 ModelId = 0;
	uint32 Flags = 0;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	/** The colours of the part's renderers in the game's gamma space (kspcore_part_state, WP-UE-10d): _TemperatureColor, _RimColor ... */
	FLinearColor TemperatureColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	FLinearColor RimColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	/** ... and _RimFalloff of the highlight (0: the material's own). */
	float RimFalloff = 0.0f;
};

/**
 * One node of a part's model whose state differs from the part type's default (kspcore_node_pose with its kspcore_node_detail, WP-UE-10),
 * converted as FKspModels::GetPartRig converts the rig. The list is complete every frame: a node that is not in it is at its default
 * transform, under its default parent, and visible.
 */
struct FKspNodeState
{
	/** FKspPartState::Id. */
	uint32 PartId = 0;
	/** Index into the part's rig (FKspPartRig::Nodes). */
	int32 Node = INDEX_NONE;
	/** Do not draw this node's own meshes (the nodes below have entries of their own). */
	bool bHidden = false;
	/** Local holds a scale of its own (scaled or re-parented nodes); else the default scale applies. */
	bool bHasScale = false;
	/** Local is relative to the transform of the part ParentPartId. */
	bool bReparented = false;
	uint32 ParentPartId = 0;
	/** The node's local transform: relative to its rig parent (node 0: to the part), or to ParentPartId's part. */
	FTransform Local = FTransform::Identity;
};

/** The variant a presented part with ModulePartVariants has (kspcore_part_variants_shown, WP-UE-62). */
struct FKspPartVariant
{
	uint32 PartId = 0;
	uint32 ModelId = 0;
	int32 Variant = 0;
};

/** A piece that came off a part and falls (kspcore_debris_pieces, WP-UE-62): the mesh nodes of the part type's template it carries. */
struct FKspDebrisNode
{
	int32 Node = INDEX_NONE;
	/** Relative to the piece; the scale is the node's whole one. */
	FTransform Local = FTransform::Identity;
};
struct FKspDebris
{
	uint32 Serial = 0;
	uint32 ModelId = 0;
	/** The variant of the part it came off, INDEX_NONE: none. */
	int32 Variant = INDEX_NONE;
	/** As FKspPartState::Position / Rotation. */
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	TArray<FKspDebrisNode> Nodes;
};

/** A Light component of a part's model as its modules leave it (kspcore_lamps, WP-UE-48). */
struct FKspLamp
{
	uint32 PartId = 0;
	/** Index into the part's rig. */
	int32 Node = INDEX_NONE;
	/** The module's switch, and Light.enabled (draw it when that is set and Intensity is above zero). */
	bool bOn = false;
	bool bEnabled = false;
	/** UnityEngine.LightType: 0 spot, 1 directional, 2 point. */
	int32 Type = 2;
	/** Light.color, the game's gamma values. */
	FLinearColor Color = FLinearColor::White;
	/** Unity's intensity; range in metres; the full cone in degrees. */
	float Intensity = 0.0f;
	float Range = 0.0f;
	float SpotAngle = 0.0f;
};

/** A colour a module wrote into a shader property of the renderer on a node (kspcore_material_colors, WP-UE-48), gamma values. */
struct FKspMaterialColor
{
	uint32 PartId = 0;
	int32 Node = INDEX_NONE;
	/** Renderer.SetPropertyBlock: it wins over a value written to the material. */
	bool bBlock = false;
	/** _EmissiveColor, _TintColor, _BurnColor. */
	FName Property;
	FLinearColor Color = FLinearColor::White;
};

/** A panel of a procedural fairing (kspcore_fairing_panels, WP-UE-48). The mesh is filled only for ids the reader does not hold yet. */
struct FKspFairingPanel
{
	uint32 Id = 0;
	/** 0: jettisoned. */
	uint32 PartId = 0;
	bool bFlying = false;
	bool bCap = false;
	/** UE axes, cm. On a part: relative to it (no rotation). Flying: as FKspPartState::Position and Rotation. */
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	bool bHasMesh = false;
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> Uv;
	TArray<int32> Indices;
	FString Texture;
	FString NormalMap;
	/** What the part variant sets on a side panel's material (kspcore_fairing.h): "" the default shader, the _SpecMap url, "name=value;". */
	FString Shader;
	FString SpecularMap;
	FString Parameters;
};

/** A celestial body: its centre relative to the dominant body's centre and the rotation of its fixed frame, UE axes and centimetres. */
struct FKspBodyState
{
	int32 Id = INDEX_NONE;
	uint32 Flags = 0;
	/** 1 = the scaled-space version is fully faded in. */
	float PlanetFade = 1.0f;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	/** Metres. */
	double Radius = 0.0;
};

/**
 * One terrain quad of the frame's terrain stream (kspcore_terrain_quad), new or re-stitched (the same id again). Converted: UE axes
 * and centimetres, triangle order flipped. Positions are relative to Origin; Origin is in the body's fixed frame. The colours are the
 * PQS vertex colours as stored (gamma values).
 */
struct FKspTerrainQuad
{
	int32 BodyId = INDEX_NONE;
	int32 Id = INDEX_NONE;
	int32 Subdivision = 0;
	uint32 BuildSerial = 0;
	FVector Origin = FVector::ZeroVector;
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	/** What the ground shader reads beside the colour: x the colour's alpha (the height factor, too coarse in 8 bits), y uv2.y (1 - cos slope). */
	TArray<FVector2D> SurfaceData;
	TArray<FColor> Colors;
	TArray<int32> Indices;
};

/** The ocean surface of the dominant body (kspcore_ocean, WP-UE-11c); its quads come through OceanAdded / OceanRemoved. */
struct FKspOceanState
{
	bool bPresent = false;
	int32 BodyId = INDEX_NONE;
	/** _PlanetOpacity of the ocean's material: 0 = opaque water, 1 = nothing to draw. */
	float PlanetOpacity = 1.0f;
	double Radius = 0.0;
};

struct FKspTerrainRemoved
{
	int32 BodyId = INDEX_NONE;
	int32 Id = INDEX_NONE;
};

/** A kind of object scattered over a body's ground: trees, grass, rocks (kspcore_scatter_kind, WP-UE-11d). */
struct FKspScatterKind
{
	int32 Kind = INDEX_NONE;
	/** With the body's name the key of GameAssets/pqs/scatter.json. */
	FString Name;
	bool bCastShadows = true;
	bool bReceiveShadows = true;
	int32 MaxScatter = 0;
	/** Centimetres along the local up, already in the instances' places. */
	double VerticalOffset = 0.0;
};

/** What one ground quad carries of one kind. */
struct FKspScatterQuad
{
	/** Names this placement for the life of the sim. */
	uint32 Id = 0;
	int32 BodyId = INDEX_NONE;
	int32 Kind = INDEX_NONE;
	/** FKspTerrainQuad::Id of the ground below. */
	int32 QuadId = INDEX_NONE;
	/** Body-fixed, centimetres: the ground quad's origin. */
	FVector Origin = FVector::ZeroVector;
	/** Relative to it. The scale takes a mesh in metres to centimetres. */
	TArray<FTransform> Instances;
};

struct FKspScatterRemoved
{
	uint32 Id = 0;
	int32 BodyId = INDEX_NONE;
	int32 Kind = INDEX_NONE;
};

/** kspcore_scatter; its quads come through ScatterAdded / ScatterRemoved, the removed ones first. */
struct FKspScatterState
{
	/** The game's setting is on for this flight and the body has kinds. */
	bool bPresent = false;
	int32 BodyId = INDEX_NONE;
	TArray<FKspScatterKind> Kinds;
};

/** Payload as core sent it (kspcore_event): D is in core's axes and metres. */
struct FKspEvent
{
	int32 Kind = 0;
	int32 A = 0;
	int32 B = 0;
	int32 Id = 0;
	double D[7] = {};
};

/** One collider of a part in PART space, converted to UE axes and centimetres (kspcore_collider_proxy). */
struct FKspColliderProxy
{
	enum class EKind : uint8 { Box, Sphere, Capsule, ConvexHull };
	EKind Kind = EKind::Box;
	/** The collider frame in part space. */
	FTransform Frame = FTransform::Identity;
	FVector HalfExtents = FVector::ZeroVector;
	double Radius = 0.0;
	/** Capsule: half length of the cylinder part, along the collider frame's Z (Unity's Y). */
	double HalfHeight = 0.0;
	/** Convex hull points in the collider frame. */
	TArray<FVector> HullPoints;
};

/**
 * One simulation (kspcore_sim): the game, its scene and the per-frame bridge of ue5/DESIGN.md 1.3. One per process.
 * Every call into core runs under FKspFpGuard. The views are copies made by Frame() / SceneLoaded(), valid until the next of those.
 */
class KSPCOREBRIDGE_API FKspSim
{
public:
	/** kspcore_sim_create; FKspGame::Init must have succeeded. */
	FKspSim();
	~FKspSim();
	FKspSim(const FKspSim&) = delete;
	FKspSim& operator=(const FKspSim&) = delete;

	bool IsValid() const { return Handle != nullptr; }

	/** A new sandbox game saved as <save>/persistent.sfs. */
	bool NewSandboxGame(const FString& SaveName);
	/** CommNet's ground stations (game data). Core wants them before a game is made or loaded: without them it switches CommNet off. */
	void SetCommStations(const FString& Text) { CommStations = Text; }
	void ApplyCommStations() const;
	/** FlightDriver.StartWithNewLaunch: queues the FLIGHT scene load (event SceneLoadRequested in the next frame). */
	bool LaunchCraft(const FString& CraftPath, const FString& LaunchSite);
	/** The shell has built the scene's actors: core starts the scene. Refreshes the views. */
	bool SceneLoaded(int32 Scene);
	int32 CurrentScene() const;

	/** Input of the next Frame(). */
	void SetInput(const FKspInputFrame& Input);
	/** Queues one command (KspCommand) for the start of the next Frame()'s Update phase. */
	void SubmitCommand(int32 Kind, int32 I0, int32 I1 = 0, double D0 = 0.0);
	/** core's PlayerLoop.Frame with the frame's real delta in seconds, then the views are refreshed. False on a core failure. */
	bool Frame(double DtReal);

	const FKspFrameState& FrameState() const { return FrameView; }
	TConstArrayView<FKspVesselState> Vessels() const { return VesselView; }
	TConstArrayView<FKspPartState> Parts() const { return PartView; }
	/** The changed model nodes of the loaded parts, grouped by part (in the order of Parts()), ascending by node inside a part. */
	TConstArrayView<FKspNodeState> Nodes() const { return NodeView; }
	/** The part models' lamps and the colours their materials were given (WP-UE-48): complete lists of the last Frame(). */
	TConstArrayView<FKspLamp> Lamps() const { return LampView; }
	/** The variants the presented parts have now (WP-UE-62). */
	TConstArrayView<FKspPartVariant> PartVariants() const { return VariantView; }
	TConstArrayView<FKspMaterialColor> MaterialColors() const { return ColorView; }
	/** The thrown-off and broken-off pieces that exist now (WP-UE-62). */
	TConstArrayView<FKspDebris> Debris() const { return DebrisView; }
	/** The fairing panels now. Meshes only for the ids not in `Known`. */
	void ReadFairingPanels(const TSet<uint32>& Known, TArray<FKspFairingPanel>& Out) const;
	/** The part window's colour picker (KSPCORE_CMD_PART_COLOR): r, g, b of the game's gamma space. */
	void SetPartColor(uint32 PartId, int32 ModuleIndex, const FLinearColor& Color);
	TConstArrayView<FKspEvent> Events() const { return EventView; }
	TConstArrayView<FKspBodyState> Bodies() const { return BodyView; }
	/** The terrain stream of the last Frame() / SceneLoaded(): each entry is delivered once. */
	TConstArrayView<FKspTerrainQuad> QuadsAdded() const { return QuadAddedView; }
	TConstArrayView<FKspTerrainRemoved> QuadsRemoved() const { return QuadRemovedView; }
	/** The ocean's stream, by the rules of the terrain's; its quad ids are its own. */
	const FKspOceanState& Ocean() const { return OceanView; }
	TConstArrayView<FKspTerrainQuad> OceanAdded() const { return OceanAddedView; }
	TConstArrayView<FKspTerrainRemoved> OceanRemoved() const { return OceanRemovedView; }
	const FKspScatterState& Scatter() const { return ScatterView; }
	TConstArrayView<FKspScatterQuad> ScatterAdded() const { return ScatterAddedView; }
	TConstArrayView<FKspScatterRemoved> ScatterRemoved() const { return ScatterRemovedView; }
	/** Unit vector from the centre of the dominant body to the sun, UE axes. */
	const FVector& SunDirection() const { return SunView; }
	/** kspcore_sun_state.planetarium_rotation (Planetarium.Rotation), UE axes. */
	const FQuat& PlanetariumRotation() const { return PlanetariumView; }
	/** Core's HUD view-models of the frame just run (KspView.h). Reading them does not change the simulation. */
	void ReadHud(FKspHudData& Out) const;
	/** The map view's orbit lines, patches, maneuver nodes and targets (KspView.h). Reading them does not change the simulation. */
	void ReadMap(FKspMapData& Out) const;
	/** What the action window of a loaded part lists now (KspView.h); empty for an unknown part. Does not change the simulation. */
	void ReadPartWindow(uint32 PartId, TArray<FKspPartWindowItem>& Out) const;
	/** Queues the press of one of that window's buttons for the next Frame(). */
	void PressPartEvent(uint32 PartId, int32 ModuleIndex, const FString& EventName);
	/** The resource rows of that window; empty for a part of another vessel. Does not change the simulation. */
	void ReadPartResources(uint32 PartId, TArray<FKspPartResourceRow>& Out) const;
	/** Queues the flow toggle of a resource row for the next Frame(). */
	void SetPartResourceFlow(uint32 PartId, const FString& ResourceName, bool bOpen);
	/** The parts whose windows are open, in the order they were opened: resources can be moved between them (kspcore_part_windows). */
	void SetPartWindows(TConstArrayView<uint32> PartIds);
	/** Queues a transfer button of a resource row for the next Frame(): KspTransfer::In, Out, or None for the stop button. */
	void TransferResource(uint32 PartId, const FString& ResourceName, int32 Direction);
	/** Queues the Transfer button of the hatch dialog for a kerbal of a part (KSPCORE_CMD_CREW_TRANSFER_START). */
	void StartCrewTransfer(uint32 PartId, const FString& Kerbal);
	/** Queues the click on a part while a kerbal is being transferred. */
	void PickCrewTransfer(uint32 PartId);
	void CancelCrewTransfer();
	/** False while no kerbal is being transferred. Does not change the simulation. */
	bool ReadCrewTransfer(FKspCrewTransfer& Out) const;
	/** AvailablePart.title of a loaded part, localised; empty for an unknown one. Does not change the simulation. */
	FString PartTitle(uint32 PartId) const;
	/** Queues the change of a toggle (0 / 1) or slider field of a part's window for the next Frame(); core snaps the value to the step. */
	void SetPartField(uint32 PartId, int32 ModuleIndex, const FString& Name, double Value);
	/** The mission dialog's Play (MissionPlayDialog.cs:622) from the main menu: a mission folder of type KSPCORE_MISSION_*. */
	bool StartMission(const FString& Folder, int32 Type, int32 Flags);
	/** Making History counts as installed, whatever the game root holds. */
	void SetMissionExpansionInstalled(bool bInstalled);
	/** Presses the button of the oldest open mission dialog. */
	bool CloseMissionDialog();
	/** The map camera distances (over the orbit's semi-major axis) between which a body's orbit line shows; false: no body of this name. */
	bool SetBodyOrbitRatios(const FString& BodyName, float Lower, float Upper);
	/** The effects of the frame just run (KspFx.h). Reading them does not change the simulation. */
	void ReadFx(FKspFxFrame& Out) const;
	/** Reentry flames, vapour and the ground effect of the last frame (KspFxAir.h, WP-UE-65). */
	void ReadAirFx(FKspAirFx& Out) const;
	/** The firework shells in the air and their bursts (KspFirework.h, WP-UE-72). */
	void ReadFireworks(TArray<struct FKspFirework>& Out) const;
	/** The snapshot's camera block. */
	const FKspCameraState& Camera() const { return CameraView; }
	/** Runs core's editor and space center cameras (kspcore_scene_camera_enable). False without a game. */
	bool EnableSceneCameras(bool bEnabled);
	/** Kerbin's ground, sea and scatter in the space center scene, in the same streams as a flight's (kspcore_space_center_terrain). Stays set. */
	bool EnableSpaceCenterTerrain(bool bEnabled);
	/** The scene camera of the frame just run; bValid false when none runs. */
	FKspSceneCamera SceneCamera() const;
	/** CameraMouseLook.MouseLocked: the shell hides the cursor. */
	bool IsMouseLookLocked() const;
	/** FlightCamera.Distance and PlanetariumCamera's distance (metres / scaled units) as core holds them; 0 without a flight scene. */
	void CameraDistances(float& OutFlight, float& OutMap) const;
	/** The active vessel of the snapshot, null when there is none. */
	const FKspVesselState* ActiveVessel() const;

	/** kspcore_snapshot_hash of the current snapshot (the parity gates of DESIGN 1.5). */
	uint64 SnapshotHash() const;
	/** The bubble's collider proxies of a loaded part; empty for an unknown part. Does not change the simulation state. */
	void GetPartColliders(uint32 PartId, TArray<FKspColliderProxy>& Out) const;

	/** kspcore_last_error of the calling thread. */
	static FString LastError();

private:
	friend struct FKspSceneFlow;
	friend struct FKspLightBridge;
	friend struct FKspEditor;
	friend struct FKspDebug;
	friend struct FKspAudio;
	friend struct FKspEva;
	friend struct FKspPanels;
	friend struct FKspMapExtras;
	friend class FKspInterior;
	friend struct FKspSettings;
	friend struct FKspTutorial;
	friend struct FKspSpace;
	friend struct FKspCommNet;
	friend struct FKspTools;
	FString CommStations;

	void RefreshViews();

	kspcore_sim* Handle = nullptr;
	FKspFrameState FrameView;
	FVector SunView = FVector::ForwardVector;
	FQuat PlanetariumView = FQuat::Identity;
	FKspCameraState CameraView;
	TArray<FKspVesselState> VesselView;
	TArray<FKspPartState> PartView;
	TArray<FKspNodeState> NodeView;
	TArray<FKspEvent> EventView;
	TArray<FKspLamp> LampView;
	TArray<FKspPartVariant> VariantView;
	TArray<FKspDebris> DebrisView;
	TArray<FKspMaterialColor> ColorView;
	TArray<FKspBodyState> BodyView;
	TArray<FKspTerrainQuad> QuadAddedView;
	TArray<FKspTerrainRemoved> QuadRemovedView;
	FKspOceanState OceanView;
	TArray<FKspTerrainQuad> OceanAddedView;
	TArray<FKspTerrainRemoved> OceanRemovedView;
	void RefreshScatter();
	FKspScatterState ScatterView;
	TArray<FKspScatterQuad> ScatterAddedView;
	TArray<FKspScatterRemoved> ScatterRemovedView;
	/** The career calls (KspCareer.h, WP-UE-46). */
	friend struct FKspCareer;
};
