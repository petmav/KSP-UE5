#include "KspToolsHost.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "KspEditor.h"
#include "KspEvaHost.h"
#include "KspHudAssets.h"
#include "KspSceneFlow.h"
#include "KspScreenLayers.h"
#include "KspView.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** Part pictures rendered per frame. */
	constexpr int32 IconBudget = 2;

	/** The whole screen while a part is carried: a press or the end of a drag beside every slot. */
	class SKspDropCatcher : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspDropCatcher) {}
			SLATE_EVENT(FSimpleDelegate, OnDown)
			SLATE_EVENT(FSimpleDelegate, OnUp)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Down = Args._OnDown;
			Up = Args._OnUp;
		}
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override { return Button(Event, Down); }
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override { return Button(Event, Up); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 Layer, const FWidgetStyle&, bool) const override
		{
			return Layer;
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	private:
		FReply Button(const FPointerEvent& Event, const FSimpleDelegate& Delegate)
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
			{
				return FReply::Unhandled();
			}
			Delegate.ExecuteIfBound();
			return FReply::Handled();
		}
		FSimpleDelegate Down, Up;
	};

	/** A child's place in this widget for the pointer, so that a picture follows it. */
	class SKspAtPointer : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspAtPointer) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			ChildSlot.HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([this]()
			{
				const FVector2D At = FSlateApplication::IsInitialized()
					? FVector2D(GetTickSpaceGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos())) : FVector2D::ZeroVector;
				return FMargin(float(At.X) - 32.0f, float(At.Y) - 32.0f, 0.0f, 0.0f);
			}))[Args._Content.Widget];
		}
	};

	FSlateColor Panel()
	{
		return FSlateColor(FLinearColor(0.035f, 0.039f, 0.047f, 0.96f));
	}
}

bool FKspToolsHost::Ghost(const FKspSim& Sim, FKspPartState& Out)
{
	FKspPlacement P;
	if (!FKspTools::Placement(Sim, P) || !P.bReady)
	{
		return false;
	}
	Out = FKspPartState();
	Out.Id = GhostId;
	Out.ModelId = FKspTools::ModelId(P.PartName);
	Out.Position = P.Position;
	Out.Rotation = P.Rotation;
	// ModuleInventoryPart's placement highlight: Highlighter.colorPartHighlightDefault where it can be put down, else colorPartEditorDetached
	Out.RimColor = P.bOk ? FLinearColor(0.0f, 1.0f, 0.0f, 1.0f) : FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);
	return true;
}

const FSlateBrush* FKspToolsHost::Picture(const FString& PartName)
{
	uint32* Id = ModelIds.Find(PartName);
	if (!Id)
	{
		Id = &ModelIds.Add(PartName, FKspTools::ModelId(PartName));
	}
	return *Id ? Icons.Icon(*Id) : nullptr;
}

TSharedRef<SKspInventoryGrid> FKspToolsHost::MakeGrid()
{
	return SNew(SKspInventoryGrid, Assets.ToSharedRef())
		// kept for the next Update: a call must not come from inside a widget's own handler
		.OnSlot(FKspSlotAction::CreateLambda([this](const FKspSlotRef& Slot, int32 Kind, bool bModifier) { Queue("slot", Kind, Slot, bModifier); }))
		.PictureFor(FKspPartPicture::CreateLambda([this](const FString& Name) { return Picture(Name); }));
}

