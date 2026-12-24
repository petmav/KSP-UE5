#include "KspCareerShell.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "KspAudioSubsystem.h"
#include "KspEditor.h"
#include "KspHudAssets.h"
#include "KspSceneDirector.h"
#include "KspSceneFlow.h"
#include "KspShell.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Widgets/SOverlay.h"

using namespace KspCareerPanels;

namespace
{
	constexpr int32 EditorFacilityVab = 1;
	constexpr int32 EditorFacilitySph = 2;
	/** KeyCode.Mouse1 is bit 1 of the input frame's buttons: the right button turns the camera, as in KSP. */
	constexpr uint32 RightButton = 1u << 1;
}

KspSpaceCenterCamera::FPose KspSpaceCenterCamera::Orbit(const FVector& Focus, const FVector& Up, const FVector& North, double YawDegrees,
	double PitchDegrees, double Distance)
{
	const FVector East = FVector::CrossProduct(North, Up).GetSafeNormal();
	const FVector Level = FVector::CrossProduct(Up, East).GetSafeNormal();
	const double Yaw = FMath::DegreesToRadians(YawDegrees);
	const double Pitch = FMath::DegreesToRadians(FMath::Clamp(PitchDegrees, MinPitch, MaxPitch));
	const FVector Flat = Level * FMath::Cos(Yaw) + East * FMath::Sin(Yaw);
	const FVector Out = Flat * FMath::Cos(Pitch) + Up * FMath::Sin(Pitch);
	FPose Pose;
	Pose.Position = Focus + Out * (FMath::Clamp(Distance, MinDistance, MaxDistance) * FKspAxis::CmPerMetre);
	Pose.Rotation = FRotationMatrix::MakeFromXZ(-Out, Up).ToQuat();
	return Pose;
}

FKspCareerShell::FKspCareerShell(UKspSimSubsystem& InSim, TSharedRef<FKspHudAssets> InAssets, const FKspShellSession& Session, FKspCareerHost InHost)
	: Sim(InSim), Assets(InAssets), Host(MoveTemp(InHost)), SavesDir(Session.Config.SavesDir)
{
	const FString File = FPaths::Combine(Session.Config.ExtractionRoot, TEXT("career"), TEXT("career_prefab.cfg"));
	if (Session.Config.ExtractionRoot.IsEmpty() || !FFileHelper::LoadFileToString(PrefabText, *File))
	{
		PrefabProblem = TEXT("the extracted career values (ue5/GameAssets/career/career_prefab.cfg) are missing; run ue5/Tools/extract_career.py");
		UE_LOG(LogKspShell, Warning, TEXT("career: %s"), *PrefabProblem);
	}
}

FKspCareerShell::~FKspCareerShell()
{
	Close();
}

FKspSim& FKspCareerShell::Core() const
{
	return *Sim.MutableSim();
}

// ---- screens ------------------------------------------------------------------------------------------------------------------

void FKspCareerShell::OpenNewGame()
{
	Screen = EKspCareerScreen::NewGame;
	Window = EKspCareerWindow::None;
	CreateRefusal.Reset();
	Mode = PrefabProblem.IsEmpty() ? KspMode::Career : KspMode::Sandbox;
	ReadSaves(Saves);
	Refresh();
}

void FKspCareerShell::OpenLoadList()
{
	Screen = EKspCareerScreen::LoadGame;
	Window = EKspCareerWindow::None;
	Notice.Reset();
	ReadSaves(Saves);
	SortSaves(Saves);
	Refresh();
}

void FKspCareerShell::EnterSpaceCenter()
{
	Screen = EKspCareerScreen::SpaceCenter;
	Window = EKspCareerWindow::None;
	bCheckShown = false;
	bLaunching = false;
	LeaveEditorFrames = 0;
	Refresh();
}

void FKspCareerShell::EnterTracking()
{
	Screen = EKspCareerScreen::Tracking;
	Window = EKspCareerWindow::None;
	Refresh();
}

