#include "KspSim.h"

#include "KspCoreBridge.h"

#include "kspcore/kspcore_camera.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_commnet.h"
#include "kspcore/kspcore_fairing.h"
#include "kspcore/kspcore_lamps.h"
#include "kspcore/kspcore_debris.h"
#include "kspcore/kspcore_variants.h"
#include "kspcore/kspcore_space_center.h"

DEFINE_LOG_CATEGORY_STATIC(LogKspCore, Log, All);

static_assert(KspScene::MainMenu == KSPCORE_SCENE_MAINMENU && KspScene::SpaceCenter == KSPCORE_SCENE_SPACECENTER &&
	KspScene::Editor == KSPCORE_SCENE_EDITOR && KspScene::Flight == KSPCORE_SCENE_FLIGHT && KspScene::TrackStation == KSPCORE_SCENE_TRACKSTATION,
	"KspScene mirrors KSPCORE_SCENE_*");
static_assert(KspEvent::SceneLoadRequested == KSPCORE_EVENT_SCENE_LOAD_REQUESTED && KspEvent::VesselCreated == KSPCORE_EVENT_VESSEL_CREATED &&
	KspEvent::VesselDestroyed == KSPCORE_EVENT_VESSEL_DESTROYED && KspEvent::VesselSwitched == KSPCORE_EVENT_VESSEL_SWITCHED &&
	KspEvent::PartDied == KSPCORE_EVENT_PART_DIED && KspEvent::PartExploded == KSPCORE_EVENT_PART_EXPLODED &&
	KspEvent::StructureChanged == KSPCORE_EVENT_STRUCTURE_CHANGED && KspEvent::FrameChange == KSPCORE_EVENT_FRAME_CHANGE &&
	KspEvent::FloatingOriginRebase == KSPCORE_EVENT_FLOATING_ORIGIN_REBASE && KspEvent::ScreenMessage == KSPCORE_EVENT_SCREEN_MESSAGE &&
	KspEvent::SoundCue == KSPCORE_EVENT_SOUND_CUE && KspEvent::SceneLoaded == KSPCORE_EVENT_SCENE_LOADED,
	"KspEvent mirrors KSPCORE_EVENT_*");
static_assert(KspVesselFlag::Loaded == KSPCORE_VESSEL_LOADED && KspVesselFlag::Packed == KSPCORE_VESSEL_PACKED &&
	KspVesselFlag::Active == KSPCORE_VESSEL_ACTIVE && KspVesselFlag::Landed == KSPCORE_VESSEL_LANDED &&
	KspVesselFlag::Splashed == KSPCORE_VESSEL_SPLASHED, "KspVesselFlag mirrors KSPCORE_VESSEL_*");
static_assert(KspBodyFlag::PqsActive == KSPCORE_BODY_PQS_ACTIVE && KspBodyFlag::ScaledVisible == KSPCORE_BODY_SCALED_VISIBLE &&
	KspBodyFlag::Dominant == KSPCORE_BODY_DOMINANT, "KspBodyFlag mirrors KSPCORE_BODY_*");
static_assert(int32(FKspColliderProxy::EKind::Box) == KSPCORE_COLLIDER_BOX && int32(FKspColliderProxy::EKind::Sphere) == KSPCORE_COLLIDER_SPHERE &&
	int32(FKspColliderProxy::EKind::Capsule) == KSPCORE_COLLIDER_CAPSULE && int32(FKspColliderProxy::EKind::ConvexHull) == KSPCORE_COLLIDER_CONVEX_HULL,
	"FKspColliderProxy::EKind mirrors KSPCORE_COLLIDER_*");

// ---- axis conversion ------------------------------------------------------------------------------------------------------

FVector FKspAxis::DirectionToUe(const FVector& Unity)
{
	return FVector(Unity.Z, Unity.X, Unity.Y);
}

FVector FKspAxis::DirectionToUnity(const FVector& Ue)
{
	return FVector(Ue.Y, Ue.Z, Ue.X);
}

FVector FKspAxis::PositionToUe(const FVector& Unity)
{
	return FVector(Unity.Z * CmPerMetre, Unity.X * CmPerMetre, Unity.Y * CmPerMetre);
}

FVector FKspAxis::PositionToUnity(const FVector& Ue)
{
	return FVector(Ue.Y / CmPerMetre, Ue.Z / CmPerMetre, Ue.X / CmPerMetre);
}

FQuat FKspAxis::RotationToUe(const FQuat& Unity)
{
	return FQuat(Unity.Z, Unity.X, Unity.Y, Unity.W);
}

FQuat FKspAxis::RotationToUnity(const FQuat& Ue)
{
	return FQuat(Ue.Y, Ue.Z, Ue.X, Ue.W);
}

