#include "KspSimSubsystem.h"
#include "KspSpaceObjects.h"
#include "KspCommNet.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "KspSettings.h"
#include "KspSceneryView.h"

#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "KspCamera.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspEffectsView.h"
#include "KspEvaHost.h"
#include "KspEvaView.h"
#include "KspFx.h"
#include "KspMapValues.h"
#include "KspAirFxView.h"
#include "KspFireworkView.h"
#include "KspMapExtras.h"
#include "KspMapView.h"
#include "KspInteriorHost.h"
#include "KspPanelsHost.h"
#include "KspTutorialHost.h"
#include "KspPartAssets.h"
#include "KspPartExtras.h"
#include "KspPartWindowHost.h"
#include "KspToolsHost.h"
#include "KspScreenLayers.h"
#include "KspCareerShell.h"
#include "KspScatterView.h"
#include "KspSceneDirector.h"
#include "KspShell.h"
#include "KspSceneLight.h"
#include "KspSkyView.h"
#include "KspSkyAssets.h"
#include "KspSurfaceMaterials.h"
#include "KspTerrainView.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "KspView.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ShaderCompiler.h"
#include "UnrealClient.h"


static TAutoConsoleVariable<int32> CVarKspMapCaptions(TEXT("ksp.MapCaptions"), 0,
	TEXT("Show every map node's caption (KSP shows the hovered and the pinned ones)."));
static TAutoConsoleVariable<int32> CVarKspHud(TEXT("ksp.Hud"), 1, TEXT("Show the flight HUD."));

static TAutoConsoleVariable<int32> CVarKspSky(TEXT("ksp.Sky"), 1,
	TEXT("The sky of the extracted game assets (scaled bodies, skybox, atmosphere). 0: the sunlight only. Read when a scene is built."));

static TAutoConsoleVariable<int32> CVarKspAeroFxDepth(TEXT("ksp.AeroFxDepth"), 1,
	TEXT("Keep the reentry flames off what the ship upstream covers (a depth picture of the ship from upstream, every frame the flames show)."));

static TAutoConsoleVariable<int32> CVarKspScenery(TEXT("ksp.Scenery"), 1, TEXT("Draw the Kerbal Space Center from the extracted game assets."));

static TAutoConsoleVariable<int32> CVarKspSpaceCenterGround(TEXT("ksp.SpaceCenterGround"), 1,
	TEXT("The ground, the sea and the trees around the space center in its scene, as in KSP. 0: only the space center itself. Read when a scene is loaded."));

static TAutoConsoleVariable<float> CVarKspScatter(TEXT("ksp.Scatter"), -1.0f,
	TEXT("Trees, grass and rocks on the terrain. -1: as the game's setting PLANET_SCATTER says (off by default, as in KSP); 0: off; up to 1: on with this ")
	TEXT("density (PLANET_SCATTER_FACTOR, KSP's default is 0.5). Read when a flight scene starts."));

static TAutoConsoleVariable<int32> CVarKspDrawColliderProxies(TEXT("ksp.DrawColliderProxies"), 0,
	TEXT("Draw the collider proxies of every loaded part as a debug overlay (a part without a readable model always shows them)."));

void FKspSimTickFunction::ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	if (Target)
	{
		Target->RunFrame(Target->FixedFrameDt.Get(double(DeltaTime)));
	}
}

bool UKspSimSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// one sim per process, in the game world; play-in-editor with two worlds is not supported (DESIGN 1.3 "Lifetime")
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

FKspGameConfig UKspSimSubsystem::DefaultGameConfig()
{
	const FString Repo = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("..")));
	FKspGameConfig Config;
	Config.GameRoot = FPaths::Combine(Repo, TEXT("decompiled"), TEXT("KSP-dev"));
	FParse::Value(FCommandLine::Get(), TEXT("KspGameRoot="), Config.GameRoot);
	Config.DataDir = FPaths::Combine(Repo, TEXT("core"), TEXT("data"));
	const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
	if (FPaths::DirectoryExists(Extraction))
	{
		Config.ExtractionRoot = Extraction;
	}
	Config.SavesDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("saves")));
	Config.PqsHeightThreads = 2;   // DESIGN 1.4: bit-identical results with any worker count
	return Config;
}

void UKspSimSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	float Density = 0.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("KspScatter="), Density))
	{
		CVarKspScatter->Set(Density, ECVF_SetByCommandline);
	}
	// the shot and key switches apply to every session (the editor's too, KspSceneDirector)
	FParse::Value(FCommandLine::Get(), TEXT("KspShot="), ShotFile);
	FString Keys;
	if (FParse::Value(FCommandLine::Get(), TEXT("KspKeys="), Keys, false))
	{
		TArray<FString> Entries;
		Keys.ParseIntoArray(Entries, TEXT(","));
		for (const FString& Entry : Entries)
		{
			FString Frame, Name;
			const FKey Key = Entry.Split(TEXT(":"), &Frame, &Name) ? FKey(*Name) : FKey();
			if (Key.IsValid())
			{
				ScriptedKeys.Emplace(FCString::Atoi64(*Frame), Key);
			}
			else
			{
				UE_LOG(LogKspShell, Error, TEXT("-KspKeys: '%s' is not <frame>:<Unreal key name>"), *Entry);
			}
		}
	}
	FString Frames;
	if (FParse::Value(FCommandLine::Get(), TEXT("KspShotFrame="), Frames, false))
	{
		TArray<FString> Entries;
		Frames.ParseIntoArray(Entries, TEXT(";"));
		ShotFrames.Reset();
		for (const FString& Entry : Entries)
		{
			ShotFrames.Add(FCString::Atoi64(*Entry));
		}
		if (ShotFrames.IsEmpty())
		{
			ShotFrames.Add(300);
		}
	}
	FString Craft;
	if (!FParse::Value(FCommandLine::Get(), TEXT("KspLaunch="), Craft))
	{
		return;
	}
	FKspGameConfig Config = DefaultGameConfig();
	FParse::Value(FCommandLine::Get(), TEXT("KspReducedModels="), Config.ReducedModelDir);
	if (FPaths::IsRelative(Craft))
	{
		Craft = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), Craft));
	}
	FString Site = TEXT("LaunchPad");
	FParse::Value(FCommandLine::Get(), TEXT("KspSite="), Site);
	FString Error;
	if (!StartSandboxFlight(Config, TEXT("slice"), Craft, Site, Error))
	{
		UE_LOG(LogKspShell, Error, TEXT("-KspLaunch failed: %s"), *Error);
		return;
	}
}

void UKspSimSubsystem::Deinitialize()
{
	StopSim();
	Super::Deinitialize();
}

bool UKspSimSubsystem::StartSandboxFlight(const FKspGameConfig& Config, const FString& SaveName, const FString& CraftPath, const FString& LaunchSite,
	FString& OutError)
{
	if (!StartSim(Config, OutError))
	{
		return false;
	}
	if (!Sim->NewSandboxGame(SaveName) || !Sim->LaunchCraft(CraftPath, LaunchSite))
	{
		OutError = FKspSim::LastError();
		StopSim();
		return false;
	}
	UE_LOG(LogKspShell, Log, TEXT("sandbox flight: %s from %s"), *CraftPath, *LaunchSite);
	return true;
}