void FKspToolsHost::Build(const FContext& Context)
{
	Assets = Context.Assets;
	const auto Text = [this](const FString& Value, float Size, FName Tag = NAME_None) -> TSharedRef<STextBlock>
	{
		return SNew(STextBlock).Tag(Tag).Text(FText::FromString(Value)).Font(Assets->Font(Size)).ColorAndOpacity(FSlateColor(FLinearColor::White));
	};
	const auto Button = [this, Text](FName Name, const FString& Label, FName Action, int32 A) -> TSharedRef<SWidget>
	{
		const TSharedRef<SWidget> Widget = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(6.0f, 2.0f)).HAlign(HAlign_Center)
			.OnClicked_Lambda([this, Action, A]()
			{
				Queue(Action, A);
				return FReply::Handled();
			})[Text(Label, 10)];
		Controls.Add(Name, Widget);
		Buttons.Add(Name, { Action, A });
		return Widget;
	};
	const auto Box = [](TSharedRef<SWidget> Content)
	{
		return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Panel()).Padding(6.0f)
			.Visibility(EVisibility::Collapsed)[Content];
	};

	SAssignNew(Transfer, SKspTransferWindow, Assets.ToSharedRef())
		.OnAction(FKspTransferAction::CreateLambda([this](FName Name, int32 A) { Queue(FName(*(TEXT("transfer_") + Name.ToString())), A); }));
	Transfer->SetVisibility(EVisibility::Collapsed);

	// the app buttons (ApplicationLauncher's flight column): the maneuver tool, and for a kerbal outside the construction panel
	StripFrame = Box(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Button("tool_transfer", FKspSceneFlow::Localize(TEXT("#autoLOC_6002646")), "app_transfer", -1)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
			[Button("tool_construction", FKspSceneFlow::Localize(TEXT("#autoLOC_6011174")), "app_construction", -1)]);

	ConstructionSlots = MakeGrid();
	ConstructionLimit = Text(FString(), 10, "construction_limit");
	ConstructionFrame = Box(SNew(SBox).WidthOverride(240.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(FKspSceneFlow::Localize(TEXT("#autoLOC_8003450")), 12, "construction_title")]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)[ConstructionLimit.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).MaxDesiredHeight(560.0f)[SNew(SScrollBox) + SScrollBox::Slot()[ConstructionSlots.ToSharedRef()]]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
				[Button("construction_close", FKspSceneFlow::Localize(TEXT("#autoLOC_8003410")), "app_construction", 0)]
		]);

	// not in KSP: the state of the placement and its two keys as buttons
	PlacementState = Text(FString(), 11, "placement_state");
	PlacementFrame = Box(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[PlacementState.ToSharedRef()]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f)[Button("place_confirm", TEXT("Place (Space)"), "place_confirm", 0)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f)[Button("place_cancel", FKspSceneFlow::Localize(TEXT("#autoLOC_190768")), "place_cancel", 0)]
		]);

	SAssignNew(LayerWidget, SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0.0f, 4.0f, 250.0f, 0.0f)[StripFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0.0f, 40.0f, 250.0f, 0.0f)[Transfer.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(10.0f, 110.0f, 0.0f, 0.0f)[ConstructionFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 0.0f, 230.0f)[PlacementFrame.ToSharedRef()];

	SAssignNew(CatcherWidget, SKspDropCatcher)
		.OnDown(FSimpleDelegate::CreateLambda([this]() { Queue("outside", 0); }))
		.OnUp(FSimpleDelegate::CreateLambda([this]() { Queue("outside", 1); }));
	CatcherWidget->SetVisibility(EVisibility::Collapsed);

	CursorWidget = SNew(SKspAtPointer)
	[
		SNew(SBox).WidthOverride(64.0f).HeightOverride(64.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SImage).ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.85f)).Image_Lambda([this]() -> const FSlateBrush*
			{
				const FSlateBrush* Brush = HeldPart.bHeld ? Picture(HeldPart.PartName) : nullptr;
				return Brush ? Brush : FCoreStyle::Get().GetBrush("NoBorder");
			})]
			+ SOverlay::Slot().VAlign(VAlign_Center)[SNew(STextBlock).Tag("held_name").Font(Assets->Font(10)).AutoWrapText(true)
				.Justification(ETextJustify::Center).ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.9f, 0.4f))).ShadowOffset(FVector2D(1.0, 1.0))
				.Text_Lambda([this]() { return HeldPart.bHeld && !Picture(HeldPart.PartName) ? FText::FromString(HeldPart.Title) : FText(); })]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top)[SNew(STextBlock).Tag("held_quantity").Font(Assets->Font(12, true))
				.ColorAndOpacity(FSlateColor(FLinearColor::White)).ShadowOffset(FVector2D(1.0, 1.0))
				.Text_Lambda([this]() { return HeldPart.Quantity > 1 ? FText::AsNumber(HeldPart.Quantity) : FText(); })]
		]
	];
	CursorWidget->SetVisibility(EVisibility::Collapsed);
}

