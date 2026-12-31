#include "KspEditorScreen.h"

#include "KspPartWindowHost.h"
#include "KspTutorialHost.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "KspCamera.h"
#include "KspCareer.h"
#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspPartModel.h"
#include "KspPartWindow.h"
#include "KspToolsHost.h"
#include "Widgets/Layout/SBox.h"
#include "KspShell.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Widgets/SOverlay.h"

namespace
{
	constexpr int32 KeyMouseLeft = 323, KeyMouseRight = 324;
	/** The editor camera's near plane: core sends none there. */
	constexpr double DefaultNearClipCm = 10.0;
}

FKspEditorScreen::FKspEditorScreen(UKspSimSubsystem& InSim)
	: Sim(InSim)
{
	FString Art = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
	FParse::Value(FCommandLine::Get(), TEXT("KspHudAssets="), Art);
	HallAssets = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
	FParse::Value(FCommandLine::Get(), TEXT("KspHallAssets="), HallAssets);
	const TSharedRef<FKspHudAssets> Assets = MakeShared<FKspHudAssets>(Art);
	Ui = SNew(SKspEditorUi, Assets, [this](FName Name, int32 A, int32 B, const FString& Text) { Act(Name, A, B, Text); });
	Ui->IconFor = [this](uint32 ModelId) { return PartIcons.Icon(ModelId); };
	Window = SNew(SKspPartWindow, &Assets.Get())
		.OnPressed(FKspPartEventPressed::CreateLambda([this](int32 Module, const FString& Event)
		{
			if (FKspSim* Core = Sim.MutableSim())
			{
				Core->PressPartEvent(WindowPart, Module, Event);
			}
		}))
		.OnField(FKspPartFieldChanged::CreateLambda([this](int32 Module, const FString& Name, double Value, bool)
		{
			if (FKspSim* Core = Sim.MutableSim())
			{
				Core->SetPartField(WindowPart, Module, Name, Value);
			}
		}))
		.OnFlow(FKspPartFlowPressed::CreateLambda([this](const FString& Resource, bool bOpen)
		{
			if (FKspSim* Core = Sim.MutableSim())
			{
				Core->SetPartResourceFlow(WindowPart, Resource, bOpen);
			}
		}))
		.OnColour(FKspPartColourPicked::CreateLambda([this](int32 Module, const FLinearColor& Colour)
		{
			if (FKspSim* Core = Sim.MutableSim())
			{
				Core->SetPartColor(WindowPart, Module, Colour);
			}
		}))
		.OnClosed(FSimpleDelegate::CreateLambda([this]() { WindowPart = 0; }))
		.OnAmount(FKspPartAmountChanged::CreateLambda([this](const FString& Resource, double Fraction)
		{
			if (FKspSim* Core = Sim.MutableSim())
			{
				FKspEditor::Command(*Core, KspEditorCmd::ResourceAmount, int32(WindowPart), 0, Resource, Fraction);
			}
		}))
		.OnVariant(FKspPartVariantPressed::CreateLambda([this](int32 Index)
		{
			if (FKspSim* Core = Sim.MutableSim())
			{
				FKspEditor::Command(*Core, KspEditorCmd::Variant, int32(WindowPart), Index);
			}
		}));
	Window->SetVisibility(EVisibility::Collapsed);
	ToolAssets = Assets;
	Ui->WindowLayer->AddSlot()[SAssignNew(CatcherBox, SBox).Visibility(EVisibility::SelfHitTestInvisible)];
	Window->SetTopKeep(SKspEditorUi::TopKeep());
	Ui->WindowLayer->AddSlot()[Window.ToSharedRef()];
	Ui->WindowLayer->AddSlot()[SAssignNew(CursorBox, SBox).Visibility(EVisibility::SelfHitTestInvisible)];
}

FKspEditorScreen::~FKspEditorScreen()
{
	if (InViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
	}
	if (AKspCamera* Actor = CameraActor.Get())
	{
		Actor->Destroy();
	}
	Hall.Destroy();
	Inside.Destroy();
	PartIcons.Destroy();
	// the widgets keep callbacks into this object, and Slate may keep the widgets for the rest of an event (a text field that loses the keyboard
	// because it was taken off the screen commits its text)
	if (Ui)
	{
		Ui->Disconnect();
		Ui->SetVisibility(EVisibility::Collapsed);
	}
	Window->SetEnabled(false);
}