bool UKspSimSubsystem::StartSim(const FKspGameConfig& Config, FString& OutError)
{
	StopSim();
	if (!FKspGame::Init(Config, OutError))
	{
		return false;
	}
	// the shell's own settings.cfg, before the first game: the settings and key bindings of the last session. A first start takes over what the
	// game's folder has, which is only read
	const FString Settings = GetSettingsFile();
	const FString GameSettingsFile = FPaths::Combine(Config.GameRoot, TEXT("settings.cfg"));
	if (!FPaths::FileExists(Settings) && FPaths::FileExists(GameSettingsFile))
	{
		IFileManager::Get().Copy(*Settings, *GameSettingsFile);
	}
	if (!FKspSettings::UseFile(Settings))
	{
		OutError = FKspSim::LastError();
		return false;
	}
	Sim = MakeUnique<FKspSim>();
	if (!Sim->IsValid())
	{
		OutError = FKspSim::LastError();
		Sim.Reset();
		MapOverlay = FKspMapOverlay();
		return false;
	}
	// CommNet's ground stations are game data (core/tools/wp39c/extract_commnet_homes.py); without them core runs no network
	{
		const FString Stations = FPaths::Combine(FKspGame::GetConfig().ExtractionRoot, TEXT("commnet"), TEXT("commnet_stations.cfg"));
		FString Text;
		if (!FKspGame::GetConfig().ExtractionRoot.IsEmpty() && FFileHelper::LoadFileToString(Text, *Stations))
		{
			Sim->SetCommStations(Text);
		}
	}
	FrameCount = 0;
	CoreSeconds = 0.0;
	ReanchorSeconds = 0.0;
	NodeSeconds = 0.0;
	StartSeconds = FPlatformTime::Seconds();
	Anchor.Reset();
	ColliderCache.Reset();
	bHold = false;
	PartWindow = MakeShared<FKspPartWindowHost>();
	ToolsHost = MakeShared<FKspToolsHost>();
	PartWindow->Extra = [this](uint32 PartId) { return ToolsHost ? ToolsHost->PartInventory(PartId) : TSharedPtr<SWidget>(); };
	EvaHost = MakeShared<FKspEvaHost>();
	PanelsHost = MakeShared<FKspPanelsHost>();
	InteriorHost = MakeShared<FKspInteriorHost>();
	PanelsHost->Interior = InteriorHost.Get();
	Tutorial = MakeShared<FKspTutorialHost>();

	// the input device sees keys and mouse before any widget, while this process has a window
	InputDevice = MakeShared<FKspInputDevice>();
	bHadFocus = true;
	if (FApp::CanEverRender() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().RegisterInputPreProcessor(InputDevice);
	}

	TickFunction.Target = this;
	TickFunction.TickGroup = TG_PrePhysics;
	TickFunction.bCanEverTick = true;
	TickFunction.bStartWithTickEnabled = true;
	TickFunction.RegisterTickFunction(GetWorld()->PersistentLevel);
	UE_LOG(LogKspShell, Log, TEXT("sim started"));
	return true;
}

FString UKspSimSubsystem::GetSettingsFile() const
{
	return FPaths::Combine(FPaths::GetPath(FKspGame::GetConfig().SavesDir), TEXT("settings.cfg"));
}

void UKspSimSubsystem::ApplyStartupSettings()
{
	if (!Sim)
	{
		return;
	}
	// core reads settings.cfg when its game host comes up: the pause menu's screen, opened and closed at once, brings it up without a game
	FKspSettingsParams Params;
	Params.bMini = true;
	Params.SettingsFile = GetSettingsFile();
	Params.Screen = FIntPoint(1280, 720);
	if (!FKspSettings::Open(*Sim, Params))
	{
		UE_LOG(LogKspShell, Error, TEXT("settings: not read: %s"), *FKspSim::LastError());
		return;
	}
	FKspSettings::Close(*Sim);
	// the window stays as the command line made it, and as it is while the player has never applied a setting
	const TCHAR* CommandLine = FCommandLine::Get();
	FString Ignored;
	const bool bWindowGiven = FParse::Value(CommandLine, TEXT("ResX="), Ignored) || FParse::Param(CommandLine, TEXT("windowed")) ||
		FParse::Param(CommandLine, TEXT("fullscreen"));
	EngineSettings.ApplyAll(!bWindowGiven && FPaths::FileExists(GetSettingsFile()));
}

void UKspSimSubsystem::PumpCapturedInput()
{
	FKspInputFrame Input;
	if (InputCapture && InputDevice && (InputSource ? InputSource(Input) : DefaultInput(Input)))
	{
		InputCapture(Input);
	}
}

void UKspSimSubsystem::ReleaseSceneViews(bool bAll)
{
	if (bAll)
	{
		RemoveMap();
		Map.Reset();   // KSP builds the map view anew with the flight scene
		RemoveHud();
		if (Camera)
		{
			Camera->Destroy();
			Camera = nullptr;
		}
		bCursorLocked = false;
		LoggedCameraMode = -1;
		bLoggedMapView = false;
	}
	if (PartWindow)
	{
		PartWindow->Close();
	}
	if (ToolsHost)
	{
		ToolsHost->Close();
	}
	if (EvaHost)
	{
		EvaHost->Close();
	}
	if (PanelsHost)
	{
		PanelsHost->Close();
	}
	if (InteriorHost)
	{
		InteriorHost->Close();
	}
	if (Tutorial)
	{
		Tutorial->Close();
	}
	Anchor.Reset();
	ColliderCache.Reset();
	if (Eva)
	{
		Eva->Reset();
	}
	DestroyPartActors();
	if (Terrain)
	{
		Terrain->Clear();
	}
	if (Ocean)
	{
		Ocean->Clear();
	}
	if (Scatter)
	{
		Scatter->Clear();
	}
	if (Sky)
	{
		Sky->Clear();
		Sky = nullptr;
	}
	if (SceneLight)
	{
		SceneLight->Clear();
		SceneLight = nullptr;
	}
	if (Effects)
	{
		Effects->Reset();   // plumes and sounds of the old scene
		if (AirFx)
		{
			AirFx->Reset();
		}
		if (Fireworks)
		{
			Fireworks->Reset();
		}
	}
	if (Scenery)
	{
		Scenery->Unload();
		Scenery = nullptr;
	}
}

bool UKspSimSubsystem::CompleteSceneLoad(int32 Scene)
{
	PrepareSurface();
	if (!Sim->SceneLoaded(Scene))
	{
		UE_LOG(LogKspShell, Error, TEXT("kspcore_scene_loaded(%d) failed: %s"), Scene, *FKspSim::LastError());
		StopSim();
		return false;
	}
	Place();
	return true;
}

void UKspSimSubsystem::StopSim()
{
	if (!Sim)
	{
		return;
	}
	TickFunction.UnRegisterTickFunction();
	if (const FKspVesselState* Active = Sim->ActiveVessel())
	{
		UE_LOG(LogKspShell, Log, TEXT("active vessel at the end: altitude %.1f m, surface speed %.1f m/s, vertical speed %.1f m/s, %u parts, situation %d, UT %.2f"),
			Active->Altitude, Active->SurfaceSpeed, Active->VerticalSpeed, Active->PartCount, Active->Situation, Sim->FrameState().Ut);
	}
	if (InputDevice && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputDevice);
	}
	InputDevice.Reset();
	PartWindow.Reset();
	ToolsHost.Reset();
	EvaHost.Reset();
	PanelsHost.Reset();
	InteriorHost.Reset();
	Tutorial.Reset();
	RemoveMap();
	Map.Reset();
	RemoveHud();
	if (Eva)
	{
		Eva->Reset();
		Eva = nullptr;
	}
	DestroyPartActors();
	if (Camera)
	{
		Camera->Destroy();
		Camera = nullptr;
	}
	bCursorLocked = false;
	LoggedCameraMode = -1;
	bLoggedMapView = false;
	if (PartAssets)
	{
		UE_LOG(LogKspShell, Log, TEXT("part assets: %s"), *PartAssets->DescribeStats());
	}
	if (Terrain)
	{
		UE_LOG(LogKspShell, Log, TEXT("terrain: %s"), *Terrain->DescribeStats());
		Terrain->Clear();
	}
	if (Ocean)
	{
		UE_LOG(LogKspShell, Log, TEXT("ocean: %s"), *Ocean->DescribeStats());
		Ocean->Clear();
	}
	if (Scatter)
	{
		UE_LOG(LogKspShell, Log, TEXT("scatter: %s"), *Scatter->DescribeStats());
		Scatter->Clear();
		Scatter = nullptr;
	}
	if (Sky)
	{
		Sky->Clear();
		Sky = nullptr;
	}
	if (SceneLight)
	{
		SceneLight->Clear();
		SceneLight = nullptr;
	}
	if (Effects)
	{
		UE_LOG(LogKspShell, Log, TEXT("effects: %d missing asset(s), %d one-shot(s)"), Effects->GetMissingCount(), Effects->GetOneShotCount());
		Effects->Reset();
		Effects = nullptr;
		if (AirFx)
		{
			AirFx->Reset();
			AirFx = nullptr;
		}
		if (Fireworks)
		{
			Fireworks->Reset();
			Fireworks = nullptr;
		}
	}
	if (Scenery)
	{
		Scenery->Unload();
		Scenery = nullptr;
	}
	Sim.Reset();
	MapOverlay = FKspMapOverlay();
	UE_LOG(LogKspShell, Log, TEXT("sim stopped: %lld frames, core %.3f ms per frame, render anchor moved %d time(s), %.3f ms in the frames it moved"), FrameCount,
		FrameCount > 0 ? 1000.0 * CoreSeconds / double(FrameCount) : 0.0, Anchor.MoveCount, 1000.0 * ReanchorSeconds);
	UE_LOG(LogKspShell, Log, TEXT("part node states: %.4f ms per frame"), FrameCount > 0 ? 1000.0 * NodeSeconds / double(FrameCount) : 0.0);
}