void FKspCareerShell::EnterFlight()
{
	Screen = EKspCareerScreen::Flight;
	Window = EKspCareerWindow::None;
	bLaunching = false;
	Notice.Reset();
	bScienceOption = false;
	Refresh();
}

void FKspCareerShell::Close()
{
	Screen = EKspCareerScreen::None;
	Window = EKspCareerWindow::None;
	DetachFromViewport();
	Root.Reset();
	WindowWidget.Reset();
	BarWidget.Reset();
	UpdateMusic();
}

void FKspCareerShell::Tick(float DeltaTime)
{
	if (Screen == EKspCareerScreen::None || !Sim.MutableSim())
	{
		return;
	}
	if (LeaveEditorFrames > 0 && --LeaveEditorFrames == 0)
	{
		// the hidden editor shows nothing: staying in it would be a black screen without a button
		const FString Why = Notice;
		if (!Leave([this]() { return FKspCareer::LeaveEditor(Core()); })
			&& !Leave([this]() { return FKspSceneFlow::LoadScene(Core(), KspScene::SpaceCenter); }))
		{
			Host.ShowMainMenu();
		}
		Notice = Why;
		return;
	}
	// a button that is rebuilt between the press and the release of the mouse loses the click; the date and the times left change by themselves
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
	{
		Refresh();
	}
	AttachToViewport();   // the viewport may appear after the first panel
}

bool FKspCareerShell::Leave(TFunction<bool()> Call)
{
	const EKspCareerScreen WasScreen = Screen;
	const EKspCareerWindow WasWindow = Window;
	Screen = EKspCareerScreen::None;
	Refresh();
	if (Host.ChangeScene(MoveTemp(Call)))
	{
		return true;
	}
	const FString Why = FKspSim::LastError();
	Screen = WasScreen;
	Window = WasWindow;
	Notice = Why;
	bShowResult = false;
	Refresh();
	return false;
}

// ---- panels -------------------------------------------------------------------------------------------------------------------

TArray<FKspFacility> FKspCareerShell::ReadFacilities() const
{
	TArray<FKspFacility> Out;
	for (int32 I = 0; I < int32(EBuilding::Count); ++I)
	{
		FKspFacility Facility;
		if (FKspCareer::Facility(Core(), FacilityName(EBuilding(I)), Facility))
		{
			Out.Add(MoveTemp(Facility));
		}
	}
	return Out;
}