TSharedPtr<SWidget> FKspToolsHost::Layer() const
{
	return LayerWidget;
}

TSharedPtr<SWidget> FKspToolsHost::Control(FName Name) const
{
	if (const TSharedPtr<SWidget> Own = Controls.FindRef(Name))
	{
		return Own;
	}
	return Transfer ? Transfer->Control(Name) : nullptr;
}

bool FKspToolsHost::Press(FName Name)
{
	if (const TPair<FName, int32>* Button = Buttons.Find(Name))
	{
		const bool bShown = Name == "tool_transfer" || Name == "tool_construction" ? StripFrame->GetVisibility() != EVisibility::Collapsed : true;
		const TSharedPtr<SWidget> Widget = Controls.FindRef(Name);
		if (!bShown || !Widget || Widget->GetVisibility() == EVisibility::Collapsed)
		{
			return false;
		}
		Queue(Button->Key, Button->Value);
		return true;
	}
	return Transfer && Transfer->GetVisibility() != EVisibility::Collapsed && Transfer->Press(Name);
}

bool FKspToolsHost::IsPointerOver() const
{
	const auto Over = [](const TSharedPtr<SWidget>& W) { return W && W->GetVisibility() != EVisibility::Collapsed && W->IsHovered(); };
	return (HeldPart.bHeld && !bEditorCarries) || Over(StripFrame) || Over(Transfer) || Over(ConstructionFrame) || Over(PlacementFrame);
}

void FKspToolsHost::Refused(const FContext& Context)
{
	const FString Message = FKspTools::Refusal(*Context.Sim);
	if (!Message.IsEmpty() && Context.Eva)
	{
		Context.Eva->Say(Message);
	}
}

void FKspToolsHost::Outside(const FContext& Context)
{
	// the part list's click in the editors throws a carried part away; in flight KSP puts it back
	if (bEditorMode)
	{
		FKspTools::Discard(*Context.Sim);
	}
	else if (!FKspTools::Return(*Context.Sim))
	{
		Refused(Context);
	}
}

void FKspToolsHost::SlotAction(const FContext& Context, const FAction& Action)
{
	FKspSim& Sim = *Context.Sim;
	const FKspSlotRef& S = Action.Slot;
	const uint32 Flags = Action.bModifier ? KspInventory::Modifier : 0u;
	FKspHeldPart Now;
	FKspTools::Held(Sim, Now);
	switch (Action.A)
	{
	case KspSlotEvent::Down:
		DragFrom.Reset();
		if (!Now.bHeld)
		{
			const FKspInventory* In = Inventories.FindByPredicate([&S](const FKspInventory& I) { return I.PartId == S.PartId && I.Kerbal == S.Kerbal; });
			if (In && In->Slots.IsValidIndex(S.Slot) && !In->Slots[S.Slot].PartName.IsEmpty())
			{
				if (FKspTools::Pick(Sim, S.PartId, S.Kerbal, S.Slot, Flags) == 1)
				{
					DragFrom = S;
				}
				else
				{
					Refused(Context);
				}
			}
		}
		else if (FKspTools::Put(Sim, S.PartId, S.Kerbal, S.Slot, Flags) == 0)
		{
			Refused(Context);
		}
		else if (bEditorMode && !Context.EditorHeld.IsEmpty())
		{
			// a part taken from the part list and clicked into a slot: the slot holds its copy, the editor lets its own go
			FKspEditor::Command(Sim, KspEditorCmd::ListClick);
		}
		break;
	case KspSlotEvent::Up:
		// the end of a drag over another slot; over the same one it was a click and the part stays on the pointer
		if (Now.bHeld && DragFrom && !(*DragFrom == S) && FKspTools::Put(Sim, S.PartId, S.Kerbal, S.Slot, Flags) == 0)
		{
			Refused(Context);
		}
		DragFrom.Reset();
		break;
	case KspSlotEvent::Enter:
		Hovered = S;
		break;
	case KspSlotEvent::Leave:
		if (Hovered && *Hovered == S)
		{
			Hovered.Reset();
		}
		break;
	case KspSlotEvent::Place:
		if (!FKspTools::Place(Sim, S.PartId, S.Slot))
		{
			Refused(Context);
		}
		break;
	default:
		break;
	}
}