bool UKspSimSubsystem::DefaultInput(FKspInputFrame& Input)
{
	FIntPoint Size(1280, 720);
	FVector2D Mouse(0.0, 720.0);
	bool bFocus = true, bUiHover = false;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		Size = GEngine->GameViewport->Viewport->GetSizeXY();
		GEngine->GameViewport->GetMousePosition(Mouse);
		if (FSlateApplication::IsInitialized())
		{
			bFocus = FSlateApplication::Get().IsActive();
		}
	}
	if (PointerOverride.IsSet())
	{
		Mouse = PointerOverride.GetValue();
		bFocus = true;
	}
	// the pointer is over shell UI: core locks the ship controls while it is (the HUD, and the map's maneuver gizmo and menu). A scripted session
	// (-KspKeys) has no pointer: wherever the desktop's cursor happens to rest must not lock its keys
	bUiHover = ScriptedKeys.IsEmpty() && ((Hud && Hud->IsPointerOverUi()) || (Map && bMapInViewport && Map->HasMouseFocus()) ||
		(PartWindow && PartWindow->IsPointerOver()) || (ToolsHost && ToolsHost->IsPointerOver()) || (EvaHost && EvaHost->IsPointerOver()) || (PanelsHost && PanelsHost->IsPointerOver()) || (Tutorial && Tutorial->IsPointerOver()) || (SceneView && SceneView->IsPointerOverUi()));
	if (ScriptedKeys.IsEmpty() && !SceneView)
	{
		// a flight has no scene view, but the director's full-screen pause menu and the career shell's science dialog lie over it
		const UKspSceneDirector* Director = GetWorld()->GetSubsystem<UKspSceneDirector>();
		bUiHover |= Director && (Director->GetMenu().IsValid() || Director->IsSettingsOpen() || Director->GetTraining() ||
			(Director->GetCareer() && Director->GetCareer()->IsPointerOverUi()));
	}
	if (bHadFocus && !bFocus)
	{
		InputDevice->ReleaseAll();   // no key-up reaches a window without focus
	}
	bHadFocus = bFocus;
	TArray<int32, TInlineAllocator<2>> Modifier;
	if (FKspSettings::KeyCodes(TEXT("MODIFIER_KEY"), Modifier))
	{
		InputDevice->SetModifierKeys(Modifier);
	}
	InputDevice->TakeFrame(Input, Size, Mouse, bFocus, bUiHover, float(FPlatformTime::Seconds() - StartSeconds));
	return true;
}

void UKspSimSubsystem::RunFrame(double DtReal)
{
	FrameDt = DtReal;
	if (!Sim || bHold)
	{
		return;
	}
	// scripted keys of the command-line session go the way real ones do: through Slate to the input device
	if (!ScriptedKeys.IsEmpty() && FSlateApplication::IsInitialized())
	{
		for (const TPair<int64, FKey>& Scripted : ScriptedKeys)
		{
			const FKeyEvent Event(Scripted.Value, FModifierKeysState(), 0, false, 0, 0);
			if (Scripted.Value == EKeys::MouseScrollUp || Scripted.Value == EKeys::MouseScrollDown)
			{
				if (Scripted.Key == FrameCount && InputDevice)
				{
					InputDevice->MouseWheel(Scripted.Value == EKeys::MouseScrollUp ? 1.0f : -1.0f);
				}
			}
			else if (Scripted.Key == FrameCount)
			{
				FSlateApplication::Get().ProcessKeyDownEvent(Event);
			}
			else if (Scripted.Key + 5 == FrameCount)
			{
				FSlateApplication::Get().ProcessKeyUpEvent(Event);
			}
		}
	}
	const double T0 = FPlatformTime::Seconds();
	FKspInputFrame Input;
	if (InputSource ? InputSource(Input) : DefaultInput(Input))
	{
		// Application.runInBackground (GameSettings.cs:2035)
		if (!EngineSettings.bSimulateInBackground && !Input.bHasFocus)
		{
			return;
		}
		if (InputCapture && InputCapture(Input))
		{
			FKspInputFrame None;
			None.MousePosition = Input.MousePosition;
			None.ScreenWidth = Input.ScreenWidth;
			None.ScreenHeight = Input.ScreenHeight;
			None.bHasFocus = Input.bHasFocus;
			None.bUiHoverLock = true;
			None.RealTimeSinceStartup = Input.RealTimeSinceStartup;
			Input = None;
		}
		Sim->SetInput(Input);
		if (SceneView)
		{
			SceneView->BeforeFrame(Input, DtReal);
		}
		else
		{
			CycleMapFocus(Input);
			// while core's action group editor is open a click selects a part for it, not a part window
			if (PanelsHost->IsEditorOpen())
			{
				PanelsHost->HandleInput(Input, *Sim);
			}
			else
			{
				// inside, the mouse is the cockpit's (WP-UE-66): no part windows (KSP hides them there)
				if (!InteriorHost->HandleInput(Input, *Sim) && !InteriorHost->IsInside())
				{
					PartWindow->HandleInput(Input, *Sim);
				}
				EvaHost->HandleInput(Input, *Sim);
			}
		}
	}
	if (!Sim->Frame(DtReal))
	{
		UE_LOG(LogKspShell, Error, TEXT("kspcore_frame failed at frame %lld: %s"), FrameCount, *FKspSim::LastError());
		StopSim();
		return;
	}
	CoreSeconds += FPlatformTime::Seconds() - T0;
	++FrameCount;

	// Scene loads: the scene director takes them over (WP-UE-17); without one there is nothing to build and the scene is ready at once
	int32 RequestedScene = -1;
	for (const FKspEvent& Event : Sim->Events())
	{
		if (Event.Kind == KspEvent::SceneLoadRequested)
		{
			RequestedScene = Event.A;
		}
	}
	if (RequestedScene >= 0 && !(SceneLoadHandler && SceneLoadHandler(RequestedScene)))
	{
		ReleaseSceneViews(false);
		PrepareSurface();
		if (!Sim->SceneLoaded(RequestedScene))
		{
			UE_LOG(LogKspShell, Error, TEXT("kspcore_scene_loaded(%d) failed: %s"), RequestedScene, *FKspSim::LastError());
			StopSim();
			return;
		}
	}
	Place();

	if (!ShotFile.IsEmpty())
	{
		// the shot waits for the shader compiler: a material draws as the engine's grey default until its shaders exist
		if (ShotFrames.IsValidIndex(NextShot) && FrameCount >= ShotFrames[NextShot] && (ShotTakenFrame < 0 || FrameCount > ShotTakenFrame + 5) &&
			!(GShaderCompilingManager && GShaderCompilingManager->IsCompiling()))
		{
			const FString Name = ShotFrames.Num() == 1 ? ShotFile
				: FPaths::Combine(FPaths::GetPath(ShotFile), FString::Printf(TEXT("%s_%lld.png"), *FPaths::GetBaseFilename(ShotFile), ShotFrames[NextShot]));
			FScreenshotRequest::RequestScreenshot(Name, true, false);
			ShotTakenFrame = FrameCount;
			++NextShot;
		}
		else if (NextShot == ShotFrames.Num() && FrameCount == ShotTakenFrame + 30)
		{
			FPlatformMisc::RequestExit(false, TEXT("KspShot"));
		}
	}
}