bool FKspEditorScreen::IsPointerOverUi() const
{
	return Ui->IsPointerOverUi() || (WindowPart != 0 && Window->IsPointerOver());
}

void FKspEditorScreen::BeforeFrame(const FKspInputFrame& Input, double Dt)
{
	FKspSim* Core = Sim.MutableSim();
	if (!Core)
	{
		return;
	}
	// VABCamera / SPHCamera in core move the view from the input frame; a held view is set here instead
	Core->EnableSceneCameras(!Held.IsSet());
	if (Held.IsSet())
	{
		FKspEditor::SetCamera(*Core, Held->GetLocation(), Held->GetRotation(), Shot.VerticalFov, DefaultNearClipCm);
	}
	if (!bBuilt)
	{
		return;
	}
	// an open question takes the keyboard as a text field does: Delete must not remove a part behind it
	const bool bFocus = Ui->HasTextFocus() || Shown.bOpen;
	if (bFocus != bTextFocus)
	{
		bTextFocus = bFocus;
		FKspEditor::Command(*Core, KspEditorCmd::TextFocus, bFocus ? 1 : 0);
	}
	if (!Shown.bOpen)
	{
		HandlePartWindow(Input);
	}
}

void FKspEditorScreen::HandlePartWindow(const FKspInputFrame& Input)
{
	// UIPartActionController.cs:390-430: a short right click on a part opens its window, a click beside every part closes it
	const bool bOverUi = Input.bUiHoverLock || IsPointerOverUi();
	if (State.bActions)
	{
		// EditorActionGroups.Update: a click on a part selects it (with the modifier key also), a click beside every part clears
		if (Input.KeysDown.Contains(KeyMouseLeft) && !bOverUi && Sim.MutableSim())
		{
			FKspEditor::Command(*Sim.MutableSim(), KspEditorCmd::ActionPart, int32(Data.View.HoveredId),
				int32(FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown()));
		}
		return;
	}
	if (Input.KeysDown.Contains(KeyMouseRight) && !bOverUi)
	{
		RightDown = FPlatformTime::Seconds();
		RightAt = Input.MousePosition;
	}
	if (Input.KeysUp.Contains(KeyMouseRight) && RightDown >= 0.0)
	{
		const bool bClick = FPlatformTime::Seconds() - RightDown < 0.4 && FVector2D::Distance(RightAt, Input.MousePosition) < 6.0;
		RightDown = -1.0;
		if (bClick && !bOverUi)
		{
			WindowPart = Data.View.HoveredId;
			// Unity's mouse origin is bottom left
			WindowAt = FVector2D(Input.MousePosition.X / FMath::Max(1.0, double(Input.ScreenWidth)),
				1.0 - Input.MousePosition.Y / FMath::Max(1.0, double(Input.ScreenHeight)));
			Window->SetPosition(WindowAt);
			bPlaceWindow = true;
		}
	}
	if (Input.KeysDown.Contains(KeyMouseLeft) && !bOverUi && Data.View.HoveredId == 0)
	{
		WindowPart = 0;
	}
}

void FKspEditorScreen::UpdateWindow()
{
	FKspSim* Core = Sim.MutableSim();
	const FKspEditorPart* Part = WindowPart ? Data.View.Parts.FindByPredicate([this](const FKspEditorPart& P) { return P.Id == WindowPart; }) : nullptr;
	if (!Part || !Core || (Part->Flags & KspEditorPartFlag::Held) != 0)
	{
		WindowPart = 0;
		Window->SetVisibility(EVisibility::Collapsed);
		return;
	}
	TArray<FKspPartWindowItem> Items;
	TArray<FKspPartResourceRow> Resources;
	Core->ReadPartWindow(WindowPart, Items);
	Core->ReadPartResources(WindowPart, Resources);
	FString Title = Part->Name;
	if (const FKspEditorPartInfo* Info = Data.Parts.FindByPredicate([Part](const FKspEditorPartInfo& I) { return I.Name == Part->Name; }))
	{
		Title = Info->Title;
	}
	Window->SetVisibility(EVisibility::SelfHitTestInvisible);
	if (bPlaceWindow)
	{
		bPlaceWindow = false;
		PlaceWindow(*Core);
	}
	TArray<FKspEditorVariant> Variants;
	FKspEditor::Variants(*Core, WindowPart, Variants);
	Window->SetVariants(Variants);
	if (const FKspLamp* Lamp = Core->Lamps().FindByPredicate([Id = WindowPart](const FKspLamp& L) { return L.PartId == Id; }))
	{
		Window->SetColour(Lamp->Color);
	}
	Window->Update(Title, Items, Resources);
	if (FKspToolsHost* Tools = Sim.GetToolsHost())
	{
		Window->SetExtra(Tools->PartInventory(WindowPart));
	}
}