bool FKspCareerShell::BuildWindow(FKspPanel& Out)
{
	switch (Screen)
	{
	case EKspCareerScreen::NewGame:
	{
		TArray<FString> Existing;
		for (const FKspSaveInfo& Save : Saves)
		{
			Existing.Add(Save.Folder);
		}
		Out = NewGame(Name, Mode, PrefabProblem, Existing);
		if (!CreateRefusal.IsEmpty())
		{
			Out.Message = CreateRefusal;
		}
		return true;
	}
	case EKspCareerScreen::LoadGame:
		Out = LoadList(Saves, PrefabProblem);
		if (!Notice.IsEmpty())
		{
			Out.Message = Notice;   // why the game could not be loaded
		}
		return true;
	case EKspCareerScreen::Tracking:
	{
		// a recovery's summary comes by itself, here as at the space center
		FKspRecoverySummary Recovered;
		if (FKspCareer::RecoverySummary(Core(), Recovered))
		{
			Out = Recovery(Recovered);
			return true;
		}
		FKspTracking Tracking;
		if (!FKspCareer::Tracking(Core(), Tracking))
		{
			return false;
		}
		Out = KspCareerPanels::Tracking(Tracking);
		if (!Notice.IsEmpty() && Tracking.ConfirmVessel == 0)
		{
			Out.Message = Notice;
		}
		return true;
	}
	case EKspCareerScreen::Launch:
		if (!bCheckShown)
		{
			return false;
		}
		Out = KspCareerPanels::LaunchCheck(Check);
		return true;
	case EKspCareerScreen::Flight:
	{
		FKspScienceDialog Dialog;
		if (!FKspCareer::ScienceDialog(Core(), Dialog))
		{
			return false;
		}
		Out = Science(Dialog, bScienceOption);
		return true;
	}
	case EKspCareerScreen::SpaceCenter:
		break;
	default:
		return false;
	}

	FKspRecoverySummary Summary;
	if (FKspCareer::RecoverySummary(Core(), Summary))
	{
		Window = EKspCareerWindow::Recovery;
		Out = Recovery(Summary);
		return true;
	}
	switch (Window)
	{
	case EKspCareerWindow::Crafts:
		Out = Crafts(Site, CraftList);
		return true;
	case EKspCareerWindow::Facilities:
		Out = Facilities(ReadFacilities());
		return true;
	case EKspCareerWindow::Research:
	{
		TArray<FKspRdNode> Nodes;
		FKspCareer::RdNodes(Core(), Nodes);
		FKspRdPanel Selected;
		if (!SelectedTech.IsEmpty())
		{
			FKspCareer::RdPanel(Core(), SelectedTech, Selected);
		}
		FKspScStatus Status;
		FKspCareer::Status(Core(), Status);
		Out = Research(Nodes, &Selected, Status.Science);
		return true;
	}
	case EKspCareerWindow::Contracts:
	{
		FKspContractView View;
		if (!FKspCareer::Contracts(Core(), ContractTab, View))
		{
			return false;
		}
		const FString Details = DetailsGuid.IsEmpty() ? FString() : FKspCareer::ContractDetails(Core(), DetailsGuid);
		Out = KspCareerPanels::Contracts(View, ContractTab, DetailsGuid, Details);
		return true;
	}
	case EKspCareerWindow::Crew:
	{
		FKspCrewView View;
		if (!FKspCareer::Crew(Core(), View))
		{
			return false;
		}
		Out = KspCareerPanels::Crew(View);
		return true;
	}
	case EKspCareerWindow::Administration:
	{
		FKspAdminView View;
		if (!FKspCareer::Administration(Core(), View))
		{
			return false;
		}
		Out = KspCareerPanels::Administration(View, Commitments);
		return true;
	}
	default:
		// Recovery: dismissed
		Window = EKspCareerWindow::None;
		return false;
	}
}

void FKspCareerShell::UpdateMusic()
{
	int32 Now = -1;
	if (Screen == EKspCareerScreen::SpaceCenter)
	{
		// kspcore_audio.h, KSPCORE_AUDIO_FACILITY_*
		Now = Window == EKspCareerWindow::Crew ? 0 : Window == EKspCareerWindow::Research ? 1 : Window == EKspCareerWindow::Contracts ? 2
			: Window == EKspCareerWindow::Administration ? 3 : -1;
	}
	if (Now == AudioFacility)
	{
		return;
	}
	AudioFacility = Now;
	UWorld* World = Sim.GetWorld();
	if (UKspAudioSubsystem* Audio = World ? World->GetSubsystem<UKspAudioSubsystem>() : nullptr)
	{
		Audio->SetFacility(Now);
	}
}

void FKspCareerShell::Refresh()
{
	if (Screen == EKspCareerScreen::None)
	{
		UpdateMusic();
		Show(WindowWidget, nullptr, EKspPanelPlace::Window);
		Show(BarWidget, nullptr, EKspPanelPlace::Bar);
		return;
	}
	FKspPanel Panel;
	const bool bWindow = BuildWindow(Panel);
	UpdateMusic();   // after it: a recovery's summary may have taken the window's place
	Show(WindowWidget, bWindow ? &Panel : nullptr, EKspPanelPlace::Window);

	if (Screen != EKspCareerScreen::SpaceCenter)
	{
		Show(BarWidget, nullptr, EKspPanelPlace::Bar);
		return;
	}
	FKspScStatus Status;
	if (!FKspCareer::Status(Core(), Status))
	{
		Show(BarWidget, nullptr, EKspPanelPlace::Bar);
		return;
	}
	FString Message = Notice;
	if (bShowResult)
	{
		bool bOk = false;
		FString Text;
		if (FKspCareer::LastResult(Core(), bOk, Text) != 0)
		{
			Message = !Text.IsEmpty() ? StripRichText(Text) : bOk ? FString() : FString(TEXT("Not possible."));
		}
	}
	FKspFrameState Frame = Core().FrameState();
	const FKspPanel BarPanel = Bar(Status, FKspCareer::Date(Frame.Ut), ReadFacilities(), Message);
	Show(BarWidget, &BarPanel, EKspPanelPlace::Bar);
}