FString UKspSimSubsystem::SurfaceBodyName(int32 BodyId)
{
	if (!SurfaceAssets)
	{
		SurfaceAssets = NewObject<UKspSkyAssets>(this);
		SurfaceAssets->Load(FKspGame::GetConfig().ExtractionRoot, FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."))));
	}
	const FKspScaledBodyAsset* Body = SurfaceAssets->Bodies().FindByPredicate([BodyId](const FKspScaledBodyAsset& B) { return B.FlightGlobalsIndex == BodyId; });
	return Body ? Body->Name : FString();
}

void UKspSimSubsystem::ApplyTerrain()
{
	if (!Terrain)
	{
		Terrain = NewObject<UKspTerrainView>(this);
	}
	const TConstArrayView<FKspTerrainQuad> Added = Sim->QuadsAdded();
	const FString Root = FKspGame::GetConfig().ExtractionRoot;
	if (!Added.IsEmpty() && Added[0].BodyId != GroundMaterialBody && !Root.IsEmpty())
	{
		GroundMaterialBody = Added[0].BodyId;
		const FString BodyName = SurfaceBodyName(GroundMaterialBody);
		UMaterialInstanceDynamic* Ground = BodyName.IsEmpty() ? nullptr : KspSurface::CreateGround(Terrain, SurfaceAssets, Root, BodyName);
		Terrain->UseMaterial(Ground);
		bGroundHasTextures = Ground != nullptr;
	}
	Terrain->Apply(GetWorld(), Added, Sim->QuadsRemoved());
}

void UKspSimSubsystem::ApplyOcean()
{
	const FKspOceanState& State = Sim->Ocean();
	if (State.bPresent && State.BodyId != OceanMaterialBody)
	{
		if (Ocean)
		{
			Ocean->Clear();
		}
		Ocean = NewObject<UKspTerrainView>(this);
		const FString BodyName = SurfaceBodyName(State.BodyId);   // core has no ocean without the extraction
		UMaterialInstanceDynamic* Water = KspSurface::CreateOcean(Ocean, SurfaceAssets, FKspGame::GetConfig().ExtractionRoot, BodyName);
		Ocean->UseMaterial(Water, -10);
		bOceanHasMaterial = Water != nullptr;
		OceanMaterialBody = State.BodyId;
	}
	if (Ocean && bOceanHasMaterial)
	{
		Ocean->Apply(GetWorld(), Sim->OceanAdded(), Sim->OceanRemoved());
	}
}

void UKspSimSubsystem::PrepareSurface()
{
	// before the scene is loaded, so that the space center's ground is built behind the loading screen
	Sim->EnableSpaceCenterTerrain(IsPresenting() && CVarKspSpaceCenterGround.GetValueOnGameThread() != 0);
	const float Density = CVarKspScatter.GetValueOnGameThread();
	if (Density >= 0.0f)
	{
		FKspGame::SetSetting(TEXT("PLANET_SCATTER"), Density > 0.0f ? TEXT("True") : TEXT("False"));
		if (Density > 0.0f)
		{
			FKspGame::SetSetting(TEXT("PLANET_SCATTER_FACTOR"), FString::SanitizeFloat(FMath::Min(Density, 1.0f)));
		}
	}
}

void UKspSimSubsystem::ApplyScatter()
{
	const FKspScatterState& State = Sim->Scatter();
	if (State.bPresent && (!Scatter || Scatter->GetBodyId() != State.BodyId))
	{
		if (!Scatter)
		{
			Scatter = NewObject<UKspScatterView>(this);
		}
		const FString BodyName = SurfaceBodyName(State.BodyId);
		Scatter->Setup(SurfaceAssets, FKspGame::GetConfig().ExtractionRoot, BodyName, State);
	}
	if (Scatter)
	{
		Scatter->Apply(GetWorld(), Sim->ScatterAdded(), Sim->ScatterRemoved());
	}
}

bool UKspSimSubsystem::IsPresenting() const
{
	return PresentOverride.Get(FApp::CanEverRender());
}

UKspPartAssets& UKspSimSubsystem::EnsurePartAssets()
{
	if (!PartAssets)
	{
		PartAssets = NewObject<UKspPartAssets>(this);
	}
	return *PartAssets;
}

void UKspSimSubsystem::PlaceEditorParts()
{
	Anchor.Reset();   // Unity world positions of the building: the origin is the floor
	UpdatePartActors();
	DrawColliderProxies();
}

void UKspSimSubsystem::Place()
{
	const bool bPresent = IsPresenting();
	if (bPresent)
	{
		// the terrain stream is delivered once: taken every frame, whether or not there is a vessel to look at or a screen to draw it
		// (the space center's ground comes with the scene's first frame, before the career screens are up)
		ApplyTerrain();
		ApplyOcean();
		ApplyScatter();
	}
	if (SceneView)
	{
		SceneView->Place();
		if (bPresent && Tutorial)
		{
			// a lesson starts at the space center and goes on in the editor
			Tutorial->SetLayer(KspScreenLayer::SceneLesson);
			Tutorial->Update(GetWorld(), *Sim, EnsureHudAssets(), EnsurePartAssets(), FrameDt);
		}
		return;
	}
	const FKspVesselState* Active = Sim->ActiveVessel();
	const FKspCameraState& View = Sim->Camera();
	if (!Active && !View.bValid)
	{
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	// the focus is the flight camera (core keeps its last pose while the map is shown); before there is one, the active vessel
	const bool bMoved = Anchor.Update(View.bValid ? View.Position : Active->Com, Sim->FrameState().FrameChangeSerial);
	if (bPresent)
	{
		// the flight-scale scene is not in scaled space: hidden in map view
		const bool bMap = View.bValid && View.bMapValid;
		Terrain->Place(Anchor, Sim->Bodies());
		UpdatePartActors();
		UpdateSky();
		UpdateEva();
		Terrain->SetHidden(bMap || Sky->HidesTerrain());
		if (Ocean)
		{
			Ocean->Place(Anchor, Sim->Bodies());
			Ocean->SetHidden(bMap || Sky->HidesTerrain() || Sim->Ocean().PlanetOpacity >= 1.0f);
		}
		if (Scatter)
		{
			Scatter->Place(Anchor, Sim->Bodies());
			Scatter->SetHidden(bMap || Sky->HidesTerrain());
		}
		UpdateScenery(bMap || Sky->HidesTerrain());
		if (!bMap)
		{
			DrawColliderProxies();
		}
	}
	UpdateCamera();
	if (bPresent)
	{
		UpdateEffects();
		UpdateMap();
		const double HudStart = FPlatformTime::Seconds();
		UpdateHud();
		HudSeconds += FPlatformTime::Seconds() - HudStart;
		// before the part windows: their inventory grids are this host's (not behind the action group editor, and not without the HUD)
		ToolsHost->Update({ GetWorld(), Sim.Get(), Hud && !PanelsHost->IsEditorOpen() ? HudAssets : TSharedPtr<FKspHudAssets>(), &EnsurePartAssets(), EvaHost.Get() });
		PartWindow->Update(GetWorld(), *Sim, Hud && !InteriorHost->IsInside() ? &Hud->GetAssets() : nullptr);
	}
	if (bMoved && Active)
	{
		const double Seconds = FPlatformTime::Seconds() - T0;
		ReanchorSeconds += Seconds;
		UE_LOG(LogKspShell, Log, TEXT("render anchor moved (%d): frame %lld, altitude %.0f m, placement of that frame %.3f ms"), Anchor.MoveCount, FrameCount,
			Active->Altitude, 1000.0 * Seconds);
	}
}

void UKspSimSubsystem::UpdateScenery(bool bHidden)
{
	if (CVarKspScenery.GetValueOnGameThread() == 0)
	{
		if (Scenery)
		{
			Scenery->Unload();
		}
		return;
	}
	if (!Scenery)
	{
		Scenery = NewObject<UKspSceneryView>(this);
		Scenery->Init(GetWorld(), FKspGame::GetConfig().ExtractionRoot, FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."))));
	}
	const FKspCameraState& View = Sim->Camera();
	const FKspVesselState* Active = Sim->ActiveVessel();
	const FVector Focus = Anchor.ToWorld(View.bValid ? View.Position : (Active ? Active->Com : FVector::ZeroVector));
	Scenery->Update(Anchor, Sim->Bodies(), Focus, bHidden);
}

void UKspSimSubsystem::DrawColliderProxies()
{
#if ENABLE_DRAW_DEBUG
	const bool bAll = CVarKspDrawColliderProxies.GetValueOnGameThread() != 0;
	if (!bAll && PartsWithoutModel.IsEmpty())
	{
		return;
	}
	const UWorld* World = GetWorld();
	const FColor Color(90, 220, 255);
	for (const FKspPartState& Part : Sim->Parts())
	{
		if (!bAll && !PartsWithoutModel.Contains(Part.Id))
		{
			continue;
		}
		// an asteroid or comet with its body is drawn: no stand-in of the meshless model
		if (!bAll && SpaceObjects && SpaceObjects->Body(Part.Id))
		{
			continue;
		}
		TArray<FKspColliderProxy>* Proxies = ColliderCache.Find(Part.Id);
		if (!Proxies)
		{
			Proxies = &ColliderCache.Add(Part.Id);
			Sim->GetPartColliders(Part.Id, *Proxies);
		}
		const FTransform PartToWorld(Part.Rotation, Anchor.ToWorld(Part.Position));
		for (const FKspColliderProxy& Proxy : *Proxies)
		{
			const FTransform ToWorld = Proxy.Frame * PartToWorld;
			switch (Proxy.Kind)
			{
			case FKspColliderProxy::EKind::Box:
				DrawDebugBox(World, ToWorld.GetLocation(), Proxy.HalfExtents, ToWorld.GetRotation(), Color);
				break;
			case FKspColliderProxy::EKind::Sphere:
				DrawDebugSphere(World, ToWorld.GetLocation(), float(Proxy.Radius), 12, Color);
				break;
			case FKspColliderProxy::EKind::Capsule:
				DrawDebugCapsule(World, ToWorld.GetLocation(), float(Proxy.HalfHeight + Proxy.Radius), float(Proxy.Radius), ToWorld.GetRotation(), Color);
				break;
			case FKspColliderProxy::EKind::ConvexHull:
				for (const FVector& Point : Proxy.HullPoints)
				{
					DrawDebugPoint(World, ToWorld.TransformPosition(Point), 4.0f, Color);
				}
				break;
			}
		}
	}
#endif
}

void UKspSimSubsystem::UpdateCamera()
{
	const FKspCameraState& State = Sim->Camera();
	if (!State.bValid)
	{
		return;   // no flight scene: the view stays where it is
	}
	UWorld* World = GetWorld();
	if (!Camera)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		Camera = World->SpawnActor<AKspCamera>(Params);
	}
	Camera->Apply(State, Anchor);
	if (State.Mode != LoggedCameraMode || State.bMapValid != bLoggedMapView)
	{
		LoggedCameraMode = State.Mode;
		bLoggedMapView = State.bMapValid;
		UE_LOG(LogKspShell, Log, TEXT("camera: frame %lld, flight mode %d, %s view"), FrameCount, State.Mode,
			State.bMapValid ? TEXT("map") : TEXT("flight"));
	}
	APlayerController* Controller = World->GetFirstPlayerController();
	if (!Controller)
	{
		return;
	}
	if (Controller->GetViewTarget() != Camera)
	{
		Controller->SetViewTarget(Camera);
	}
	ApplyCursorLock(*Controller);
}

void UKspSimSubsystem::ApplyCursorLock(APlayerController& InController)
{
	// CameraMouseLook.SetMouseLook hides and locks the cursor
	APlayerController* Controller = &InController;
	const bool bLocked = Sim->IsMouseLookLocked();
	if (bLocked != bCursorLocked)
	{
		if (bLocked)
		{
			bCursorWasShown = Controller->bShowMouseCursor;
		}
		Controller->SetShowMouseCursor(bLocked ? false : bCursorWasShown);
		bCursorLocked = bLocked;
	}
}

// ---- map view -------------------------------------------------------------------------------------------------------------

void UKspSimSubsystem::AddNetworkLines(FKspMapFrame& Frame) const
{
	const FKspCommNetState Net = FKspCommNet::State(*Sim);
	const int32 Mode = PanelsHost ? PanelsHost->GetCommMode() : KspCommMode::Path;
	const FKspVesselState* Active = Sim->ActiveVessel();
	if (!Net.bRunning)
	{
		return;
	}
	if (!Active)
	{
		// the tracking station's map shows the whole network (CommNetUI's default there)
		FKspCommNet::Lines(*Sim, false, Frame.CommLines);
		return;
	}
	if (Mode == KspCommMode::None)
	{
		return;
	}
	const FString Brightness = FKspGame::GetSetting(TEXT("COMMNET_LOWCOLOR_BRIGHTNESSFACTOR"));
	Frame.CommLowBrightness = Brightness.IsEmpty() ? 0.5f : FCString::Atof(*Brightness);
	if (Mode == KspCommMode::FirstHop || Mode == KspCommMode::Path)
	{
		// not for a vessel without any control state of its own (CommNetUI.cs:230-255)
		if (Net.ControlState == 2 || Net.ControlState == 4)
		{
			return;
		}
		FKspCommNet::Lines(*Sim, true, Frame.CommLines);
		if (Mode == KspCommMode::FirstHop && Frame.CommLines.Num() > 1)
		{
			Frame.CommLines.SetNum(1);
		}
		return;
	}
	FKspCommNet::Lines(*Sim, false, Frame.CommLines);
	if (Mode == KspCommMode::VesselLinks)
	{
		// the links that end at the active vessel
		Frame.CommLines.RemoveAll([Active](const FKspCommNetLine& L)
			{ return FVector::Dist(L.From, Active->Com) > 1.0e4 && FVector::Dist(L.To, Active->Com) > 1.0e4; });
	}
}

void UKspSimSubsystem::UpdateMap()
{
	const FKspCameraState& View = Sim->Camera();
	if (!View.bValid || !View.bMapValid)
	{
		RemoveMap();
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	if (!Map)
	{
		FString Art = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
		FParse::Value(FCommandLine::Get(), TEXT("KspHudAssets="), Art);
		const TSharedRef<FKspHudAssets> Assets = MakeShared<FKspHudAssets>(Art);
		Map = SNew(SKspMapView, Assets).OnCommand(FKspMapCommand::CreateUObject(this, &UKspSimSubsystem::SubmitMapCommand))
			.OnMenu(FKspMapMenuQuery::CreateUObject(this, &UKspSimSubsystem::QueryMapMenu));
		SendBodyOrbitRatios();
	}
	if (!bMapInViewport && GetWorld()->GetFirstPlayerController() && GEngine->GameViewport && GetWorld()->GetGameViewport() == GEngine->GameViewport)
	{
		// under the HUD
		GEngine->GameViewport->AddViewportWidgetContent(Map.ToSharedRef(), KspScreenLayer::Map);
		bMapInViewport = true;
	}
	FKspMapFrame Frame;
	Sim->ReadMap(Frame.Data);
	Frame.Vessels.Append(Sim->Vessels().GetData(), Sim->Vessels().Num());
	Frame.Bodies.Append(Sim->Bodies().GetData(), Sim->Bodies().Num());
	Frame.ActiveVesselId = Sim->FrameState().ActiveVesselId;
	Frame.CameraPosition = View.MapPosition;
	Frame.CameraRotation = View.MapRotation;
	Frame.VerticalFov = double(AKspCamera::MapVerticalFov);
	AddNetworkLines(Frame);
	FKspMapExtras::View(*Sim, Frame.Extras);
	Frame.bAllCaptions = CVarKspMapCaptions.GetValueOnGameThread() != 0;
	Map->Update(Frame);
	MapSeconds += FPlatformTime::Seconds() - T0;
	++MapFrames;
}

// The camera distances between which core shows a body's orbit line are the system prefab's; core has no copy of them.
void UKspSimSubsystem::SendBodyOrbitRatios()
{
	TMap<FString, FVector2f> Ratios;
	int32 Sent = 0;
	if (LoadKspBodyOrbitRatios(FKspGame::GetConfig().ExtractionRoot, Ratios))
	{
		for (const TPair<FString, FVector2f>& Body : Ratios)
		{
			Sent += Sim->SetBodyOrbitRatios(Body.Key, Body.Value.X, Body.Value.Y) ? 1 : 0;
		}
	}
	UE_LOG(LogKspShell, Log, TEXT("map: camera distances of %d body orbit lines from ui/map_values.json%s"), Sent,
		Sent == 0 ? TEXT(" (without them the lines do not fade)") : TEXT(""));
}

// Tab / left Shift + Tab step the map's focus through its targets (PlanetariumCamera.cs:238-246). Core ports this behind
// PlanetariumCamera.TabSwitchTargets, a prefab value it leaves false, so a hosted map ignores Tab: the shell sends the target command
// instead. Remove this when core sets the value, or Tab steps twice.
void UKspSimSubsystem::CycleMapFocus(const FKspInputFrame& Input)
{
	const FKspCameraState& View = Sim->Camera();
	if (!View.bValid || !View.bMapValid || !Input.KeysDown.Contains(9))   // UnityEngine.KeyCode.Tab
	{
		return;
	}
	FKspMapData Data;
	Sim->ReadMap(Data);
	const int32 Count = Data.TargetNames.Num();
	if (Count > 0)
	{
		const int32 Step = Input.KeysHeld.Contains(304) ? Count - 1 : 1;   // KeyCode.LeftShift
		Sim->SubmitCommand(KspCommand::MapSetTarget, (FMath::Max(Data.TargetIndex, -1) + Step) % Count);
	}
}

void UKspSimSubsystem::RemoveMap()
{
	// the widget object stays: its pinned captions and opacities live with the sim
	if (bMapInViewport && Map && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Map.ToSharedRef());
	}
	bMapInViewport = false;
}

bool UKspSimSubsystem::QueryMapMenu(int32 Kind, int32 Id, double Ut, FKspMapActions& Out)
{
	return Sim && FKspMapExtras::Menu(*Sim, Kind, Id, Ut, Out);
}

void UKspSimSubsystem::SubmitMapCommand(int32 Kind, int32 I0, int32 I1, double D0)
{
	if (Sim)
	{
		Sim->SubmitCommand(Kind, I0, I1, D0);
	}
}

// ---- HUD ------------------------------------------------------------------------------------------------------------------

TSharedPtr<FKspHudAssets> UKspSimSubsystem::EnsureHudAssets()
{
	if (!HudAssets)
	{
		FString Art = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
		FParse::Value(FCommandLine::Get(), TEXT("KspHudAssets="), Art);
		HudAssets = MakeShared<FKspHudAssets>(Art);
	}
	return HudAssets;
}

void UKspSimSubsystem::UpdateHud()
{
	if (CVarKspHud.GetValueOnGameThread() == 0)
	{
		EvaHost->Update(GetWorld(), *Sim, nullptr, {}, FrameDt);
		PanelsHost->Close();
		InteriorHost->Close();
		RemoveHud();
		Tutorial->Update(GetWorld(), *Sim, HudAssets, EnsurePartAssets(), FrameDt);
		return;
	}
	if (!Hud)
	{
		const TSharedRef<FKspHudAssets> Assets = EnsureHudAssets().ToSharedRef();
		Hud = SNew(SKspHud, Assets).OnCommand(FKspHudCommand::CreateUObject(this, &UKspSimSubsystem::SubmitHudCommand))
			.OnMissionDialog(FSimpleDelegate::CreateWeakLambda(this, [this]() { bCloseMissionDialog = true; }));
	}
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	if (!bHudInViewport && Controller && GEngine->GameViewport && GetWorld()->GetGameViewport() == GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(Hud.ToSharedRef(), KspScreenLayer::Hud);
		GEngine->GameViewport->AddViewportWidgetContent(Hud->GetMessageLayer(), KspScreenLayer::Messages);
		// clicks reach the HUD's buttons and still the input device (a pre-processor sees them first)
		Controller->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Controller->SetInputMode(Mode);
		bHudInViewport = true;
	}
	// not from inside the button's own handler: the press is applied here
	if (bCloseMissionDialog)
	{
		bCloseMissionDialog = false;
		Sim->CloseMissionDialog();
	}
	FKspHudData Data;
	Sim->ReadHud(Data);
	EvaHost->SetFlightMode(Data.FlightUi.Mode);
	// before the EVA host: a portrait's EVA button is done in the same frame
	// the cockpit view first: the portraits show its pictures, the panels and the HUD fold away when the camera is inside
	InteriorHost->Update(GetWorld(), *Sim, EnsurePartAssets(), FrameDt);
	Hud->SetInside(InteriorHost->IsInside());
	PanelsHost->Update(GetWorld(), *Sim, HudAssets, EvaHost.Get());
	EvaHost->Update(GetWorld(), *Sim, &Hud->GetAssets(), Data.Messages, FrameDt);
	Data.Messages.Append(EvaHost->GetMessages());   // the kerbal's key prompts, which core keeps apart
	// a running lesson: its window, and what its input locks and navball toggle do to the HUD (WP-UE-57)
	Tutorial->SetLayer(KspScreenLayer::Dialogs);
	Tutorial->Update(GetWorld(), *Sim, HudAssets, EnsurePartAssets(), FrameDt);
	Hud->SetLesson(Tutorial->GetLocks(), Tutorial->HasLesson() && Tutorial->GetState().bActive ? TOptional<bool>(Tutorial->GetState().bNavballShown) : TOptional<bool>());
	Hud->Update(Data);
	FKspNavWaypoint Waypoint;
	FKspMapExtras::Nav(*Sim, Waypoint);
	Hud->SetNavWaypoint(Waypoint);
	// the flight interface is hidden behind core's action group editor (ActionGroupsFlightController.cs)
	const bool bEditor = PanelsHost->IsEditorOpen();
	Hud->SetVisibility(bEditor ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible);
	if (bEditor)
	{
		PartWindow->Close();
	}
}

void UKspSimSubsystem::RemoveHud()
{
	if (bHudInViewport && Hud && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Hud.ToSharedRef());
		GEngine->GameViewport->RemoveViewportWidgetContent(Hud->GetMessageLayer());
	}
	bHudInViewport = false;
	Hud.Reset();
}

void UKspSimSubsystem::SubmitHudCommand(int32 Kind, int32 I0)
{
	if (Sim)
	{
		// a mode button of the HUD is pressed, not a mode chosen: core toggles (KSPCORE_CMD_FLIGHT_UI_MODE)
		Sim->SubmitCommand(Kind, I0, Kind == KspCommand::FlightUiMode ? 1 : 0);
	}
}

// ---- parts ----------------------------------------------------------------------------------------------------------------

void UKspSimSubsystem::UpdatePartActors()
{
	if (!PartAssets)
	{
		PartAssets = NewObject<UKspPartAssets>(this);
	}
	TSet<uint32> Seen;
	Seen.Reserve(Sim->Parts().Num());
	for (const FKspPartState& Part : Sim->Parts())
	{
		Seen.Add(Part.Id);
		TObjectPtr<AActor>& Actor = PartActors.FindOrAdd(Part.Id);
		if (!Actor)
		{
			Actor = SpawnPartActor(Part);
		}
		// every transform is recomputed from the snapshot each frame (DESIGN D6): no sweep, no physics
		Actor->SetActorLocationAndRotation(Anchor.ToWorld(Part.Position), Part.Rotation, false, nullptr, ETeleportType::TeleportPhysics);
		// bit 0: the part is dead
		Actor->SetActorHiddenInGame((Part.Flags & 1u) != 0 || (Sim->Camera().bValid && Sim->Camera().bMapValid));
	}
	// a ground part being placed (WP-UE-63): its ghost, in the colour of ModuleInventoryPart's placement highlight
	FKspPartState Ghost;
	if (FKspToolsHost::Ghost(*Sim, Ghost))
	{
		Seen.Add(Ghost.Id);
		TObjectPtr<AActor>& Actor = PartActors.FindOrAdd(Ghost.Id);
		if (!Actor)
		{
			Actor = SpawnPartActor(Ghost);
		}
		Actor->SetActorLocationAndRotation(Anchor.ToWorld(Ghost.Position), Ghost.Rotation, false, nullptr, ETeleportType::TeleportPhysics);
		Actor->SetActorHiddenInGame(Sim->Camera().bValid && Sim->Camera().bMapValid);
		if (FKspPartInstance* Instance = PartInstances.Find(Ghost.Id))
		{
			KspPartModel::SetColours(*Instance, Ghost.TemperatureColor, Ghost.RimColor, 2.0f);
		}
	}
	for (auto It = PartActors.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (It.Value())
			{
				if (FKspPartInstance* Instance = PartInstances.Find(It.Key()))
				{
					KspPartModel::Release(*Instance);
				}
				It.Value()->Destroy();
			}
			PartInstances.Remove(It.Key());
			if (SpaceObjects)
			{
				SpaceObjects->Forget(It.Key());
			}
			PartsWithoutModel.Remove(It.Key());
			It.RemoveCurrent();
		}
	}
	// after every part has its actor: a node may ride on another part
	const double T0 = FPlatformTime::Seconds();
	KspPartModel::Apply(PartInstances, Sim->Nodes());
	NodeSeconds += FPlatformTime::Seconds() - T0;
	// the chosen variants' textures and colours (WP-UE-62); their shown objects are in the node list
	for (const FKspPartVariant& Shown : Sim->PartVariants())
	{
		FKspPartInstance* Instance = PartInstances.Find(Shown.PartId);
		if (Instance && Instance->Template && Instance->Variant != Shown.Variant)
		{
			KspPartModel::SetVariant(*Instance, PartAssets->GetLook(Shown.ModelId, Shown.Variant), Shown.Variant);
		}
	}
	// asteroids and comets: the body core builds stands in place of the part model's mesh
	if (!SpaceObjects)
	{
		SpaceObjects = NewObject<UKspSpaceObjects>(this);
	}
	for (const FKspVesselState& Vessel : Sim->Vessels())
	{
		if (Vessel.VesselType != KspVesselType::SpaceObject)
		{
			continue;
		}
		for (uint32 I = Vessel.FirstPart; I < Vessel.FirstPart + Vessel.PartCount && int32(I) < Sim->Parts().Num(); ++I)
		{
			const uint32 Id = Sim->Parts()[I].Id;
			if (const TObjectPtr<AActor>* Actor = PartActors.Find(Id); Actor && *Actor)
			{
				SpaceObjects->Update(*Sim, Id, **Actor, FKspGame::GetConfig().ExtractionRoot);
			}
		}
	}
	// heat glow and highlight (KSP: MaterialColorUpdater and Part.Highlight write them to the part's renderers)
	for (const FKspPartState& Part : Sim->Parts())
	{
		if (FKspPartInstance* Instance = PartInstances.Find(Part.Id))
		{
			// a hatch under the pointer: its part as Part.OnMouseEnter highlights it (Part.cs:7109; Highlighter.colorPartHighlightDefault);
			// a crew transfer: the parts to choose from
			FLinearColor Highlight = Part.RimColor;
			const bool bOwn = EvaHost && EvaHost->PartHighlight(Part.Id, Highlight);
			KspPartModel::SetColours(*Instance, Part.TemperatureColor, Highlight, bOwn ? 2.0f : Part.RimFalloff);
		}
	}
	UpdatePartExtras();
	UpdateDebris();
}