void FKspEditorScreen::PlaceWindow(const FKspSim& Core)
{
	// UIPartActionWindow.cs:1911-1929: right of a part that is right of the root part on screen, else left (KSP draws lots when they line up, as
	// the root's own window does; here it goes right)
	const auto Where = [this, &Core](uint32 Id, FVector2D& Out)
	{
		const FKspPartState* Found = Core.Parts().FindByPredicate([Id](const FKspPartState& P) { return P.Id == Id; });
		int32 Width = 0, Height = 0;
		if (APlayerController* Controller = Sim.GetWorld() ? Sim.GetWorld()->GetFirstPlayerController() : nullptr)
		{
			Controller->GetViewportSize(Width, Height);
		}
		return Found && Shot.bValid && FKspPartWindowHost::Project(Found->Position, Shot.Position, Shot.Rotation, Shot.VerticalFov,
			Width > 0 && Height > 0 ? double(Width) / Height : 16.0 / 9.0, Out);
	};
	FVector2D At, Root(0.5, 0.5);
	if (Where(WindowPart, At))
	{
		Where(Data.View.RootId, Root);
		Window->SetBeside(At, At.X > Root.X - 0.001);
	}
}

void FKspEditorScreen::UpdateTools(const TSharedPtr<FKspHudAssets>& Assets)
{
	FKspToolsHost* Tools = Sim.GetToolsHost();
	if (!Tools || !Sim.MutableSim())
	{
		return;
	}
	// a single part the editor holds can be clicked into a slot
	FString Carried;
	bool bHolds = false;
	if (const FKspEditorPart* Part = Data.View.Parts.FindByPredicate([](const FKspEditorPart& P) { return (P.Flags & KspEditorPartFlag::Held) != 0; }))
	{
		bHolds = true;
		if (!Data.View.Parts.ContainsByPredicate([Part](const FKspEditorPart& P) { return P.ParentId == Part->Id && P.Id != Part->Id; }))
		{
			Carried = Part->Name;
		}
	}
	Tools->Update({ Sim.GetWorld(), Sim.MutableSim(), Assets, &Sim.EnsurePartAssets(), nullptr, true, Carried, bHolds });
	const auto Place = [](const TSharedPtr<SBox>& Box, const TSharedPtr<SWidget>& Widget)
	{
		if (Box && Widget && Box->GetChildren()->GetChildAt(0) != Widget)
		{
			Box->SetContent(Widget.ToSharedRef());
		}
	};
	Place(CatcherBox, Tools->Catcher());
	Place(CursorBox, Tools->Cursor());
}

void FKspEditorScreen::RefreshList(bool bForce)
{
	FKspSim* Core = Sim.MutableSim();
	const bool bFirst = Data.View.State == TEXT("st_podSelect");
	// a lesson's pages change which parts the list may show (EditorPartCatalog's lesson filter): read again with every page
	const FKspTutorialHost* Lesson = Sim.GetTutorial();
	const FString Page = Lesson && Lesson->HasLesson() ? Lesson->GetState().Page : FString();
	State.bLesson = !Page.IsEmpty();
	const FString Key = FString::Printf(TEXT("%d %d %d %d %s %d %d %s"), State.Group, State.Category, State.Sort, int32(State.bDescending), *State.Search,
		int32(bFirst), int32(Data.View.PartCount == 0), *Page);
	if (!bForce && !bListDirty && Key == ListKey)
	{
		return;
	}
	ListKey = Key;
	bListDirty = false;
	FKspEditor::Categories(*Core, State.Group, Data.Categories);
	// in a lesson the player's category stays, empty or not, as KSP's list does: a page may wait for the player to open one
	if (!Data.Categories.IsEmpty() && !Data.Categories.ContainsByPredicate([this, &Page](const FKspEditorCategory& C)
		{
			return C.Index == State.Category && (C.PartCount > 0 || !Page.IsEmpty());
		}))
	{
		if (const FKspEditorCategory* First = Data.Categories.FindByPredicate([](const FKspEditorCategory& C) { return C.PartCount > 0; }))
		{
			State.Category = First->Index;
		}
	}
	FKspEditorPartQuery Query;
	Query.Group = State.Group;
	Query.Category = State.Category;
	Query.Search = State.Search;
	Query.Sort = State.Sort;
	Query.bDescending = State.bDescending;
	FKspEditor::Parts(*Core, Query, Data.Parts);
}