void FKspCareerShell::Show(TSharedPtr<SKspPanel>& Widget, const FKspPanel* Panel, EKspPanelPlace Place)
{
	if (!Panel)
	{
		if (Widget && Root)
		{
			Root->RemoveSlot(Widget.ToSharedRef());
		}
		Widget.Reset();
		return;
	}
	if (Widget)
	{
		// the text entry keeps what was typed: a panel that differs only in it is not rebuilt (that would take the focus away)
		FKspPanel Compare = *Panel;
		Compare.Text = Widget->GetPanel().Text;
		if (Compare == Widget->GetPanel())
		{
			return;
		}
	}
	if (!Root)
	{
		Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible);
	}
	// the same window with other values (a click on a node, a date) keeps its place in the list
	const float Scroll = Widget && Widget->GetPanel().Title == Panel->Title && Widget->GetPanel().Tabs == Panel->Tabs ? Widget->GetScroll() : 0.0f;
	if (Widget)
	{
		Root->RemoveSlot(Widget.ToSharedRef());
	}
	const TWeakPtr<FKspCareerShell> Weak = AsShared();
	Widget = SNew(SKspPanel, *Panel, *Assets).Place(Place).Scroll(Scroll)
		.OnClicked_Lambda([Weak](const FString& Id)
		{
			if (const TSharedPtr<FKspCareerShell> Self = Weak.Pin())
			{
				Self->OnClicked(Id);
			}
		})
		.OnText_Lambda([Weak](const FString& Value)
		{
			if (const TSharedPtr<FKspCareerShell> Self = Weak.Pin())
			{
				// a refusal stays until the next click: taking it away would rebuild the panel, and the field would lose the keyboard after one letter
				Self->Name = Value;
			}
		});
	// the bar below a window in the overlay's order, so that a tall window covers it
	Root->AddSlot(Place == EKspPanelPlace::Window ? 1 : 0)[Widget.ToSharedRef()];
	AttachToViewport();
}

void FKspCareerShell::AttachToViewport()
{
	UWorld* World = Sim.GetWorld();
	if (bInViewport || !Root || !World || !GEngine || !GEngine->GameViewport || World->GetGameViewport() != GEngine->GameViewport)
	{
		return;
	}
	GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 15);
	bInViewport = true;
	if (APlayerController* Controller = World->GetFirstPlayerController())
	{
		Controller->SetShowMouseCursor(true);
		FInputModeGameAndUI Input;
		Input.SetHideCursorDuringCapture(false);
		Controller->SetInputMode(Input);
	}
}

void FKspCareerShell::DetachFromViewport()
{
	if (bInViewport && Root && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Root.ToSharedRef());
	}
	bInViewport = false;
}

const FKspPanel* FKspCareerShell::GetWindowPanel() const
{
	return WindowWidget ? &WindowWidget->GetPanel() : nullptr;
}

const FKspPanel* FKspCareerShell::GetBarPanel() const
{
	return BarWidget ? &BarWidget->GetPanel() : nullptr;
}

bool FKspCareerShell::Press(const FString& Id)
{
	// the click may rebuild the widgets
	const TSharedPtr<SKspPanel> Shown = WindowWidget, BarShown = BarWidget;
	return (Shown && Shown->Press(Id)) || (BarShown && BarShown->Press(Id));
}

// ---- clicks -------------------------------------------------------------------------------------------------------------------