namespace
{
	FVector PositionToUe(const double* P) { return FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])); }
	FVector PositionToUe(const float* P) { return FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])); }
	FQuat RotationToUe(const float* Q) { return FKspAxis::RotationToUe(FQuat(Q[0], Q[1], Q[2], Q[3])); }

	// ---- process state ----
	bool GKspInitialised = false;
	FKspGameConfig GKspConfig;
	int32 GKspLiveSims = 0;

	void OnCoreLog(int Level, const char* Message, void*)
	{
		// Core's Debug.LogWarning / LogError equivalents are KSP's own diagnostics (cfg warnings and the like), not shell failures:
		// they are logged at Log verbosity so they do not fail automation tests.
		if (Level >= KSPCORE_LOG_WARNING)
		{
			UE_LOG(LogKspCore, Log, TEXT("[core %s] %s"), Level >= KSPCORE_LOG_ERROR ? TEXT("error") : TEXT("warning"), UTF8_TO_TCHAR(Message));
		}
	}
}

// ---- process --------------------------------------------------------------------------------------------------------------

bool FKspGame::Init(const FKspGameConfig& Config, FString& OutError)
{
	if (GKspInitialised)
	{
		if (Config == GKspConfig)
		{
			return true;
		}
		OutError = TEXT("kspcore is already initialised with another configuration (FKspGame::Shutdown first)");
		return false;
	}
	const FTCHARToUTF8 GameRoot(*Config.GameRoot), DataDir(*Config.DataDir), ExtractionRoot(*Config.ExtractionRoot), SavesDir(*Config.SavesDir),
		ReducedModelDir(*Config.ReducedModelDir);
	kspcore_game_config Cfg;
	FMemory::Memzero(Cfg);
	Cfg.struct_size = sizeof(Cfg);
	Cfg.game_root = GameRoot.Get();
	Cfg.data_dir = DataDir.Get();
	Cfg.extraction_root = Config.ExtractionRoot.IsEmpty() ? nullptr : ExtractionRoot.Get();
	Cfg.saves_dir = SavesDir.Get();
	Cfg.reduced_model_dir = Config.ReducedModelDir.IsEmpty() ? nullptr : ReducedModelDir.Get();
	Cfg.pqs_height_threads = Config.PqsHeightThreads;
	Cfg.physics_threads = Config.PhysicsThreads;
	Cfg.guid_seed = Config.GuidSeed;

	FKspFpGuard Guard;
	const double T0 = FPlatformTime::Seconds();
	if (kspcore_game_init(&Cfg) != 1)
	{
		OutError = FKspSim::LastError();
		return false;
	}
	if (kspcore_game_load_database(nullptr, nullptr) != 1)
	{
		OutError = FKspSim::LastError();
		kspcore_game_shutdown();
		return false;
	}
	// after the database load: PartLoader logs hundreds of cfg warnings
	kspcore_set_log_callback(&OnCoreLog, nullptr);
	GKspInitialised = true;
	GKspConfig = Config;
	UE_LOG(LogKspCore, Log, TEXT("kspcore game initialised in %.2f s: %d parts, %d resources, game root %s"), FPlatformTime::Seconds() - T0,
		kspcore_game_part_count(), kspcore_game_resource_count(), *Config.GameRoot);
	return true;
}

bool FKspGame::Shutdown()
{
	if (!GKspInitialised)
	{
		return true;
	}
	if (GKspLiveSims != 0)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_set_log_callback(nullptr, nullptr);
	kspcore_game_shutdown();
	GKspInitialised = false;
	return true;
}

bool FKspGame::IsInitialised()
{
	return GKspInitialised;
}

const FKspGameConfig& FKspGame::GetConfig()
{
	return GKspConfig;
}

int32 FKspGame::PartCount()
{
	FKspFpGuard Guard;
	return kspcore_game_part_count();
}

FString FKspGame::GetSetting(const FString& Name)
{
	FKspFpGuard Guard;
	const char* Value = kspcore_settings_get(TCHAR_TO_UTF8(*Name));
	return Value ? FString(UTF8_TO_TCHAR(Value)) : FString();
}

bool FKspGame::SetSetting(const FString& Name, const FString& Value)
{
	FKspFpGuard Guard;
	return kspcore_settings_set(TCHAR_TO_UTF8(*Name), TCHAR_TO_UTF8(*Value)) == 1;
}

FString FKspGame::ModelName(uint32 ModelId)
{
	FKspFpGuard Guard;
	return FString(UTF8_TO_TCHAR(kspcore_game_model_name(ModelId)));
}

// ---- sim ------------------------------------------------------------------------------------------------------------------

FKspSim::FKspSim()
{
	if (GKspInitialised)
	{
		FKspFpGuard Guard;
		Handle = kspcore_sim_create();
		if (Handle)
		{
			++GKspLiveSims;
		}
	}
}

FKspSim::~FKspSim()
{
	if (Handle)
	{
		FKspFpGuard Guard;
		kspcore_sim_destroy(Handle);
		--GKspLiveSims;
	}
}