void FKspEditorScreen::Refresh()
{
	FKspSim* Core = Sim.MutableSim();
	if (!FKspEditor::Get(*Core, Data.View))
	{
		return;
	}
	FKspEditor::Staging(*Core, Data.Staging);
	FKspEditor::Crew(*Core, Data.Seats);
	FKspEditor::CrewAvailable(*Core, Data.Kerbals);
	FKspEditor::Report(*Core, Data.Concerns);
	FKspEditor::Messages(*Core, Data.Messages);
	RefreshList(false);
	FKspEditor::Actions(*Core, State.bActions, Data.Actions);
	// reading the list reads every file: only when it can have changed
	if (State.Tab == 3 && bSubsDirty)
	{
		bSubsDirty = false;
		FKspEditor::Subassemblies(*Core, Data.Subassemblies);
	}
}

int32 FKspEditorScreen::BuildingLevel(int32 Facility) const
{
	FKspSim* Core = Sim.MutableSim();
	FKspScStatus Status;
	FKspFacility Building;
	// funds: a career, where the space center's buildings are bought level by level
	if (!Core || !FKspCareer::Status(*Core, Status) || !Status.bHasFunds ||
		!FKspCareer::Facility(*Core, Facility == 2 ? TEXT("SpaceplaneHangar") : TEXT("VehicleAssemblyBuilding"), Building) || !Building.bHasLevels)
	{
		return -1;
	}
	return Building.Level;
}

void FKspEditorScreen::EnterHall(UWorld* World)
{
	BuiltFacility = Data.View.Facility;
	BrowserFacility = BuiltFacility;
	const int32 Level = BuildingLevel(BuiltFacility);
	if (!Sim.IsPresenting())
	{
		return;
	}
	Hall.Destroy();
	const bool bGame = Inside.Build(World, HallAssets, BuiltFacility, Level);
	if (!bGame && !FKspEditorHall::Available(HallAssets))
	{
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			UE_LOG(LogKspShell, Warning, TEXT("no editor_halls in %s: the plain grey hall (run ue5/Tools/extract_editor_halls.py)"), *HallAssets);
		}
	}
	Hall.Build(World, BuiltFacility, !bGame);
}