void FKspCareerShell::OnClicked(const FString& Id)
{
	FString Verb = Id, Rest;
	Id.Split(TEXT(":"), &Verb, &Rest);
	int32 Kind = 0, I0 = 0, I1 = 0;
	FString Text;
	if (ParseCommandId(Id, Kind, I0, I1, Text))
	{
		Notice.Reset();
		bShowResult = true;
		// the strategy's commitment goes in d0 (kspcore_space_center.h); the panel carries it in percent
		const double D0 = Kind == KspCareerCommand::StrategyActivate ? double(I0) / 100.0 : -1.0;
		if (Kind == KspCareerCommand::StrategyActivate)
		{
			I0 = 0;
		}
		FKspCareer::Submit(Core(), Kind, Text, I0, I1, D0);
		if (Kind == KspCareerCommand::ScienceAnswer)
		{
			bScienceOption = false;
		}
	}
	else if (Verb == TEXT("close"))
	{
		Window = EKspCareerWindow::None;
	}
	else if (Verb == TEXT("back"))
	{
		Close();
		Host.ShowMainMenu();
		return;
	}
	else if (Verb == TEXT("mode"))
	{
		Mode = FCString::Atoi(*Rest);
		CreateRefusal.Reset();
	}
	else if (Verb == TEXT("create"))
	{
		CreateGame();
		return;
	}
	else if (Verb == TEXT("loadsave"))
	{
		LoadSave(Rest);
		return;
	}
	else if (Verb == TEXT("open"))
	{
		OpenBuilding(FCString::Atoi(*Rest));
		return;
	}
	else if (Verb == TEXT("upgrades"))
	{
		Window = EKspCareerWindow::Facilities;
	}
	else if (Verb == TEXT("menu"))
	{
		Leave([this]() { return FKspSceneFlow::ExitToMainMenu(Core()); });
		return;
	}
	else if (Verb == TEXT("leave"))
	{
		Leave([this]() { return FKspSceneFlow::LoadScene(Core(), KspScene::SpaceCenter); });
		return;
	}
	else if (Verb == TEXT("launch"))
	{
		Launch(Rest);
		return;
	}
	else if (Verb == TEXT("proceed") || Verb == TEXT("abort"))
	{
		AnswerLaunch(Verb == TEXT("proceed"));
		return;
	}
	else if (Verb == TEXT("tech"))
	{
		SelectedTech = Rest;
	}
	else if (Verb == TEXT("tab"))
	{
		ContractTab = FCString::Atoi(*Rest);
		DetailsGuid.Reset();
	}
	else if (Verb == TEXT("details"))
	{
		DetailsGuid = DetailsGuid == Rest ? FString() : Rest;
	}
	else if (Verb == TEXT("less") || Verb == TEXT("more"))
	{
		FKspAdminView View;
		if (FKspCareer::Administration(Core(), View))
		{
			if (const FKspStrategyRow* Strategy = View.Strategies.FindByPredicate([&Rest](const FKspStrategyRow& S) { return S.Name == Rest; }))
			{
				const float* Chosen = Commitments.Find(Rest);
				const float Step = Verb == TEXT("more") ? 0.05f : -0.05f;
				Commitments.Add(Rest, FMath::Clamp((Chosen ? *Chosen : Strategy->Factor) + Step, 0.05f, View.MaxCommit));
			}
		}
	}
	else if (Verb == TEXT("option"))
	{
		bScienceOption = !bScienceOption;
	}
	Refresh();
}