FString FKspSim::LastError()
{
	return FString(UTF8_TO_TCHAR(kspcore_last_error()));
}

bool FKspSim::NewSandboxGame(const FString& SaveName)
{
	FKspFpGuard Guard;
	ApplyCommStations();
	return Handle && kspcore_game_new(Handle, KSPCORE_MODE_SANDBOX, TCHAR_TO_UTF8(*SaveName)) == 1;
}

void FKspSim::ApplyCommStations() const
{
	if (Handle && !CommStations.IsEmpty())
	{
		FKspFpGuard Guard;
		// core makes its game host on the first call that needs one; listing the saves is such a call and changes nothing
		kspcore_game_list_saves(Handle, "", nullptr, 0);
		if (kspcore_commnet_available(Handle) == 0 && kspcore_commnet_set_stations(Handle, TCHAR_TO_UTF8(*CommStations)) != 0)
		{
			UE_LOG(LogKspCore, Warning, TEXT("commnet stations not taken: %s"), *LastError());
		}
	}
}

bool FKspSim::LaunchCraft(const FString& CraftPath, const FString& LaunchSite)
{
	FKspFpGuard Guard;
	return Handle && kspcore_game_launch_craft(Handle, TCHAR_TO_UTF8(*CraftPath), TCHAR_TO_UTF8(*LaunchSite)) == 1;
}