// the shrouds and broken panels that fall (WP-UE-62): the template's meshes, where core says they are
void UKspSimSubsystem::UpdateDebris()
{
	const bool bMapView = Sim->Camera().bValid && Sim->Camera().bMapValid;
	TSet<uint32> Seen;
	for (const FKspDebris& Piece : Sim->Debris())
	{
		Seen.Add(Piece.Serial);
		TObjectPtr<AActor>& Actor = DebrisActors.FindOrAdd(Piece.Serial);
		if (!Actor)
		{
			const FKspPartTemplate& Template = PartAssets->GetTemplate(Piece.ModelId);
			const FKspPartLook* Look = Piece.Variant >= 0 ? &PartAssets->GetLook(Piece.ModelId, Piece.Variant) : nullptr;
			FActorSpawnParameters Params;
			Params.ObjectFlags = RF_Transient;
			Actor = GetWorld()->SpawnActor<AActor>(Params);
			USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Piece"));
			Root->SetMobility(EComponentMobility::Movable);
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
			Actor->SetActorEnableCollision(false);
			for (const FKspDebrisNode& Node : Piece.Nodes)
			{
				if (!Template.Nodes.IsValidIndex(Node.Node) || !Template.Nodes[Node.Node].Mesh || Template.Nodes[Node.Node].bIconOnly)
				{
					continue;
				}
				const FKspPartNodeTemplate& Source = Template.Nodes[Node.Node];
				UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
				Mesh->SetStaticMesh(Source.Mesh);
				for (int32 M = 0; M < Source.Materials.Num(); ++M)
				{
					Mesh->SetMaterial(M, Look ? Look->Material(Node.Node, M) : Source.Materials[M]);
				}
				Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Mesh->SetGenerateOverlapEvents(false);
				Mesh->SetCastShadow(Source.bCastShadows);
				Mesh->SetMobility(EComponentMobility::Movable);
				Mesh->SetupAttachment(Root);
				KspPartModel::SetLocal(*Mesh, Node.Local);
				Mesh->RegisterComponent();
			}
		}
		Actor->SetActorLocationAndRotation(Anchor.ToWorld(Piece.Position), Piece.Rotation, false, nullptr, ETeleportType::TeleportPhysics);
		Actor->SetActorHiddenInGame(bMapView);
	}
	for (auto It = DebrisActors.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (It.Value())
			{
				It.Value()->Destroy();
			}
			It.RemoveCurrent();
		}
	}
}