void FKspEditorScreen::Place()
{
	FKspSim* Core = Sim.MutableSim();
	UWorld* World = Sim.GetWorld();
	if (!Core || Core->CurrentScene() != KspScene::Editor)
	{
		return;
	}
	Refresh();
	State.bCom = Data.View.bComShown;
	// OnEditorRestart and a deleted root part switch the markers off (EditorVesselOverlays.cs:74-90)
	if (Data.View.PartCount == 0)
	{
		State.bCot = State.bCol = false;
	}
	const bool bPresent = Sim.IsPresenting();
	if (!Data.View.bValid)
	{
		return;
	}
	if (!bBuilt || BuiltFacility != Data.View.Facility)
	{
		bBuilt = true;
		EnterHall(World);
	}
	if (Held.IsSet())
	{
		Shot.bValid = true;
		Shot.Position = Held->GetLocation();
		Shot.Rotation = Held->GetRotation();
	}
	else if (const FKspSceneCamera Now = Core->SceneCamera(); Now.bValid && Now.Kind != 3)
	{
		Shot = Now;
	}
	if (HighlightConcern >= 0 && Data.Concerns.IsValidIndex(HighlightConcern))
	{
		for (FKspEditorPart& Part : Data.View.Parts)
		{
			if (Data.Concerns[HighlightConcern].PartIds.Contains(Part.Id))
			{
				Part.Highlight = FLinearColor(1.0f, 0.5f, 0.0f, 1.0f);
			}
		}
	}
	for (FKspEditorPart& Part : Data.View.Parts)
	{
		if (Data.Actions.Selected.Contains(Part.Id))
		{
			Part.Highlight = FLinearColor(0.0f, 1.0f, 0.0f, 1.0f);
		}
	}
	if (bPresent)
	{
		Sim.PlaceEditorParts();
		Hall.Update(Data.View, { State.bCom, State.bCot, State.bCol });
		Hall.UpdateParts(Data.View, Sim);
		Inside.Update(Shot.Position);
		// the ship's shadow: under what is attached
		FBox Ship(ForceInit);
		for (const FKspEditorPart& Part : Data.View.Parts)
		{
			const FKspPartInstance* Instance = (Part.Flags & KspEditorPartFlag::Detached) == 0 && Part.Opacity >= 1.0f ? Sim.GetPartInstance(Part.Id) : nullptr;
			if (!Instance)
			{
				continue;
			}
			for (const TWeakObjectPtr<USceneComponent>& Node : Instance->Nodes)
			{
				const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Node.Get());
				if (Mesh && Mesh->IsVisible())
				{
					Ship += Mesh->Bounds.GetBox();
				}
			}
		}
		Inside.SetShadow(Ship);
		AKspCamera* Actor = CameraActor.Get();
		if (!Actor)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags = RF_Transient;
			Actor = World->SpawnActor<AKspCamera>(Params);
			CameraActor = Actor;
		}
		FKspCameraState Pose;
		Pose.bValid = true;
		Pose.Position = Shot.Position;
		Pose.Rotation = Shot.Rotation;
		Pose.VerticalFov = Shot.VerticalFov;
		Pose.NearClip = float(DefaultNearClipCm / FKspAxis::CmPerMetre);
		Actor->Apply(Pose, FKspRenderAnchor());
		if (APlayerController* Controller = World->GetFirstPlayerController())
		{
			if (Controller->GetViewTarget() != Actor)
			{
				Controller->SetViewTarget(Actor);
			}
			Sim.ApplyCursorLock(*Controller);
		}
		PartIcons.Tick(World, Sim.EnsurePartAssets(), 3);
		ShowWidgets();
	}
	if (bCheckShown || (Shown.bOpen == false && Pending == TEXT("Launch")))
	{
		ShowCheck();
	}
	UpdateTools(ToolAssets);
	UpdateWindow();
	Ui->Update(Data, State, Shown);
}

void FKspEditorScreen::ShowWidgets()
{
	UWorld* World = Sim.GetWorld();
	APlayerController* Controller = World->GetFirstPlayerController();
	if (!InViewport && Controller && GEngine->GameViewport && World->GetGameViewport() == GEngine->GameViewport)
	{
		InViewport = Ui;
		GEngine->GameViewport->AddViewportWidgetContent(InViewport.ToSharedRef(), 10);
		Controller->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Controller->SetInputMode(Mode);
	}
}

void FKspEditorScreen::ShowActions(bool bOpen)
{
	State.bActions = bOpen;
	WindowPart = 0;
	const int32 Back = State.Tab == 1 ? KspEditorScreen::Crew : KspEditorScreen::Parts;
	FKspEditor::Command(*Sim.MutableSim(), KspEditorCmd::Screen, bOpen ? KspEditorScreen::Actions : Back);
}

void FKspEditorScreen::HoldView(const FVector& Location, const FQuat& Rotation)
{
	Held = FTransform(Rotation, Location);
	Shot.bValid = true;
	Shot.Position = Location;
	Shot.Rotation = Rotation;
}

void FKspEditorScreen::Ask(const FString& Title, const FString& Message, const TArray<TPair<FName, FString>>& Buttons)
{
	Shown = FKspEditorDialog();
	Shown.bOpen = true;
	Shown.Title = Title;
	Shown.Message = Message;
	Shown.Buttons = Buttons;
}

void FKspEditorScreen::Refused(const TCHAR* Title)
{
	Pending = NAME_None;
	Ask(Title, FKspSim::LastError(), { { "cancel", TEXT("Close") } });
}

void FKspEditorScreen::OpenBrowser(int32 Facility)
{
	BrowserFacility = Facility;
	Shown = FKspEditorDialog();
	Shown.bOpen = true;
	Shown.bBrowser = true;
	Shown.Title = Facility == 2 ? TEXT("Spaceplane Hangar craft") : TEXT("Vehicle Assembly Building craft");
	FKspEditor::Crafts(*Sim.MutableSim(), Facility, Shown.Crafts);
	if (Shown.Crafts.IsEmpty())
	{
		Shown.Message = TEXT("No saved craft.");
	}
	Shown.Buttons = { { "vab", TEXT("VAB") }, { "sph", TEXT("SPH") }, { "cancel", TEXT("Cancel") } };
}