void FKspCareerShell::OpenBuilding(int32 Building)
{
	Notice.Reset();
	bShowResult = false;
	switch (EBuilding(Building))
	{
	case EBuilding::LaunchPad:
	case EBuilding::Runway:
		Site = FacilityName(EBuilding(Building));
		FKspCareer::Crafts(Core(), EBuilding(Building) == EBuilding::Runway ? EditorFacilitySph : EditorFacilityVab, CraftList);
		Window = EKspCareerWindow::Crafts;
		break;
	case EBuilding::TrackingStation:
		Leave([this]() { return FKspSceneFlow::LoadScene(Core(), KspScene::TrackStation); });
		return;
	case EBuilding::VehicleAssemblyBuilding:
	case EBuilding::SpaceplaneHangar:
	{
		// the click on the building: the ship the editor left there, else an empty one (kspcore_editor.h, KSPCORE_EDITOR_START_BUILDING)
		const int32 Facility = EBuilding(Building) == EBuilding::SpaceplaneHangar ? EditorFacilitySph : EditorFacilityVab;
		Leave([this, Facility]() { return FKspEditor::Open(Core(), Facility, -1); });
		return;
	}
	case EBuilding::ResearchAndDevelopment:
		SelectedTech.Reset();
		Window = EKspCareerWindow::Research;
		break;
	case EBuilding::MissionControl:
		ContractTab = 0;
		DetailsGuid.Reset();
		Window = EKspCareerWindow::Contracts;
		break;
	case EBuilding::AstronautComplex:
		Window = EKspCareerWindow::Crew;
		break;
	case EBuilding::Administration:
		Commitments.Reset();
		Window = EKspCareerWindow::Administration;
		break;
	default:
		break;
	}
	Refresh();
}

// ---- new game, load -----------------------------------------------------------------------------------------------------------

void FKspCareerShell::ReadSaves(TArray<FKspSaveInfo>& Out) const
{
	Out.Reset();
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *FPaths::Combine(SavesDir, TEXT("*")), false, true);
	for (const FString& Folder : Folders)
	{
		if (FPaths::FileExists(FPaths::Combine(SavesDir, Folder, TEXT("persistent.sfs"))))
		{
			Out.Add(FKspCareer::ReadSaveInfo(SavesDir, Folder));
		}
	}
}

bool FKspCareerShell::GiveCareerValues(FKspSim& InCore) const
{
	// core keeps them in its game host, which the first game call makes: after the main menu (capi_career_shell.c)
	FString Error;
	if (PrefabText.IsEmpty())
	{
		return true;
	}
	if (FKspCareer::SetPrefabData(InCore, PrefabText, Error))
	{
		return true;
	}
	UE_LOG(LogKspShell, Error, TEXT("career values refused: %s"), *Error);
	return false;
}

void FKspCareerShell::CreateGame()
{
	TArray<FString> Existing;
	for (const FKspSaveInfo& Save : Saves)
	{
		Existing.Add(Save.Folder);
	}
	CreateRefusal = SaveNameRefusal(Name, Existing);
	if (CreateRefusal.IsEmpty())
	{
		CreateRefusal = ModeRefusal(Mode, PrefabProblem);
	}
	if (!CreateRefusal.IsEmpty())
	{
		Refresh();
		return;
	}
	Screen = EKspCareerScreen::None;
	Notice.Reset();
	Refresh();
	const bool bOk = Host.ChangeScene([this]()
	{
		return FKspCareer::EnsureMainMenu(Core()) && GiveCareerValues(Core()) && FKspCareer::NewGame(Core(), Mode, Name)
			&& FKspSceneFlow::LoadScene(Core(), KspScene::SpaceCenter);
	});
	if (!bOk)
	{
		const FString Why = FKspSim::LastError();
		Host.HideMainMenu();
		OpenNewGame();
		CreateRefusal = Why;
		Refresh();
	}
}

void FKspCareerShell::LoadSave(const FString& Folder)
{
	Screen = EKspCareerScreen::None;
	Notice.Reset();
	Refresh();
	const bool bOk = Host.ChangeScene([this, Folder]()
	{
		return FKspCareer::EnsureMainMenu(Core()) && GiveCareerValues(Core()) && FKspCareer::LoadGame(Core(), Folder)
			&& FKspSceneFlow::LoadScene(Core(), KspScene::SpaceCenter);
	});
	if (!bOk)
	{
		const FString Why = FKspSim::LastError();
		Host.HideMainMenu();
		OpenLoadList();
		Notice = Why;
		Refresh();
	}
}