void UKspSimSubsystem::UpdatePartExtras()
{
	if (!PartExtras)
	{
		PartExtras = NewObject<UKspPartExtras>(this);
	}
	UKspPartExtras::FContext Context;
	Context.Subsystem = this;
	Context.Actors = &PartActors;
	Context.Parts = &PartInstances;
	Context.Anchor = &Anchor;
	Context.Assets = PartAssets;
	// in the editor there is no sun to follow: its halls are lit
	Context.SunFactor = SceneView || !Sky ? 1.0f : Sky->SunFactor();
	Context.bMapView = Sim->Camera().bValid && Sim->Camera().bMapValid;
	Context.Eye = Camera ? Camera->GetActorLocation() : FVector::ZeroVector;
	PartExtras->Update(*Sim, Context);
}

AActor* UKspSimSubsystem::SpawnPartActor(const FKspPartState& Part)
{
	// a kerbal's model is a Unity prefab, not a .mu file: UKspEvaView puts it on this actor (or nothing, without the extraction)
	static const FKspPartTemplate NoTemplate{};
	const bool bKerbal = UKspEvaView::IsKerbalPart(FKspGame::ModelName(Part.ModelId));
	const FKspPartTemplate& Template = bKerbal ? NoTemplate : PartAssets->GetTemplate(Part.ModelId);
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	AActor* Actor = GetWorld()->SpawnActor<AActor>(Params);
	USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Part"));
	Root->SetMobility(EComponentMobility::Movable);
	Actor->SetRootComponent(Root);
	Root->RegisterComponent();
	Actor->SetActorEnableCollision(false);

	// the model's nodes that draw something, as a component tree with the nodes' local transforms (parents come first)
	bool bDraws = false;
	TArray<USceneComponent*> Components;
	Components.SetNumZeroed(Template.Nodes.Num());
	for (int32 N = 0; N < Template.Nodes.Num(); ++N)
	{
		const FKspPartNodeTemplate& Node = Template.Nodes[N];
		if (!Node.bKeep && !bBuildEveryPartNode)
		{
			continue;
		}
		USceneComponent* Component = nullptr;
		if (Node.Mesh && !Node.bIconOnly)   // PartLoader.cs:935: the part has no such object
		{
			UStaticMeshComponent* MeshComponent = NewObject<UStaticMeshComponent>(Actor);
			MeshComponent->SetStaticMesh(Node.Mesh);
			for (int32 M = 0; M < Node.Materials.Num(); ++M)
			{
				MeshComponent->SetMaterial(M, Node.Materials[M]);
			}
			MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // DESIGN D13: nothing in the shell creates a physics body
			MeshComponent->SetGenerateOverlapEvents(false);
			MeshComponent->SetCastShadow(Node.bCastShadows);
			Component = MeshComponent;
			bDraws = true;
		}
		else
		{
			Component = NewObject<USceneComponent>(Actor);
		}
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Components.IsValidIndex(Node.Parent) && Components[Node.Parent] ? Components[Node.Parent] : Root);
		KspPartModel::SetLocal(*Component, Node.Local);
		Component->RegisterComponent();
		Components[N] = Component;
	}
	FKspPartInstance& Instance = PartInstances.Add(Part.Id);
	Instance.Template = &Template;
	Instance.Root = Root;
	Instance.Nodes.Append(Components);
	if (!bDraws && !bKerbal)
	{
		PartsWithoutModel.Add(Part.Id);
	}
	return Actor;
}