void FKspEditorScreen::Load(const FString& Path, bool bMerge)
{
	CloseDialog();
	if (!FKspEditor::LoadCraft(*Sim.MutableSim(), Path, bMerge))
	{
		Ask(TEXT("Could not load the craft"), FKspSim::LastError(), { { "cancel", TEXT("Close") } });
		return;
	}
	bListDirty = true;
}

void FKspEditorScreen::TryLaunch()
{
	Pending = "Launch";
	const int32 Result = FKspEditor::Launch(*Sim.MutableSim());
	if (Result == 0)
	{
		Refused(TEXT("Launch failed"));
	}
	else if (Result == 2)
	{
		ShowCheck();
	}
	else
	{
		Pending = NAME_None;
	}
}

void FKspEditorScreen::ShowCheck()
{
	FKspEditorCheck Check;
	if (!FKspEditor::Check(*Sim.MutableSim(), Check))
	{
		if (bCheckShown)
		{
			bCheckShown = false;
			CloseDialog();
		}
		return;
	}
	if (bCheckShown && Shown.Message == KspPlainText(Check.Description))
	{
		return;
	}
	bCheckShown = true;
	TArray<TPair<FName, FString>> Buttons;
	if (!Check.Proceed.IsEmpty())
	{
		Buttons.Add({ "proceed", KspPlainText(Check.Proceed) });
	}
	Buttons.Add({ "abort", Check.Abort.IsEmpty() ? FString(TEXT("Abort")) : KspPlainText(Check.Abort) });
	Ask(KspPlainText(Check.Title), KspPlainText(Check.Description), Buttons);
}