bool FKspSim::SceneLoaded(int32 Scene)
{
	if (!Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	const bool bOk = kspcore_scene_loaded(Handle, Scene) == 1;
	RefreshViews();
	return bOk;
}

int32 FKspSim::CurrentScene() const
{
	FKspFpGuard Guard;
	return Handle ? kspcore_game_current_scene(Handle) : -1;
}

void FKspSim::SetInput(const FKspInputFrame& Input)
{
	if (!Handle)
	{
		return;
	}
	kspcore_input_frame In;
	FMemory::Memzero(In);
	In.struct_size = sizeof(In);
	In.keys_down = Input.KeysDown.GetData();
	In.keys_down_count = Input.KeysDown.Num();
	In.keys_up = Input.KeysUp.GetData();
	In.keys_up_count = Input.KeysUp.Num();
	In.keys_held = Input.KeysHeld.GetData();
	In.keys_held_count = Input.KeysHeld.Num();
	In.mouse_position[0] = Input.MousePosition.X;
	In.mouse_position[1] = Input.MousePosition.Y;
	In.mouse_delta[0] = Input.MouseDelta.X;
	In.mouse_delta[1] = Input.MouseDelta.Y;
	In.mouse_buttons_held = Input.MouseButtonsHeld;
	In.mouse_buttons_down = Input.MouseButtonsDown;
	In.mouse_buttons_up = Input.MouseButtonsUp;
	In.mouse_wheel = Input.MouseWheel;
	// an axis not listed reads 0
	const kspcore_axis_value Axes[] = { { "Mouse X", Input.AxisMouseX }, { "Mouse Y", Input.AxisMouseY },
		{ "Mouse ScrollWheel", Input.AxisScrollWheel } };
	In.axes = Axes;
	In.axis_count = UE_ARRAY_COUNT(Axes);
	In.screen_width = Input.ScreenWidth;
	In.screen_height = Input.ScreenHeight;
	In.has_focus = Input.bHasFocus ? 1 : 0;
	In.ui_hover_lock = Input.bUiHoverLock ? 1 : 0;
	In.real_time_since_startup = Input.RealTimeSinceStartup;
	FKspFpGuard Guard;
	kspcore_input_set_frame(Handle, &In);
}

void FKspSim::SubmitCommand(int32 Kind, int32 I0, int32 I1, double D0)
{
	static_assert(KspCommand::MapView == KSPCORE_CMD_MAP_VIEW && KspCommand::Stage == KSPCORE_CMD_STAGE && KspCommand::ActionGroup == KSPCORE_CMD_ACTION_GROUP);
	if (!Handle)
	{
		return;
	}
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = Kind;
	Command.i0 = I0;
	Command.i1 = I1;
	Command.d0 = D0;
	FKspFpGuard Guard;
	kspcore_commands_submit(Handle, &Command, 1);
}

bool FKspSim::IsMouseLookLocked() const
{
	if (!Handle)
	{
		return false;
	}
	kspcore_camera_info Info;
	FMemory::Memzero(Info);
	Info.struct_size = sizeof(Info);
	kspcore_scene_camera_info Scene;
	FMemory::Memzero(Scene);
	Scene.struct_size = sizeof(Scene);
	FKspFpGuard Guard;
	return (kspcore_camera_get(Handle, &Info) == 1 && Info.valid != 0 && Info.mouse_look_locked != 0) ||
		(kspcore_scene_camera_get(Handle, &Scene) == 1 && Scene.valid != 0 && Scene.mouse_look_locked != 0);
}

bool FKspSim::EnableSceneCameras(bool bEnabled)
{
	if (!Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	return kspcore_scene_camera_enable(Handle, bEnabled ? 1 : 0) == 1;
}

bool FKspSim::EnableSpaceCenterTerrain(bool bEnabled)
{
	if (!Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	return kspcore_space_center_terrain(Handle, bEnabled ? 1 : 0) == 1;
}

FKspSceneCamera FKspSim::SceneCamera() const
{
	FKspSceneCamera Out;
	if (!Handle)
	{
		return Out;
	}
	kspcore_scene_camera_info Info;
	FMemory::Memzero(Info);
	Info.struct_size = sizeof(Info);
	{
		FKspFpGuard Guard;
		if (kspcore_scene_camera_get(Handle, &Info) != 1 || Info.valid == 0)
		{
			return Out;
		}
	}
	Out.bValid = true;
	Out.Kind = Info.kind;
	// the space center's pose is in core's world axes; the shell draws Kerbin in the body's own frame
	const FQuat Body(Info.body_rotation[0], Info.body_rotation[1], Info.body_rotation[2], Info.body_rotation[3]);
	const FQuat ToBody = FKspAxis::RotationToUe(Body).GetNormalized().Inverse();
	const FQuat Rotation(Info.rotation[0], Info.rotation[1], Info.rotation[2], Info.rotation[3]);
	Out.Position = ToBody.RotateVector(FKspAxis::PositionToUe(FVector(Info.position[0], Info.position[1], Info.position[2])));
	Out.Rotation = (ToBody * FKspAxis::RotationToUe(Rotation)).GetNormalized();
	Out.VerticalFov = Info.field_of_view;
	Out.NearClip = Info.near_clip;
	Out.PitchDegrees = Info.pitch_degrees;
	Out.HeadingDegrees = Info.heading_degrees;
	Out.Distance = Info.distance;
	return Out;
}

void FKspSim::CameraDistances(float& OutFlight, float& OutMap) const
{
	OutFlight = 0.0f;
	OutMap = 0.0f;
	if (!Handle)
	{
		return;
	}
	kspcore_camera_info Info;
	FMemory::Memzero(Info);
	Info.struct_size = sizeof(Info);
	FKspFpGuard Guard;
	if (kspcore_camera_get(Handle, &Info) == 1 && Info.valid != 0)
	{
		OutFlight = Info.distance;
		OutMap = Info.map_distance;
	}
}

bool FKspSim::Frame(double DtReal)
{
	if (!Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	const bool bOk = kspcore_frame(Handle, DtReal) == 1;
	RefreshViews();
	return bOk;
}

namespace
{
	/** kspcore_terrain_quad lists to the facade's: terrain and ocean */
	void ConvertQuads(const kspcore_terrain_quad* Quads, uint32 QuadCount, const kspcore_terrain_removed* Gone, uint32 GoneCount,
		TArray<FKspTerrainQuad>& Added, TArray<FKspTerrainRemoved>& Removed)
	{
		Removed.Reserve(GoneCount);
		for (uint32 I = 0; I < GoneCount; ++I)
		{
			Removed.Add({ Gone[I].body_id, Gone[I].quad_id });
		}
		Added.Reserve(QuadCount);
		for (uint32 I = 0; I < QuadCount; ++I)
		{
			const kspcore_terrain_quad& T = Quads[I];
			const kspcore_pqs_quad& Q = T.quad;
			FKspTerrainQuad& Out = Added.AddDefaulted_GetRef();
			Out.BodyId = T.body_id;
			Out.Id = Q.id;
			Out.Subdivision = Q.subdivision;
			Out.BuildSerial = T.build_serial;
			Out.Origin = PositionToUe(Q.origin);
			const int32 Count = Q.positions ? Q.vertex_count : 0;
			Out.Positions.SetNumUninitialized(Count);
			for (int32 V = 0; V < Count; ++V)
			{
				Out.Positions[V] = PositionToUe(Q.positions + 3 * V);
			}
			if (Q.normals)
			{
				Out.Normals.SetNumUninitialized(Count);
				for (int32 V = 0; V < Count; ++V)
				{
					const float* N = Q.normals + 3 * V;
					Out.Normals[V] = FKspAxis::DirectionToUe(FVector(N[0], N[1], N[2]));
				}
			}
			if (Q.uv)
			{
				Out.UV0.SetNumUninitialized(Count);
				for (int32 V = 0; V < Count; ++V)
				{
					Out.UV0[V] = FVector2D(Q.uv[2 * V], Q.uv[2 * V + 1]);
				}
			}
			if (Q.colors)
			{
				Out.Colors.SetNumUninitialized(Count);
				for (int32 V = 0; V < Count; ++V)
				{
					const float* C = Q.colors + 4 * V;
					Out.Colors[V] = FLinearColor(C[0], C[1], C[2], C[3]).ToFColor(false);   // stored values, no gamma conversion
				}
			}
			Out.SurfaceData.SetNumUninitialized(Count);
			for (int32 V = 0; V < Count; ++V)
			{
				Out.SurfaceData[V] = FVector2D(Q.colors ? Q.colors[4 * V + 3] : 1.0f, Q.uv2 ? Q.uv2[2 * V + 1] : 0.0f);
			}
			// Unity front faces are clockwise: flip the order; drop triangles that point outside the vertices
			Out.Indices.Reserve(Q.index_count);
			for (int32 K = 0; K + 2 < Q.index_count; K += 3)
			{
				const int32 A = Q.indices[K], B2 = Q.indices[K + 1], C2 = Q.indices[K + 2];
				if (uint32(A) < uint32(Count) && uint32(B2) < uint32(Count) && uint32(C2) < uint32(Count))
				{
					Out.Indices.Add(A);
					Out.Indices.Add(C2);
					Out.Indices.Add(B2);
				}
			}
		}
	}
}

void FKspSim::RefreshScatter()
{
	ScatterView = FKspScatterState();
	ScatterAddedView.Reset();
	ScatterRemovedView.Reset();
	const kspcore_scatter_view* In = kspcore_scatter(Handle);
	if (!In)
	{
		return;
	}
	ScatterView.bPresent = In->present != 0;
	ScatterView.BodyId = In->body_id;
	ScatterView.Kinds.Reserve(In->kind_count);
	for (uint32 I = 0; I < In->kind_count; ++I)
	{
		const kspcore_scatter_kind& K = In->kinds[I];
		FKspScatterKind& Out = ScatterView.Kinds.AddDefaulted_GetRef();
		Out.Kind = K.kind;
		Out.Name = UTF8_TO_TCHAR(K.name);
		Out.bCastShadows = K.cast_shadows != 0;
		Out.bReceiveShadows = K.receive_shadows != 0;
		Out.MaxScatter = K.max_scatter;
		Out.VerticalOffset = double(K.vertical_offset) * FKspAxis::CmPerMetre;
	}
	ScatterRemovedView.Reserve(In->quads_removed_count);
	for (uint32 I = 0; I < In->quads_removed_count; ++I)
	{
		ScatterRemovedView.Add({ In->quads_removed[I].id, In->quads_removed[I].body_id, In->quads_removed[I].kind });
	}
	ScatterAddedView.Reserve(In->quads_added_count);
	for (uint32 I = 0; I < In->quads_added_count; ++I)
	{
		const kspcore_scatter_quad& Q = In->quads_added[I];
		FKspScatterQuad& Out = ScatterAddedView.AddDefaulted_GetRef();
		Out.Id = Q.id;
		Out.BodyId = Q.body_id;
		Out.Kind = Q.kind;
		Out.QuadId = Q.quad_id;
		Out.Origin = PositionToUe(Q.origin);
		Out.Instances.Reserve(Q.instance_count);
		for (uint32 N = 0; N < Q.instance_count; ++N)
		{
			const kspcore_scatter_instance& S = Q.instances[N];
			Out.Instances.Emplace(RotationToUe(S.rotation).GetNormalized(), PositionToUe(S.position), FVector(double(S.scale) * FKspAxis::CmPerMetre));
		}
	}
}

void FKspSim::RefreshViews()
{
	VesselView.Reset();
	PartView.Reset();
	NodeView.Reset();
	EventView.Reset();
	BodyView.Reset();
	LampView.Reset();
	VariantView.Reset();
	DebrisView.Reset();
	ColorView.Reset();
	QuadAddedView.Reset();
	QuadRemovedView.Reset();
	OceanAddedView.Reset();
	OceanRemovedView.Reset();
	RefreshScatter();
	const kspcore_snapshot_view* Snap = kspcore_snapshot(Handle);
	if (!Snap)
	{
		FrameView = FKspFrameState();
		CameraView = FKspCameraState();
		return;
	}
	const kspcore_frame_state& F = Snap->frame;
	FrameView.Ut = F.ut;
	FrameView.FrameCount = F.frame_count;
	FrameView.FixedSteps = F.fixed_steps;
	FrameView.FixedStepsLast = F.fixed_steps_last;
	FrameView.WarpRate = F.warp_rate;
	FrameView.WarpIndex = F.warp_index;
	FrameView.WarpMode = F.warp_mode;
	FrameView.bPaused = F.paused != 0;
	FrameView.Scene = F.scene;
	FrameView.FrameKind = F.frame_kind;
	FrameView.DominantBodyId = F.dominant_body_id;
	FrameView.FrameChangeSerial = F.frame_change_serial;
	FrameView.ActiveVesselId = F.active_vessel_id;

	const kspcore_camera_state& Cam = Snap->camera;
	CameraView = FKspCameraState();
	CameraView.bValid = Cam.valid != 0;
	if (CameraView.bValid)
	{
		auto Quat = [](const double* Q) { return FKspAxis::RotationToUe(FQuat(Q[0], Q[1], Q[2], Q[3])).GetNormalized(); };
		CameraView.Mode = Cam.mode;
		CameraView.Position = PositionToUe(Cam.position);
		CameraView.Rotation = Quat(Cam.rotation);
		CameraView.VerticalFov = Cam.field_of_view;
		CameraView.NearClip = Cam.near_clip;
		CameraView.bMapValid = Cam.map_valid != 0;
		FMemory::Memcpy(CameraView.UnityPosition, Cam.position, sizeof(Cam.position));
		FMemory::Memcpy(CameraView.UnityRotation, Cam.rotation, sizeof(Cam.rotation));
		if (CameraView.bMapValid)
		{
			CameraView.MapPosition = PositionToUe(Cam.map_position);
			CameraView.MapRotation = Quat(Cam.map_rotation);
			FMemory::Memcpy(CameraView.UnityMapPosition, Cam.map_position, sizeof(Cam.map_position));
			FMemory::Memcpy(CameraView.UnityMapRotation, Cam.map_rotation, sizeof(Cam.map_rotation));
		}
	}
	SunView = FKspAxis::DirectionToUe(FVector(Snap->sun.direction[0], Snap->sun.direction[1], Snap->sun.direction[2]));
	PlanetariumView = FKspAxis::RotationToUe(FQuat(Snap->sun.planetarium_rotation[0], Snap->sun.planetarium_rotation[1], Snap->sun.planetarium_rotation[2],
		Snap->sun.planetarium_rotation[3]));

	VesselView.Reserve(Snap->vessel_count);
	for (uint32 I = 0; I < Snap->vessel_count; ++I)
	{
		const kspcore_vessel_state& V = Snap->vessels[I];
		FKspVesselState& Out = VesselView.AddDefaulted_GetRef();
		Out.Id = V.id;
		Out.Flags = V.flags;
		Out.Situation = V.situation;
		Out.Com = PositionToUe(V.com);
		Out.RootPosition = PositionToUe(V.root_position);
		Out.RootRotation = RotationToUe(V.root_rotation);
		Out.FirstPart = V.first_part;
		Out.PartCount = V.part_count;
		Out.Altitude = V.altitude;
		Out.SurfaceSpeed = V.surface_speed;
		Out.Mach = V.mach;
		Out.VerticalSpeed = V.vertical_speed;
		Out.VesselType = V.vessel_type;
	}
	PartView.Reserve(Snap->part_count);
	for (uint32 I = 0; I < Snap->part_count; ++I)
	{
		const kspcore_part_state& P = Snap->parts[I];
		FKspPartState& Out = PartView.AddDefaulted_GetRef();
		Out.Id = P.id;
		Out.VesselId = P.vessel_id;
		Out.ModelId = P.model_id;
		Out.Flags = P.flags;
		Out.Position = PositionToUe(P.position);
		Out.Rotation = RotationToUe(P.rotation);
		Out.TemperatureColor = FLinearColor(P.temperature_color[0], P.temperature_color[1], P.temperature_color[2], P.temperature_color[3]);
		Out.RimColor = FLinearColor(P.highlight[0], P.highlight[1], P.highlight[2], P.highlight[3]);
		Out.RimFalloff = P.highlight_falloff;
	}
	const kspcore_node_detail* Details = nullptr;
	const size_t DetailCount = kspcore_node_details(Handle, &Details);
	size_t Detail = 0;
	NodeView.Reserve(Snap->node_count);
	for (uint32 I = 0; I < Snap->node_count; ++I)
	{
		const kspcore_node_pose& N = Snap->nodes[I];
		FKspNodeState& Out = NodeView.AddDefaulted_GetRef();
		Out.PartId = N.part_id;
		Out.Node = KSPCORE_NODE_INDEX(N.node);
		Out.bHidden = (N.node & KSPCORE_NODE_HIDDEN) != 0;
		FVector Scale = FVector::OneVector;
		// the details come in the order of the nodes: the next one belongs to the next entry with either flag
		if ((N.node & (KSPCORE_NODE_SCALED | KSPCORE_NODE_REPARENTED)) != 0 && Detail < DetailCount)
		{
			const kspcore_node_detail& D = Details[Detail++];
			// a scale is a size along the node's own axes: axis map, no unit factor (as FKspModels::GetPartRig)
			Scale = FKspAxis::DirectionToUe(FVector(D.local_scale[0], D.local_scale[1], D.local_scale[2]));
			Out.bHasScale = true;
			Out.bReparented = (N.node & KSPCORE_NODE_REPARENTED) != 0;
			Out.ParentPartId = D.parent_part_id;
		}
		Out.Local = FTransform(
			FKspAxis::RotationToUe(FQuat(N.local_rotation[0], N.local_rotation[1], N.local_rotation[2], N.local_rotation[3])).GetNormalized(),
			FKspAxis::PositionToUe(FVector(N.local_position[0], N.local_position[1], N.local_position[2])), Scale);
	}
	const kspcore_part_variant_shown* Shown = nullptr;
	const size_t ShownCount = kspcore_part_variants_shown(Handle, &Shown);
	VariantView.Reserve(int32(ShownCount));
	for (size_t I = 0; I < ShownCount; ++I)
	{
		VariantView.Add({ Shown[I].part_id, Shown[I].model_id, Shown[I].variant });
	}
	const kspcore_debris_piece* Piece = nullptr;
	const size_t PieceCount = kspcore_debris_pieces(Handle, &Piece);
	DebrisView.Reserve(int32(PieceCount));
	for (size_t I = 0; I < PieceCount; ++I)
	{
		FKspDebris& Out = DebrisView.AddDefaulted_GetRef();
		Out.Serial = Piece[I].serial;
		Out.ModelId = Piece[I].model_id;
		Out.Variant = Piece[I].variant;
		Out.Position = PositionToUe(Piece[I].position);
		Out.Rotation = RotationToUe(Piece[I].rotation);
		Out.Nodes.Reserve(int32(Piece[I].node_count));
		for (uint32 N = 0; N < Piece[I].node_count; ++N)
		{
			const kspcore_debris_node& Node = Piece[I].nodes[N];
			Out.Nodes.Add({ Node.node, FTransform(RotationToUe(Node.rotation), PositionToUe(Node.position),
				FKspAxis::DirectionToUe(FVector(Node.scale[0], Node.scale[1], Node.scale[2]))) });
		}
	}
	const kspcore_lamp* Lamp = nullptr;
	const size_t LampCount = kspcore_lamps(Handle, &Lamp);
	LampView.Reserve(int32(LampCount));
	for (size_t I = 0; I < LampCount; ++I)
	{
		const kspcore_lamp& L = Lamp[I];
		FKspLamp& Out = LampView.AddDefaulted_GetRef();
		Out.PartId = L.part_id;
		Out.Node = L.node;
		Out.bOn = (L.flags & KSPCORE_LAMP_ON) != 0;
		Out.bEnabled = (L.flags & KSPCORE_LAMP_ENABLED) != 0;
		Out.Type = L.type;
		Out.Color = FLinearColor(L.color[0], L.color[1], L.color[2], L.color[3]);
		Out.Intensity = L.intensity;
		Out.Range = L.range;
		Out.SpotAngle = L.spot_angle;
	}
	const kspcore_material_color* Colour = nullptr;
	const size_t ColourCount = kspcore_material_colors(Handle, &Colour);
	ColorView.Reserve(int32(ColourCount));
	for (size_t I = 0; I < ColourCount; ++I)
	{
		const kspcore_material_color& C = Colour[I];
		FKspMaterialColor& Out = ColorView.AddDefaulted_GetRef();
		Out.PartId = C.part_id;
		Out.Node = C.node;
		Out.bBlock = (C.flags & KSPCORE_MATERIAL_COLOR_BLOCK) != 0;
		Out.Property = FName(UTF8_TO_TCHAR(C.property));
		Out.Color = FLinearColor(C.color[0], C.color[1], C.color[2], C.color[3]);
	}
	BodyView.Reserve(Snap->body_count);
	for (uint32 I = 0; I < Snap->body_count; ++I)
	{
		const kspcore_body_state& B = Snap->bodies[I];
		FKspBodyState& Out = BodyView.AddDefaulted_GetRef();
		Out.Id = B.id;
		Out.Flags = B.flags;
		Out.PlanetFade = B.planet_fade;
		Out.Position = PositionToUe(B.position);
		Out.Rotation = FKspAxis::RotationToUe(FQuat(B.rotation[0], B.rotation[1], B.rotation[2], B.rotation[3])).GetNormalized();
		Out.Radius = B.radius;
	}
	ConvertQuads(Snap->quads_added, Snap->quads_added_count, Snap->quads_removed, Snap->quads_removed_count, QuadAddedView, QuadRemovedView);
	OceanView = FKspOceanState();
	if (const kspcore_ocean_view* Sea = kspcore_ocean(Handle))
	{
		OceanView.bPresent = Sea->present != 0;
		OceanView.BodyId = Sea->body_id;
		OceanView.PlanetOpacity = Sea->active != 0 ? Sea->planet_opacity : 1.0f;
		OceanView.Radius = Sea->radius * FKspAxis::CmPerMetre;
		ConvertQuads(Sea->quads_added, Sea->quads_added_count, Sea->quads_removed, Sea->quads_removed_count, OceanAddedView, OceanRemovedView);
	}
	EventView.Reserve(Snap->event_count);
	for (uint32 I = 0; I < Snap->event_count; ++I)
	{
		const kspcore_event& E = Snap->events[I];
		FKspEvent& Out = EventView.AddDefaulted_GetRef();
		Out.Kind = E.kind;
		Out.A = E.a;
		Out.B = E.b;
		Out.Id = E.id;
		FMemory::Memcpy(Out.D, E.d, sizeof(Out.D));
	}
}

const FKspVesselState* FKspSim::ActiveVessel() const
{
	return VesselView.FindByPredicate([](const FKspVesselState& V) { return (V.Flags & KspVesselFlag::Active) != 0; });
}

uint64 FKspSim::SnapshotHash() const
{
	if (!Handle)
	{
		return 0;
	}
	FKspFpGuard Guard;
	const kspcore_snapshot_view* Snap = kspcore_snapshot(Handle);
	return Snap ? kspcore_snapshot_hash(Snap) : 0;
}

void FKspSim::ReadFairingPanels(const TSet<uint32>& Known, TArray<FKspFairingPanel>& Out) const
{
	Out.Reset();
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_fairing_panel* Panels = nullptr;
	const size_t Count = kspcore_fairing_panels(Handle, &Panels);
	Out.Reserve(int32(Count));
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_fairing_panel& P = Panels[I];
		FKspFairingPanel& Panel = Out.AddDefaulted_GetRef();
		Panel.Id = P.id;
		Panel.PartId = P.part_id;
		Panel.bFlying = (P.flags & KSPCORE_FAIRING_FLYING) != 0;
		Panel.bCap = (P.flags & KSPCORE_FAIRING_CAP) != 0;
		Panel.Position = PositionToUe(P.position);
		Panel.Rotation = FKspAxis::RotationToUe(FQuat(P.rotation[0], P.rotation[1], P.rotation[2], P.rotation[3])).GetNormalized();
		Panel.Texture = UTF8_TO_TCHAR(P.texture);
		Panel.NormalMap = UTF8_TO_TCHAR(P.normal_map);
		Panel.Shader = UTF8_TO_TCHAR(P.shader);
		Panel.SpecularMap = UTF8_TO_TCHAR(P.specular_map);
		Panel.Parameters = UTF8_TO_TCHAR(P.parameters);
		if (Known.Contains(P.id))
		{
			continue;
		}
		Panel.bHasMesh = true;
		const int32 Vertices = int32(P.vertex_count);
		Panel.Vertices.SetNumUninitialized(Vertices);
		Panel.Normals.SetNumUninitialized(Vertices);
		Panel.Uv.SetNumUninitialized(Vertices);
		for (int32 V = 0; V < Vertices; ++V)
		{
			const float* At = P.positions + 3 * V;
			Panel.Vertices[V] = FKspAxis::PositionToUe(FVector(At[0], At[1], At[2]));
			const float* N = P.normals ? P.normals + 3 * V : nullptr;
			Panel.Normals[V] = N ? FKspAxis::DirectionToUe(FVector(N[0], N[1], N[2])) : FVector::UpVector;
			Panel.Uv[V] = P.uvs ? FVector2D(P.uvs[2 * V], P.uvs[2 * V + 1]) : FVector2D::ZeroVector;
		}
		// the winding of the part meshes (FKspModels): Unity's triangle with two corners swapped
		Panel.Indices.Reserve(int32(P.index_count));
		for (uint32 T = 0; T + 2 < P.index_count; T += 3)
		{
			Panel.Indices.Add(P.indices[T]);
			Panel.Indices.Add(P.indices[T + 2]);
			Panel.Indices.Add(P.indices[T + 1]);
		}
	}
}

void FKspSim::GetPartColliders(uint32 PartId, TArray<FKspColliderProxy>& Out) const
{
	Out.Reset();
	if (!Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	TArray<kspcore_collider_proxy> Raw;
	Raw.SetNumUninitialized(int32(kspcore_part_collider_proxies(Handle, PartId, nullptr, 0)));
	Raw.SetNum(FMath::Min(Raw.Num(), int32(kspcore_part_collider_proxies(Handle, PartId, Raw.GetData(), Raw.Num()))));
	Out.Reserve(Raw.Num());
	for (const kspcore_collider_proxy& C : Raw)
	{
		FKspColliderProxy& P = Out.AddDefaulted_GetRef();
		P.Kind = FKspColliderProxy::EKind(C.kind);
		P.Frame = FTransform(RotationToUe(C.rotation), PositionToUe(C.center));
		// half extents are sizes along the collider frame's axes: axis map and unit scale, no sign
		P.HalfExtents = PositionToUe(C.half_extents);
		P.Radius = C.radius * FKspAxis::CmPerMetre;
		P.HalfHeight = C.half_height * FKspAxis::CmPerMetre;
		P.HullPoints.Reserve(C.hull_point_count);
		for (uint32 I = 0; I < C.hull_point_count; ++I)
		{
			P.HullPoints.Add(PositionToUe(C.hull_points + 3 * I));
		}
	}
}