void FKspToolsHost::Apply(const FContext& Context)
{
	FKspSim& Sim = *Context.Sim;
	const TArray<FAction> Now = MoveTemp(Actions);
	Actions.Reset();
	for (const FAction& Action : Now)
	{
		const FName Name = Action.Name;
		if (Name == "slot")
		{
			SlotAction(Context, Action);
		}
		else if (Name == "outside")
		{
			// the end of a drag only: a click's release beside the slots was its press already
			if (Action.A == 0 || DragFrom)
			{
				FKspHeldPart Held;
				FKspTools::Held(Sim, Held);
				if (Held.bHeld)
				{
					Outside(Context);
				}
			}
			DragFrom.Reset();
		}
		else if (Name == "app_transfer")
		{
			const bool bOpen = Action.A >= 0 ? Action.A != 0 : !TransferView.bOpen;
			Sim.SubmitCommand(KspTransferCmd::Open, bOpen ? 1 : 0);
		}
		else if (Name == "transfer_close")
		{
			Sim.SubmitCommand(KspTransferCmd::Open, 0);
		}
		else if (Name == "transfer_target")
		{
			Sim.SubmitCommand(KspTransferCmd::Target, Action.A);
		}
		else if (Name == "transfer_position")
		{
			Sim.SubmitCommand(KspTransferCmd::Position, Action.A);
		}
		else if (Name == "transfer_cancel")
		{
			Sim.SubmitCommand(KspTransferCmd::Cancel, 0);
		}
		else if (Name == "transfer_recalculate")
		{
			Sim.SubmitCommand(KspTransferCmd::Recalculate, 0);
		}
		else if (Name == "transfer_create")
		{
			Sim.SubmitCommand(KspTransferCmd::Create, 0);
		}
		else if (Name == "transfer_answer")
		{
			Sim.SubmitCommand(KspTransferCmd::Answer, Action.A);
		}
		else if (Name == "transfer_warp")
		{
			Sim.SubmitCommand(KspTransferCmd::Warp, 0);
		}
		else if (Name == "app_construction")
		{
			const bool bOpen = Action.A >= 0 ? Action.A != 0 : !ConstructionState.bOpen;
			FKspTools::ConstructionOpen(Sim, bOpen);
		}
		else if (Name == "place_confirm" || Name == "place_cancel")
		{
			FKspTools::PlaceButton(Sim, Name == "place_confirm");
		}
	}
}

void FKspToolsHost::FillGrid(FKspInventoryGridData& Data, uint32 PartId) const
{
	for (const FKspInventory& In : Inventories)
	{
		if (PartId == 0 ? (In.Flags & KspInventory::InReach) != 0 : In.PartId == PartId)
		{
			Data.Containers.Add(In);
		}
	}
	// the part's own inventory first, then those of its crew
	Data.Containers.StableSort([](const FKspInventory& A, const FKspInventory& B) { return A.PartId == B.PartId && A.Kerbal.IsEmpty() && !B.Kerbal.IsEmpty(); });
	Data.PlacerPartId = PlacerPartId;
	if (HeldPart.bHeld && Hovered)
	{
		Data.Hovered = *Hovered;
	}
}