void FKspEditorScreen::Act(FName Name, int32 A, int32 B, const FString& Text)
{
	FKspSim* Core = Sim.MutableSim();
	if (!Core || Core->CurrentScene() != KspScene::Editor)
	{
		return;
	}
	const auto Command = [Core](int32 Kind, int32 I0 = 0, int32 I1 = 0, const FString& T = FString()) { FKspEditor::Command(*Core, Kind, I0, I1, T); };
	const auto Unsaved = [this](const FName& What)
	{
		Pending = What;
		Ask(TEXT("Unsaved changes"), TEXT("The vessel has changes that are not saved."),
			{ { "discard", TEXT("Discard them") }, { "savefirst", TEXT("Save first") }, { "cancel", TEXT("Cancel") } });
	};
	// a carried inventory part clicked on the part list is thrown away, as the editor's own held part is
	if ((Name == "PartIcon" || Name == "ListClick") && Sim.GetToolsHost() && Sim.GetToolsHost()->Carries())
	{
		FKspTools::Discard(*Core);
		return;
	}
	if (Name == "PartIcon")
	{
		Command(KspEditorCmd::PartIcon, 0, 0, Text);
	}
	else if (Name == "ListClick")
	{
		Command(KspEditorCmd::ListClick);
	}
	else if (Name == "Mode")
	{
		Command(KspEditorCmd::Mode, A);
	}
	else if (Name == "Symmetry")
	{
		Command(KspEditorCmd::Symmetry, A);
	}
	else if (Name == "SymmetrySpace")
	{
		Command(KspEditorCmd::SymmetrySpace);
	}
	else if (Name == "AngleSnap")
	{
		Command(KspEditorCmd::AngleSnap);
	}
	else if (Name == "Undo")
	{
		Command(KspEditorCmd::Undo);
		WindowPart = 0;
	}
	else if (Name == "Redo")
	{
		Command(KspEditorCmd::Redo);
		WindowPart = 0;
	}
	else if (Name == "ShipName")
	{
		Command(KspEditorCmd::ShipName, 0, 0, Text);
	}
	else if (Name == "Description")
	{
		Command(KspEditorCmd::Description, 0, 0, Text);
	}
	else if (Name == "DescriptionToggle")
	{
		State.bDescription = !State.bDescription;
	}
	else if (Name == "Group")
	{
		State.Group = A;
		State.Category = 0;
	}
	else if (Name == "Category")
	{
		State.Group = A;
		State.Category = B;
		State.Search.Reset();
	}
	else if (Name == "Search")
	{
		State.Search = Text;
	}
	else if (Name == "Sort")
	{
		State.Sort = A;
	}
	else if (Name == "Descend")
	{
		State.bDescending = !State.bDescending;
	}
	else if (Name == "Actions")
	{
		ShowActions(!State.bActions);
	}
	else if (Name == "ActionGroup")
	{
		Command(KspEditorCmd::ActionGroup, A, B);
	}
	else if (Name == "ActionAdd")
	{
		Command(KspEditorCmd::ActionAdd, A, B, Text);
	}
	else if (Name == "ActionRemove")
	{
		Command(KspEditorCmd::ActionRemove, A, B, Text);
	}
	else if (Name == "ActionReset")
	{
		Command(KspEditorCmd::ActionReset, A);
	}
	else if (Name == "SubSave")
	{
		const FString Title = Text.TrimStartAndEnd();
		const int32 Result = Title.IsEmpty() ? -1 : FKspEditor::SaveSubassembly(*Core, Title, FString(), false);
		if (Result == -1)
		{
			Ask(TEXT("Not saved"), TEXT("Give the subassembly a name."), { { "cancel", TEXT("Close") } });
		}
		else if (Result == 2)
		{
			PendingPath = Title;
			Pending = "SubOverwrite";
			Ask(TEXT("Overwrite?"), FString::Printf(TEXT("A subassembly named %s exists already."), *Title), { { "sub_overwrite", TEXT("Overwrite") }, { "cancel", TEXT("Cancel") } });
		}
		else if (Result != 1)
		{
			Refused(TEXT("Not saved"));
		}
		bSubsDirty = true;
	}
	else if (Name == "SubLoad" && Data.Subassemblies.IsValidIndex(A))
	{
		const int32 Result = FKspEditor::LoadSubassembly(*Core, Data.Subassemblies[A].Path);
		if (Result == 2)
		{
			PendingSub = A;
			Ask(TEXT("Replace it?"), FString::Printf(TEXT("A part is selected. Save its branch over %s?"), *Data.Subassemblies[A].Name),
				{ { "sub_replace", TEXT("Save over it") }, { "cancel", TEXT("Cancel") } });
		}
		else if (Result != 1)
		{
			Refused(TEXT("Could not take it"));
		}
	}
	else if (Name == "SubDelete" && Data.Subassemblies.IsValidIndex(A))
	{
		PendingSub = A;
		Ask(TEXT("Delete the subassembly?"), Data.Subassemblies[A].Name, { { "sub_delete", TEXT("Delete") }, { "cancel", TEXT("Cancel") } });
	}
	else if (Name == "Tab")
	{
		State.bActions = false;
		bSubsDirty = true;
		State.Tab = A;
		HighlightConcern = -1;
		// the tabs are EditorScreens: the crew tab locks the building
		Command(KspEditorCmd::Screen, A == 1 ? KspEditorScreen::Crew : KspEditorScreen::Parts);
	}
	else if (Name == "Highlight")
	{
		HighlightConcern = HighlightConcern == A ? -1 : A;
	}
	else if (Name == "Overlay")
	{
		if (A == 0)
		{
			// EditorVesselOverlays.ToggleCoM (EditorVesselOverlays.cs:117): core holds it, shown by the view's com_shown
			Command(KspEditorCmd::ComMarker);
		}
		else if (Data.View.PartCount > 0)
		{
			// ToggleCoT, ToggleCoL (:126, :135): only with a part
			bool& Flag = A == 1 ? State.bCot : State.bCol;
			Flag = !Flag;
		}
	}
	else if (Name == "StageAdd")
	{
		Command(KspEditorCmd::StageAdd, A);
	}
	else if (Name == "StageRemove")
	{
		Command(KspEditorCmd::StageRemove, A);
	}
	else if (Name == "StageMove")
	{
		Command(KspEditorCmd::StageMovePart, A, B);
	}
	else if (Name == "CrewAssign")
	{
		FKspEditor::CrewAssign(*Core, uint32(A), B, Text);
	}
	else if (Name == "CrewAction")
	{
		FKspEditor::CrewAction(*Core, A);
	}
	else if (Name == "LaunchSite")
	{
		const int32 N = Data.View.LaunchSites.Num();
		for (int32 I = 0; I < N; ++I)
		{
			if (Data.View.LaunchSites[I].Name == Data.View.LaunchSite)
			{
				Command(KspEditorCmd::LaunchSite, 0, 0, Data.View.LaunchSites[(I + 1) % N].Name);
				break;
			}
		}
	}
	else if (Name == "New")
	{
		const int32 Result = FKspEditor::NewShip(*Core, false);
		if (Result == 2)
		{
			Unsaved("New");
		}
		else if (Result != 1)
		{
			Refused(TEXT("No new ship"));
		}
		bListDirty = true;
	}
	else if (Name == "Exit")
	{
		const int32 Result = FKspEditor::Exit(*Core, false);
		if (Result == 2)
		{
			Unsaved("Exit");
		}
		else if (Result != 1)
		{
			Refused(TEXT("Could not leave the editor"));
		}
	}
	else if (Name == "Open")
	{
		OpenBrowser(Data.View.Facility);
	}
	else if (Name == "Save")
	{
		const int32 Result = FKspEditor::Save(*Core, false);
		if (Result != 1 && Result != 2)
		{
			Refused(TEXT("Not saved"));
		}
		else if (Result == 2)
		{
			Pending = "Overwrite";
			Ask(TEXT("Overwrite?"), FString::Printf(TEXT("A craft named %s exists already."), *Data.View.ShipName),
				{ { "overwrite", TEXT("Overwrite") }, { "cancel", TEXT("Cancel") } });
		}
	}
	else if (Name == "Launch")
	{
		TryLaunch();
	}
	else if (Name == "CraftLoad" && Shown.Crafts.IsValidIndex(A))
	{
		PendingPath = Shown.Crafts[A].Path;
		bPendingMerge = B != 0;
		if (!bPendingMerge && Data.View.bUnsaved && Data.View.PartCount > 0)
		{
			Pending = "Load";
			Ask(TEXT("Unsaved changes"), TEXT("The vessel has changes that are not saved."), { { "discard", TEXT("Discard them") }, { "cancel", TEXT("Cancel") } });
		}
		else
		{
			Load(PendingPath, bPendingMerge);
		}
	}
	else if (Name == "Dialog")
	{
		const FName Which(*Text);
		if (Which == "cancel")
		{
			CloseDialog();
		}
		else if (Which == "sub_overwrite")
		{
			CloseDialog();
			if (FKspEditor::SaveSubassembly(*Core, PendingPath, FString(), true) != 1)
			{
				Refused(TEXT("Not saved"));
			}
			bSubsDirty = true;
		}
		else if ((Which == "sub_replace" || Which == "sub_delete") && Data.Subassemblies.IsValidIndex(PendingSub))
		{
			const FKspEditorCraft Entry = Data.Subassemblies[PendingSub];
			CloseDialog();
			const bool bDone = Which == "sub_delete" ? FKspEditor::DeleteSubassembly(*Core, Entry.Path)
				: FKspEditor::SaveSubassembly(*Core, Entry.Name, Entry.Description, true) == 1;
			if (!bDone)
			{
				Refused(Which == "sub_delete" ? TEXT("Not deleted") : TEXT("Not saved"));
			}
			bSubsDirty = true;
		}
		else if (Which == "vab" || Which == "sph")
		{
			OpenBrowser(Which == "sph" ? 2 : 1);
		}
		else if (Which == "proceed" || Which == "abort")
		{
			CloseDialog();
			bCheckShown = false;
			Pending = "Launch";
			const int32 Result = FKspEditor::CheckAnswer(*Core, Which == "proceed");
			if (Which == "abort" || Result != 2)
			{
				Pending = NAME_None;
			}
			if (Which == "proceed" && Result != 1 && Result != 2)
			{
				Refused(TEXT("Launch failed"));
			}
		}
		else if (Which == "overwrite")
		{
			CloseDialog();
			if (FKspEditor::Save(*Core, true) != 1)
			{
				Refused(TEXT("Not saved"));
			}
		}
		else if (Which == "discard" || Which == "savefirst")
		{
			const FName What = Pending;
			if (Which == "savefirst")
			{
				const int32 Saved = FKspEditor::Save(*Core, false);
				if (Saved != 1)
				{
					CloseDialog();
					Act("Save", 0, 0, FString());
					return;
				}
			}
			CloseDialog();
			if (What == "New")
			{
				if (FKspEditor::NewShip(*Core, true) != 1)
				{
					Refused(TEXT("No new ship"));
				}
				bListDirty = true;
			}
			else if (What == "Exit")
			{
				if (FKspEditor::Exit(*Core, true) != 1)
				{
					Refused(TEXT("Could not leave the editor"));
				}
			}
			else if (What == "Load")
			{
				Load(PendingPath, bPendingMerge);
			}
		}
	}
}