void UKspSimSubsystem::DestroyPartActors()
{
	if (PartExtras)
	{
		PartExtras->Release();
	}
	for (const TPair<uint32, TObjectPtr<AActor>>& Pair : PartActors)
	{
		if (Pair.Value)
		{
			Pair.Value->Destroy();
		}
	}
	PartActors.Reset();
	for (const TPair<uint32, TObjectPtr<AActor>>& Pair : DebrisActors)
	{
		if (Pair.Value)
		{
			Pair.Value->Destroy();
		}
	}
	DebrisActors.Reset();
	PartInstances.Reset();
	PartsWithoutModel.Reset();
	if (SpaceObjects)
	{
		SpaceObjects->Reset();
	}
}

bool UKspSimSubsystem::FindPartNode(uint32 PartId, int32 Node, FTransform& OutWorld, bool& bOutShown) const
{
	const FKspPartInstance* Instance = PartInstances.Find(PartId);
	if (!Instance || !Instance->Root.IsValid())
	{
		return false;
	}
	bOutShown = true;
	// a node that draws nothing has no component (an engine's thrustTransform): its transform is composed from the nearest one
	// above it that has, with core's state of the nodes between
	FTransform Below = FTransform::Identity;
	for (int32 N = Node; Instance->Nodes.IsValidIndex(N); N = Instance->Template->Nodes[N].Parent)
	{
		if (const USceneComponent* Component = Instance->Nodes[N].Get())
		{
			bOutShown = bOutShown && Component->IsVisible();
			OutWorld = Below * Component->GetComponentTransform();
			return true;
		}
		FTransform Local = Instance->Template->Nodes[N].Local;
		for (const FKspNodeState& State : Sim->Nodes())
		{
			if (State.PartId == PartId && State.Node == N)
			{
				Local = FTransform(State.Local.GetRotation(), State.Local.GetLocation(), State.bHasScale ? State.Local.GetScale3D() : Local.GetScale3D());
				bOutShown = bOutShown && !State.bHidden;
				break;
			}
		}
		Below = Below * Local;
	}
	OutWorld = Below * Instance->Root->GetComponentTransform();
	return true;
}