TSharedPtr<SWidget> FKspToolsHost::PartInventory(uint32 PartId)
{
	if (!Assets || !Inventories.ContainsByPredicate([PartId](const FKspInventory& I) { return I.PartId == PartId && I.SlotCount > 0; }))
	{
		return nullptr;
	}
	FGrid& Grid = Grids.FindOrAdd(PartId);
	const bool bNew = !Grid.Widget;
	if (bNew)
	{
		Grid.Widget = MakeGrid();
	}
	Grid.bUsed = true;
	if (bNew)
	{
		FKspInventoryGridData Data;
		FillGrid(Data, PartId);
		Grid.Widget->Update(Data);
	}
	return Grid.Widget;
}

void FKspToolsHost::Update(const FContext& Context)
{
	if (!Context.Sim || !Context.Assets)
	{
		Detach();
		return;
	}
	FKspSim& Sim = *Context.Sim;
	if (!LayerWidget || Assets != Context.Assets || bEditorMode != Context.bEditor)
	{
		Close();
		bEditorMode = Context.bEditor;
		Build(Context);
	}
	Apply(Context);

	// grids no window asked for since the last call go
	for (auto It = Grids.CreateIterator(); It; ++It)
	{
		if (!It.Value().bUsed)
		{
			It.RemoveCurrent();
		}
		else
		{
			It.Value().bUsed = false;
		}
	}

	FKspTools::Inventories(Sim, Inventories);
	FKspTools::Held(Sim, HeldPart);
	// a part off the editor's part list is core's held part too: the editor draws and places that one itself
	bEditorCarries = bEditorMode && !Context.EditorHeld.IsEmpty();
	if (!HeldPart.bHeld)
	{
		DragFrom.Reset();
	}
	PlacerPartId = 0;
	bEva = false;
	if (!bEditorMode)
	{
		for (const FKspVesselState& Vessel : Sim.Vessels())
		{
			// the active vessel's own parts are flagged so by core: a kerbal outside is one part
			if (Vessel.VesselType == KspVesselType::Eva && Sim.Parts().IsValidIndex(int32(Vessel.FirstPart)) &&
				Inventories.ContainsByPredicate([Id = Sim.Parts()[Vessel.FirstPart].Id](const FKspInventory& I)
					{ return I.PartId == Id && (I.Flags & KspInventory::ActiveVessel) != 0; }))
			{
				PlacerPartId = Sim.Parts()[Vessel.FirstPart].Id;
				bEva = true;
			}
		}
	}

	const bool bMap = Sim.Camera().bValid && Sim.Camera().bMapValid;
	// the maneuver tool: flight and map
	if (bEditorMode)
	{
		TransferView = FKspTransferView();
	}
	else
	{
		FKspTools::Transfer(Sim, TransferView);
	}
	Transfer->SetVisibility(TransferView.bOpen ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	if (TransferView.bOpen)
	{
		Transfer->Update(TransferView);
	}
	StripFrame->SetVisibility(!bEditorMode && (TransferView.bAvailable || bEva) ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["tool_transfer"]->SetVisibility(TransferView.bAvailable ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["tool_construction"]->SetVisibility(bEva ? EVisibility::Visible : EVisibility::Collapsed);

	FKspTools::Placement(Sim, Placing);
	const bool bPlacing = !bEditorMode && Placing.bReady;
	PlacementFrame->SetVisibility(bPlacing && !bMap ? EVisibility::Visible : EVisibility::Collapsed);
	if (bPlacing)
	{
		PlacementState->SetText(FText::FromString(Placing.bOk ? TEXT("The part can be placed here") : TEXT("The part cannot be placed here")));
		PlacementState->SetColorAndOpacity(FSlateColor(Placing.bOk ? FLinearColor(0.2f, 1.0f, 0.2f) : FLinearColor(1.0f, 0.2f, 0.1f)));
	}

	ConstructionState = FKspConstructionState();
	if (!bEditorMode)
	{
		FKspTools::Construction(Sim, ConstructionState);
	}
	const bool bConstruction = ConstructionState.bOpen && !bMap;
	ConstructionFrame->SetVisibility(bConstruction ? EVisibility::Visible : EVisibility::Collapsed);

	FKspInventoryPreview Preview;
	bool bPreview = false;
	if (HeldPart.bHeld && Hovered)
	{
		bPreview = FKspTools::Preview(Sim, Hovered->PartId, Hovered->Kerbal, Hovered->Slot, Preview);
	}
	const auto Refresh = [&](SKspInventoryGrid& Grid, uint32 PartId)
	{
		FKspInventoryGridData Data;
		FillGrid(Data, PartId);
		Data.Preview = Preview;
		Data.bPreview = bPreview;
		Grid.Update(Data);
	};
	for (const TPair<uint32, FGrid>& Grid : Grids)
	{
		Refresh(*Grid.Value.Widget, Grid.Key);
	}
	if (bConstruction)
	{
		ConstructionLimit->SetText(FText::FromString(FString::Printf(TEXT("Mass limit %.3f t (%d assisting)"), ConstructionState.MassLimit,
			ConstructionState.AssistingKerbals)));
		Refresh(*ConstructionSlots, 0);
	}

	CatcherWidget->SetVisibility(HeldPart.bHeld && !bEditorCarries ? EVisibility::Visible : EVisibility::Collapsed);
	CursorWidget->SetVisibility(HeldPart.bHeld && !bEditorCarries ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	if (Context.World && Context.Parts)
	{
		Icons.Tick(Context.World, *Context.Parts, IconBudget);
	}
	Attach(Context);
}

void FKspToolsHost::Attach(const FContext& Context)
{
	UWorld* World = Context.World;
	// the editors place the layers in their own screen
	if (bInViewport || bEditorMode || !World || !World->GetFirstPlayerController() || !GEngine->GameViewport || World->GetGameViewport() != GEngine->GameViewport)
	{
		return;
	}
	GEngine->GameViewport->AddViewportWidgetContent(CatcherWidget.ToSharedRef(), KspScreenLayer::Hud);
	GEngine->GameViewport->AddViewportWidgetContent(LayerWidget.ToSharedRef(), KspScreenLayer::PartWindows);
	GEngine->GameViewport->AddViewportWidgetContent(CursorWidget.ToSharedRef(), KspScreenLayer::Dialogs + 1);
	bInViewport = true;
}

void FKspToolsHost::Detach()
{
	if (bInViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(CatcherWidget.ToSharedRef());
		GEngine->GameViewport->RemoveViewportWidgetContent(LayerWidget.ToSharedRef());
		GEngine->GameViewport->RemoveViewportWidgetContent(CursorWidget.ToSharedRef());
	}
	bInViewport = false;
}

void FKspToolsHost::Close()
{
	Detach();
	Actions.Reset();
	Grids.Reset();
	Controls.Reset();
	Buttons.Reset();
	Transfer.Reset();
	ConstructionSlots.Reset();
	LayerWidget.Reset();
	CatcherWidget.Reset();
	CursorWidget.Reset();
	StripFrame.Reset();
	ConstructionFrame.Reset();
	PlacementFrame.Reset();
	ConstructionLimit.Reset();
	PlacementState.Reset();
	Inventories.Reset();
	HeldPart = FKspHeldPart();
	TransferView = FKspTransferView();
	ConstructionState = FKspConstructionState();
	Placing = FKspPlacement();
	DragFrom.Reset();
	Hovered.Reset();
	Assets.Reset();
	Icons.Destroy();
}