// ---- the launch ---------------------------------------------------------------------------------------------------------------

void FKspCareerShell::Launch(const FString& CraftPath)
{
	// core's pre-flight checks are the editor's: the craft is opened in a hidden editor scene and launched from there
	const int32 Facility = Site == FacilityName(EBuilding::Runway) ? EditorFacilitySph : EditorFacilityVab;
	Screen = EKspCareerScreen::None;
	Refresh();
	bLaunching = true;
	if (!Host.ChangeScene([this, Facility, CraftPath]() { return FKspCareer::OpenForLaunch(Core(), Facility, CraftPath); }))
	{
		const FString Why = FKspSim::LastError();
		EnterSpaceCenter();
		Notice = Why;
		bShowResult = false;
		Refresh();
	}
}

void FKspCareerShell::LaunchFromEditor()
{
	Screen = EKspCareerScreen::Launch;
	bCheckShown = false;
	Notice.Reset();
	bShowResult = false;
	AfterLaunch(FKspCareer::Launch(Core(), Site));
}

void FKspCareerShell::AfterLaunch(EKspLaunchResult Result)
{
	switch (Result)
	{
	case EKspLaunchResult::Running:
		// the flight scene's load is asked for with a next frame
		Screen = EKspCareerScreen::None;
		bCheckShown = false;
		Refresh();
		Host.ChangeScene(nullptr);
		return;
	case EKspLaunchResult::Asks:
		bCheckShown = FKspCareer::LaunchCheck(Core(), Check);
		if (bCheckShown)
		{
			Refresh();
			return;
		}
		AbortLaunch(TEXT("The launch asks something that cannot be shown."));
		return;
	default:
		AbortLaunch(FKspSim::LastError());
		return;
	}
}

void FKspCareerShell::AnswerLaunch(bool bProceed)
{
	if (bProceed)
	{
		AfterLaunch(FKspCareer::AnswerCheck(Core(), true));
		return;
	}
	const FString Why = StripRichText(Check.Title);
	FKspCareer::AnswerCheck(Core(), false);
	AbortLaunch(Why);
}

void FKspCareerShell::AbortLaunch(const FString& Why)
{
	UE_LOG(LogKspShell, Log, TEXT("launch not made: %s"), *Why);
	bLaunching = false;
	bCheckShown = false;
	Notice = Why;
	bShowResult = false;
	LeaveEditorFrames = 3;
	Refresh();
}

// ---- the sim subsystem's view -------------------------------------------------------------------------------------------------

void FKspCareerShell::BeforeFrame(const FKspInputFrame& Input, double Dt)
{
	if (Screen != EKspCareerScreen::SpaceCenter || Input.bUiHoverLock)
	{
		return;
	}
	if ((Input.MouseButtonsHeld & RightButton) != 0)
	{
		// a quarter of a degree per pixel
		Yaw += 0.25 * Input.MouseDelta.X;
		Pitch = FMath::Clamp(Pitch - 0.25 * Input.MouseDelta.Y, KspSpaceCenterCamera::MinPitch, KspSpaceCenterCamera::MaxPitch);
	}
	if (Input.MouseWheel != 0.0f)
	{
		Distance = FMath::Clamp(Distance * (Input.MouseWheel > 0.0f ? 1.0 / 1.15 : 1.15), KspSpaceCenterCamera::MinDistance,
			KspSpaceCenterCamera::MaxDistance);
	}
}

void FKspCareerShell::Place()
{
	// the hidden editor and the tracking station draw nothing
	if (Screen == EKspCareerScreen::SpaceCenter)
	{
		Sim.PresentSpaceCenter(Yaw, Pitch, Distance);
	}
}

bool FKspCareerShell::IsPointerOverUi() const
{
	return (WindowWidget && WindowWidget->IsPointerOver()) || (BarWidget && BarWidget->IsPointerOver());
}