void UKspSimSubsystem::UpdateEva()
{
	if (!Eva)
	{
		if (!Sim->Vessels().ContainsByPredicate([](const FKspVesselState& Vessel) { return Vessel.VesselType == KspVesselType::Eva; }))
		{
			return;
		}
		Eva = NewObject<UKspEvaView>(this);
		const FString& Root = FKspGame::GetConfig().ExtractionRoot;
		Eva->AssetFolder = Root.IsEmpty() ? FString() : FPaths::Combine(Root, TEXT("eva"));
		if (OnEvaCreated)
		{
			OnEvaCreated(*Eva);
		}
	}
	auto Actor = [this](uint32 PartId) -> AActor*
	{
		const TObjectPtr<AActor>* Found = PartActors.Find(PartId);
		return Found ? Found->Get() : nullptr;
	};
	Eva->Update(*Sim, Actor, *PartAssets, FrameDt, Sim->FrameState().bPaused, Sky ? Sky->SunFactor() : 1.0f);
}

void UKspSimSubsystem::UpdateEffects()
{
	if (!PartAssets)
	{
		return;
	}
	if (!Effects)
	{
		Effects = NewObject<UKspEffectsView>(this);
		Effects->AssetDir = FKspGame::GetConfig().ExtractionRoot;
		if (OnEffectsCreated)
		{
			OnEffectsCreated(*Effects);
		}
	}
	FKspFxFrame Fx;
	Sim->ReadFx(Fx);
	const FKspCameraState& View = Sim->Camera();
	const FKspVesselState* Active = Sim->ActiveVessel();
	FKspEffectsFrame Frame;
	Frame.Dt = float(FrameDt);
	Frame.bPaused = Sim->FrameState().bPaused;
	Frame.bHidden = View.bValid && View.bMapValid;
	Frame.Origin = Anchor.Origin;
	Frame.VesselCom = Active ? Active->Com : FVector::ZeroVector;
	Frame.FrameChangeSerial = Sim->FrameState().FrameChangeSerial;
	Frame.SunFactor = Sky ? Sky->SunFactor() : 1.0f;
	Frame.bGameLight = SceneLight && SceneLight->Last().IsSet();
	if (View.bValid)
	{
		Frame.Camera = FTransform(View.Rotation, Anchor.ToWorld(View.Position));
		Frame.VerticalFovDegrees = View.VerticalFov;
	}
	// the game's sea writes depth (Ocean Surface Quad: Queue AlphaTest, ZWrite On), so it hides the particles below it; ours is translucent
	const FKspOceanState& Sea = Sim->Ocean();
	if (Sea.bPresent && bOceanHasMaterial && Sea.PlanetOpacity < 1.0f)
	{
		for (const FKspBodyState& Body : Sim->Bodies())
		{
			if (Body.Id == Sea.BodyId)
			{
				Frame.OceanCentre = Anchor.ToWorld(Body.Position);
				Frame.OceanRadius = Sea.Radius;
			}
		}
	}
	auto FindNode = [this](uint32 PartId, int32 Node, FTransform& OutWorld, bool& bOutShown)
	{
		return FindPartNode(PartId, Node, OutWorld, bOutShown);
	};
	if (Eva)
	{
		Eva->AddEffects(Frame);
	}
	// reentry flames, vapour, the engines' ground effect and the airspeed noise (WP-UE-65)
	if (!AirFx)
	{
		AirFx = NewObject<UKspAirFxView>(this);
		AirFx->AssetDir = FKspGame::GetConfig().ExtractionRoot;
	}
	FKspAirFx Air;
	Sim->ReadAirFx(Air);
	FKspAirFxContext AirContext;
	AirContext.Parts = &PartInstances;
	AirContext.Camera = Frame.Camera.GetLocation();
	AirContext.Dt = Frame.Dt;
	AirContext.bPaused = Frame.bPaused;
	AirContext.bHidden = Frame.bHidden;
	AirContext.SunFactor = Frame.SunFactor;
	AirContext.bDepth = CVarKspAeroFxDepth.GetValueOnGameThread() != 0;
	if (Active)
	{
		AirContext.Pivot = Anchor.ToWorld(Active->Com);
		AirContext.ActiveRootPart = int32(Active->PartCount) > 0 ? Sim->Parts()[int32(Active->FirstPart)].Id : 0u;
		for (const FKspPartState& Part : Sim->Parts())
		{
			if (Part.VesselId == Active->Id)
			{
				AirContext.ActiveParts.Add(Part.Id);
			}
		}
	}
	AirFx->AddEffects(Air, Anchor, AirContext, Frame, Fx);
	// the fireworks' shells and bursts (WP-UE-72)
	if (!Fireworks)
	{
		Fireworks = NewObject<UKspFireworkView>(this);
		Fireworks->AssetDir = FKspGame::GetConfig().ExtractionRoot;
	}
	TArray<FKspFirework> Shells;
	Sim->ReadFireworks(Shells);
	FKspFireworkContext FireworkContext;
	FireworkContext.Parts = &PartInstances;
	FireworkContext.Dt = Frame.Dt;
	FireworkContext.bPaused = Frame.bPaused;
	FireworkContext.bHidden = Frame.bHidden;
	FireworkContext.GameRoot = FKspGame::GetConfig().GameRoot;
	for (const FKspFirework& Shell : Shells)
	{
		if (const FKspPartState* Launcher = Sim->Parts().FindByPredicate([&Shell](const FKspPartState& P) { return P.Id == Shell.PartId; }))
		{
			FireworkContext.PartRotations.Add(Shell.PartId, Launcher->Rotation);
		}
	}
	Fireworks->AddEffects(GetWorld(), Shells, Anchor, FireworkContext, Frame, Fx);
	Effects->Update(GetWorld(), Fx, Frame, *PartAssets, FindNode);
	AirFx->Update(GetWorld(), Air, AirContext);
}

void UKspSimSubsystem::UpdateSky()
{
	if (!Sky)
	{
		Sky = NewObject<UKspSkyView>(this);
		const FString Repo = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("..")));
		Sky->Init(GetWorld(), CVarKspSky.GetValueOnGameThread() != 0 ? FKspGame::GetConfig().ExtractionRoot : FString(), Repo);
	}
	const FKspCameraState& View = Sim->Camera();
	FKspSkyFrame Frame;
	Frame.Bodies = Sim->Bodies();
	Frame.Anchor = Anchor;
	Frame.bMap = View.bValid && View.bMapValid;
	Frame.SunDirection = Sim->SunDirection();
	Frame.PlanetariumRotation = Sim->PlanetariumRotation();
	if (Sim->Ocean().bPresent && bOceanHasMaterial)
	{
		Frame.OceanFade = Sim->Ocean().PlanetOpacity;
	}
	// the camera of this frame: the one UpdateCamera applies next
	const FQuat Rotation = Frame.bMap ? View.MapRotation : View.Rotation;
	Frame.CameraForward = Rotation.GetForwardVector();
	Frame.CameraPosition = Frame.bMap ? View.MapPosition : (View.bValid ? Anchor.ToWorld(View.Position) : FVector::ZeroVector);
	Frame.VerticalFov = Frame.bMap ? double(AKspCamera::MapVerticalFov) : double(View.VerticalFov);
	const FKspBodyState* Dominant = Frame.Bodies.FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
	if (!SceneLight)
	{
		SceneLight = NewObject<UKspSceneLight>(this);
		SceneLight->Init(GetWorld(), FKspGame::GetConfig().ExtractionRoot);
	}
	Frame.Light = SceneLight->Update(*Sim);
	Sky->SetSurfaceHaze(bGroundHasTextures && Dominant && Dominant->Id == GroundMaterialBody);
	Sky->Update(Frame);
	// WP-UE-71: the resource overlay on the body the map looks at
	FKspMapExtras::Overlay(*Sim, MapOverlay);
	Sky->SetOverlay(MapOverlay, Frame.bMap);
}
