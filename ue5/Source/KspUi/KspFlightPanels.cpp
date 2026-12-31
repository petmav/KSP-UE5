#include "KspFlightPanels.h"

#include "KspSceneFlow.h"
#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSim.h"
#include "Rendering/DrawElements.h"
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
	const FLinearColor Dark(0.015f, 0.018f, 0.022f, 0.85f);
	const FLinearColor Grey(0.45f, 0.45f, 0.45f, 1.0f);
	const FLinearColor Green(0.25f, 0.9f, 0.2f, 1.0f);
	const FVector2f BarSize(60.0f, 10.0f);      // TempGauge/Slider of the TemperatureGauge prefab
	constexpr float BarBelow = 30.0f;           // its place under the part's point

	void Place(const TSharedRef<SOverlay>& Cluster, float X, float Y, float W, float H, const TSharedRef<SWidget>& Widget)
	{
		Cluster->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(X, Y, 0.0f, 0.0f)[SNew(SBox).WidthOverride(W).HeightOverride(H)[Widget]];
	}
}

/** The temperature bars, each at its part; the nearest is painted last (on top). */
class SKspGaugeLayer : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspGaugeLayer) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) {}
	void Set(const TArray<FKspGaugePlace>& In)
	{
		Bars = In;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&,
		bool) const override
	{
		const FVector2f Size = FVector2f(Geometry.GetLocalSize());
		const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		const auto Box = [&](int32 At, const FVector2f& From, const FVector2f& Extent, const FLinearColor& Colour)
		{
			FSlateDrawElement::MakeBox(Out, At, Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(From)), White, ESlateDrawEffect::None, Colour);
		};
		for (int32 I = Bars.Num() - 1; I >= 0; --I)
		{
			const FKspGaugePlace& Bar = Bars[I];
			const FVector2f From = FVector2f(Bar.At) * Size + FVector2f(-0.5f * BarSize.X, BarBelow - 0.5f * BarSize.Y);
			Box(Layer, From, BarSize, FLinearColor(0.02f, 0.02f, 0.02f, 0.85f));
			Box(Layer + 1, From + FVector2f(1.0f, 1.0f), FVector2f((BarSize.X - 2.0f) * FMath::Clamp(Bar.Value, 0.0f, 1.0f), BarSize.Y - 2.0f), Bar.Colour);
			Layer += 2;
		}
		return Layer;
	}

private:
	TArray<FKspGaugePlace> Bars;
};

TSharedRef<SWidget> SKspFlightPanels::Label(const FString& Value, float Size, const FLinearColor& Colour, bool bBold, FName InTag)
{
	FLinearColor Tagged = Colour;
	const FString Plain = KspPlainText(Value, Tagged);
	return SNew(STextBlock).Tag(InTag).Font(Assets->Font(Size, bBold)).ColorAndOpacity(FSlateColor(Tagged)).Text(FText::FromString(Plain));
}

TSharedRef<SWidget> SKspFlightPanels::Picture(const FString& Sprite)
{
	return SNew(SKspSprite, Assets->Sprite(Sprite)).Visibility(EVisibility::HitTestInvisible);
}

TSharedRef<SWidget> SKspFlightPanels::Plate(const FString& Value, float Size)
{
	return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.09f, 0.1f, 0.12f, 0.95f))
		.Padding(FMargin(4.0f, 1.0f)).HAlign(HAlign_Center).VAlign(VAlign_Center)[Label(Value, Size)];
}

TSharedRef<SWidget> SKspFlightPanels::Button(FName Name, TSharedRef<SWidget> Content, bool bEnabled, const FString& Tip, FName Action, int32 A, int32 B,
	const FString& Text)
{
	FLinearColor Ignored = FLinearColor::White;
	TSharedPtr<SButton> Out;
	SAssignNew(Out, SButton)
		.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
		.ContentPadding(0.0f)
		.IsFocusable(false)
		.IsEnabled(bEnabled)
		.ToolTipText(Tip.IsEmpty() ? FText() : FText::FromString(KspPlainText(Tip, Ignored)))
		.OnClicked_Lambda([this, Action, A, B, Text]()
		{
			// the lambda's captures die with the button when the click rebuilds its panel: copies first
			const FName What = Action;
			const int32 First = A, Second = B;
			const FString Third = Text;
			Clicked(What, First, Second, Third);
			return FReply::Handled();
		})
		[
			Content
		];
	Buttons.Add(Name, Out);
	Controls.Add(Name, Out);
	return Out.ToSharedRef();
}

// What only the widget knows (an open panel, a folded section, the sort) it keeps itself; the rest goes to the shell.
void SKspFlightPanels::Clicked(FName Action, int32 A, int32 B, const FString& Text)
{
	if (Action == "CommMode")
	{
		OnAction.ExecuteIfBound("CommMode", A, 0, FString());
	}
	else if (Action == "ActionPanel")
	{
		bActionPanelOpen = !bActionPanelOpen;
		BuildActions();
	}
	else if (Action == "KbSection")
	{
		if (Folded.Remove(A) == 0)
		{
			Folded.Add(A);
		}
		BuildKb();
	}
	else if (Action == "KbSort")
	{
		bool& bUp = bAscending[A == 1 ? 1 : 0];
		bUp = !bUp;
		OnAction.ExecuteIfBound("Command", KspPanelCmd::KbResourceSort, A, bUp ? TEXT("1") : TEXT("0"));
	}
	else
	{
		OnAction.ExecuteIfBound(Action, A, B, Text);
	}
}

bool SKspFlightPanels::Press(FName Name)
{
	const TSharedPtr<SButton> Found = Buttons.FindRef(Name);
	if (!Found || !Found->IsEnabled() || Found->GetVisibility() == EVisibility::Collapsed)
	{
		return false;
	}
	Found->SimulateClick();
	return true;
}

void SKspFlightPanels::Drop(const TCHAR* Prefix)
{
	for (auto It = Controls.CreateIterator(); It; ++It)
	{
		if (It.Key().ToString().StartsWith(Prefix))
		{
			Buttons.Remove(It.Key());
			It.RemoveCurrent();
		}
	}
}

bool SKspFlightPanels::IsPointerOverUi() const
{
	for (const TSharedPtr<SBorder>& Frame : { TimeFrame, PortraitFrame, ActionFrame, EditorFrame, KbFrame })
	{
		if (Frame && Frame->GetVisibility().IsVisible() && Frame->IsHovered())
		{
			return true;
		}
	}
	return false;
}

void SKspFlightPanels::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnAction = Args._OnAction;
	const auto Frame = [](const FLinearColor& Colour, float Padding)
	{
		return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(Colour.A > 0.0f ? "WhiteBrush" : "NoBorder")).BorderBackgroundColor(Colour)
			.Padding(Padding).Visibility(EVisibility::Collapsed);
	};
	TimeFrame = Frame(FLinearColor::Transparent, 0.0f);
	SignalFrame = Frame(FLinearColor::Transparent, 0.0f);
	PortraitFrame = Frame(FLinearColor::Transparent, 0.0f);
	ActionFrame = Frame(Dark, 4.0f);
	EditorFrame = Frame(FLinearColor(0.01f, 0.012f, 0.016f, 0.93f), 8.0f);
	KbFrame = Frame(Dark, 6.0f);
	SAssignNew(GaugeLayer, SKspGaugeLayer).Visibility(EVisibility::HitTestInvisible);
	for (const auto& Named : { TPair<const TCHAR*, TSharedPtr<SBorder>>(TEXT("TimePanel"), TimeFrame), { TEXT("PortraitPanel"), PortraitFrame },
			{ TEXT("ActionPanel"), ActionFrame }, { TEXT("ActionEditorPanel"), EditorFrame }, { TEXT("KbPanel"), KbFrame },
			{ TEXT("SignalPanel"), SignalFrame } })
	{
		Controls.Add(Named.Key, Named.Value);
	}
	ChildSlot
	[
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()[GaugeLayer.ToSharedRef()]
		// Telemetry lies under TimeQuadrant, 161 from the frame's left edge (203.8 - 42.8)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(161.0f, 0.0f, 0.0f, 0.0f)[SignalFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)[TimeFrame.ToSharedRef()]
		// CrewFrame of the flight canvas: 10 from the right edge, on the bottom
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 10.0f, 0.0f)[PortraitFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)[ActionFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(20.0f, 0.0f, 0.0f, 0.0f)[EditorFrame.ToSharedRef()]
		// left of the HUD's resource list, which stays open in the map
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0.0f, 40.0f, 250.0f, 0.0f)[KbFrame.ToSharedRef()]
	];
	BuildTime();
	SetVisibility(EVisibility::SelfHitTestInvisible);
}

namespace
{
	/** What the signal display shows, as a string: it is rebuilt when this changes. */
	FString SignalKey(const FKspFlightPanelsData& D)
	{
		const FKspCommNetState& N = D.CommNet;
		FString Out = FString::Printf(TEXT("%d%d%d%d.%d.%d"), int32(N.bRunning), int32(N.bHasVessel), int32(N.bConnected), int32(N.bPlasma), N.Signal, N.ControlState);
		if (D.CommPath.Num() > 0)
		{
			Out += FString::Printf(TEXT(".%d.%d.%d"), D.CommPath[0].Kind, D.CommPath.Last().Kind, FMath::CeilToInt(D.CommPath[0].Strength * 100.0));
		}
		return Out;
	}
}

void SKspFlightPanels::UpdateSignal()
{
	// TelemetryUpdate.cs:150-300: a HorizontalLayoutGroup (84 left, 43 right, 4 top) of 24 px icons and the 28 px mode button; a blank
	// icon takes no room
	const FKspCommNetState& N = Shown.CommNet;
	const bool bShow = N.bRunning && N.bHasVessel && Shown.Time.bValid;
	SignalFrame->SetVisibility(bShow ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	Drop(TEXT("signal_"));
	if (!bShow)
	{
		SignalFrame->SetContent(SNullWidget::NullWidget);
		return;
	}
	const auto Text = [](const TCHAR* Key) { FLinearColor Ignored = FLinearColor::White; return KspPlainText(FKspSceneFlow::Localize(Key, nullptr), Ignored); };
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	int32 Width = 0;
	const auto Icon = [this, &Row, &Width](const TCHAR* Name, const TCHAR* Sprite, const FString& Tip)
	{
		const TSharedRef<SWidget> Widget = SNew(SKspSprite, Assets->Sprite(Sprite)).Visibility(EVisibility::Visible);
		Widget->SetToolTipText(Tip.IsEmpty() ? FText() : FText::FromString(Tip));
		Widget->SetTag(FName(Sprite));
		Controls.Add(FName(Name), Widget);
		Row->AddSlot().AutoWidth().VAlign(VAlign_Top)[SNew(SBox).WidthOverride(24.0f).HeightOverride(24.0f)[Widget]];
		Width += 24;
	};
	// the control state's picture and words (VesselControlState: Probe 2, Kerbal 4, Partial 8, Full 16)
	const TCHAR* Control = nullptr;
	const TCHAR* ControlTip = TEXT("#autoLOC_461342");
	switch (N.ControlState)
	{
	case 2: Control = TEXT("Comm_Probe_Red"); ControlTip = TEXT("#autoLOC_461358"); break;
	case 10: Control = TEXT("Comm_Probe_Yellow"); ControlTip = TEXT("#autoLOC_461362"); break;
	case 18: Control = TEXT("Comm_Probe_Green"); ControlTip = TEXT("#autoLOC_461366"); break;
	case 4: Control = TEXT("Comm_Kerbal_Red"); ControlTip = TEXT("#autoLOC_461346"); break;
	case 12: Control = TEXT("Comm_Kerbal_Yellow"); ControlTip = TEXT("#autoLOC_461350"); break;
	case 20: Control = TEXT("Comm_Kerbal_Green"); ControlTip = TEXT("#autoLOC_461354"); break;
	default: break;
	}
	if (Control)
	{
		Icon(TEXT("signal_control"), Control, Text(ControlTip));
	}
	if (N.ControlState != 4 && N.ControlState != 2 && N.ControlState != 0)
	{
		const TCHAR* Bars[] = { TEXT("Comm_Bars_None"), TEXT("Comm_Bars_Red"), TEXT("Comm_Bars_Orange"), TEXT("Comm_Bars_Yellow"), TEXT("Comm_Bars_Green") };
		const TCHAR* Hop[] = { TEXT("Comm_Relay"), TEXT("Comm_Radio"), TEXT("Comm_Kerbin") };
		Icon(TEXT("signal_bars"), Bars[FMath::Clamp(N.Signal, 0, 4)], FString());
		const bool bPath = N.bConnected && Shown.CommPath.Num() > 0;
		const int32 First = bPath ? FMath::Clamp(Shown.CommPath[0].Kind, 0, 2) : 0;
		const int32 Last = bPath ? FMath::Clamp(Shown.CommPath.Last().Kind, 0, 2) : 0;
		if (bPath && First != Last)
		{
			const TCHAR* Tips[] = { TEXT("#autoLOC_461436"), TEXT("#autoLOC_461442"), TEXT("#autoLOC_461446") };
			Icon(TEXT("signal_first_hop"), Hop[First],
				Text(Tips[First]) + FString::Printf(TEXT(" (%d%%)"), FMath::CeilToInt(Shown.CommPath[0].Strength * 100.0)));
		}
		if (N.Signal == 0)
		{
			Icon(TEXT("signal_arrow"), TEXT("Comm_NoSignal"), Text(TEXT("#autoLOC_461381")));
			Icon(TEXT("signal_last_hop"), TEXT("Comm_NoHop"), Text(TEXT("#autoLOC_461382")));
		}
		else
		{
			// Vessel.Connection.CanScience: a connected vessel sends its science
			Icon(TEXT("signal_arrow"), N.bConnected ? TEXT("CommIcons_ArrowUp") : TEXT("CommIcons_ArrowDown"),
				Text(N.bConnected ? TEXT("#autoLOC_461402") : TEXT("#autoLOC_461407")));
			if (bPath)
			{
				const TCHAR* Tips[] = { TEXT("#autoLOC_461418"), TEXT("#autoLOC_461422"), TEXT("#autoLOC_461426") };
				Icon(TEXT("signal_last_hop"), Hop[Last], Text(Tips[Last]));
			}
		}
	}
	// CommNetUIModeButton: a click steps through the map's display modes
	const TCHAR* Modes[] = { TEXT("#autoLOC_6003083"), TEXT("#autoLOC_6003084"), TEXT("#autoLOC_6003085"), TEXT("#autoLOC_6003086"), TEXT("#autoLOC_6003087") };
	const int32 Mode = FMath::Clamp(Shown.CommMode, 0, 4);
	Row->AddSlot().AutoWidth().VAlign(VAlign_Top)[SNew(SBox).WidthOverride(28.0f).HeightOverride(28.0f)[
		Button("signal_mode", Picture(FString::Printf(TEXT("CommIcons%d"), Mode + 1)), true, Text(Modes[Mode]), "CommMode", 1)]];
	Width += 28;
	SignalFrame->SetContent(SNew(SBox).WidthOverride(float(84 + Width + 43)).HeightOverride(34.0f)[
		SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SKspSprite, Assets->Sprite(TEXT("TelemetryFrame"))).Visibility(EVisibility::HitTestInvisible)]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(84.0f, 4.0f, 0.0f, 0.0f)[Row]]);
}

void SKspFlightPanels::Update(const FKspFlightPanelsData& Data)
{
	const bool bFirst = !bBuilt;
	bBuilt = true;
	const bool bTime = bFirst || !(Data.Time == Shown.Time);
	const bool bPortraits = bFirst || !(Data.Portraits == Shown.Portraits) || Data.CrewIndex != Shown.CrewIndex || Data.Faces != Shown.Faces
		|| Data.bInside != Shown.bInside;
	const bool bActions = bFirst || !(Data.Actions == Shown.Actions) || Data.bInside != Shown.bInside;
	const bool bEditor = bActions || Data.Editor.Selected != Shown.Editor.Selected || Data.Editor.Groups.Num() != Shown.Editor.Groups.Num()
		|| Data.Actions.bEditorOpen;
	const bool bKb = bFirst || Data.bMap != Shown.bMap || Data.OpenApp != Shown.OpenApp || !(Data.Apps == Shown.Apps) || !(Data.Rows == Shown.Rows) ||
		Data.bOverlay != Shown.bOverlay || Data.OverlayStyle != Shown.OverlayStyle || Data.OverlayColor != Shown.OverlayColor ||
		Data.OverlayCutoff != Shown.OverlayCutoff || Data.OverlayResource != Shown.OverlayResource;
	// the editor's columns are rebuilt only when what they list changes: a button must live from the press to the release
	const auto Key = [](const FKspEditorActions& A)
	{
		FString Out;
		for (const FKspEditorActionGroup& G : A.Groups)
		{
			Out += FString::Printf(TEXT("%d.%d%d%d;"), G.Type, G.Group, int32(G.bUsed), int32(G.bSelected));
		}
		for (const TArray<FKspEditorActionItem>* Items : { &A.InGroup, &A.OfParts })
		{
			Out += TEXT("|");
			for (const FKspEditorActionItem& I : *Items)
			{
				Out += FString::Printf(TEXT("%d.%u.%d.%s;"), I.Kind, I.PartId, I.ModuleIndex, *I.Name);
			}
		}
		return Out;
	};
	const bool bLists = bEditor && (bActions || Key(Data.Editor) != Key(Shown.Editor) || Data.Editor.Selected != Shown.Editor.Selected);
	const bool bSignal = bFirst || Data.CommMode != Shown.CommMode || SignalKey(Data) != SignalKey(Shown);
	Shown = Data;
	if (bSignal)
	{
		UpdateSignal();
	}
	if (bTime)
	{
		UpdateTime();
	}
	if (bPortraits)
	{
		BuildPortraits();
	}
	if (bActions)
	{
		BuildActions();
	}
	if (bLists)
	{
		BuildEditor();
	}
	if (bKb)
	{
		BuildKb();
	}
	GaugeLayer->Set(Shown.Gauges);
}

// ---- warp and clock ----------------------------------------------------------------------------------------------------------

void SKspFlightPanels::BuildTime()
{
	// FlightTimeQuadrant (208 x 68); in it TimeWarp with the eight buttons Warp0 .. Warp7 and METDisplay's TextTime
	const TSharedRef<SOverlay> Cluster = SAssignNew(TimeCluster, SOverlay);
	Place(Cluster, 0.0f, 0.0f, 208.0f, 68.0f, Assets->Sprite(TEXT("FlightTimeQuadrant")) ? Picture(TEXT("FlightTimeQuadrant"))
		: StaticCastSharedRef<SWidget>(SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Dark)));
	SAssignNew(WarpArrows, SKspSprite, Assets->Sprite(TEXT("TimeWarpStates_0"))).Visibility(EVisibility::HitTestInvisible);
	Place(Cluster, 81.6f - 53.0f, 16.4f - 8.5f, 106.0f, 17.0f, WarpArrows.ToSharedRef());
	Rate = SNew(STextBlock).Tag("warp_rate").Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(Green)).Visibility(EVisibility::HitTestInvisible);
	Place(Cluster, 138.0f, 10.0f, 66.0f, 16.0f, Rate.ToSharedRef());
	Clock = SNew(STextBlock).Tag("clock_text").Font(Assets->Font(13, true)).Visibility(EVisibility::HitTestInvisible);
	Place(Cluster, 80.7f - 74.0f, 48.8f - 10.5f, 149.0f, 21.0f, Clock.ToSharedRef());
	TimeFrame->SetContent(SNew(SBox).WidthOverride(208.0f).HeightOverride(68.0f)[Cluster]);
}

void SKspFlightPanels::UpdateTime()
{
	const FKspTimeReadout& T = Shown.Time;
	TimeFrame->SetVisibility(T.bValid ? EVisibility::Visible : EVisibility::Collapsed);
	if (!T.bValid)
	{
		return;
	}
	// the state pictures of StateImageHigh (rails) and StateImageLow (physics): one row of arrows per rate
	WarpSpriteName = T.ClockColour == 3 ? (T.bHigh ? TEXT("TimePaused_High") : TEXT("TimePaused_Low"))
		: FString(T.bHigh ? TEXT("TimeWarpStates_") : TEXT("TimeWarpStatesPhysical_")) + FString::FromInt(FMath::Clamp(T.RateIndex, 0, T.bHigh ? 7 : 3));
	const FKspHudSprite* Sprite = Assets->Sprite(WarpSpriteName);
	WarpArrows->SetSprite(Sprite);
	Rate->SetText(Sprite ? FText() : FText::FromString(FString::Printf(TEXT("x%g"), T.Rate)));

	// KSPCORE_CLOCK_*: green, yellow, red, paused
	const FLinearColor Colours[4] = { Green, FLinearColor(1.0f, 0.8f, 0.0f), FLinearColor(1.0f, 0.15f, 0.1f), Grey };
	FLinearColor Colour = Colours[FMath::Clamp(T.ClockColour, 0, 3)];
	Clock->SetText(FText::FromString(KspPlainText(T.ClockText, Colour)));
	Clock->SetColorAndOpacity(FSlateColor(Colour));

	// the buttons are made anew only when what they say changes
	const TSharedRef<SOverlay> Cluster = TimeCluster.ToSharedRef();
	static const float Warp[8][2] = { { -46.0f, 14.0f }, { -32.0f, 14.0f }, { -18.5f, 13.0f }, { -5.45f, 13.0f }, { 7.6f, 13.0f }, { 21.05f, 14.0f },
		{ 34.97f, 14.0f }, { 47.93f, 12.0f } };
	if (!Buttons.Contains("warp_0"))
	{
		for (int32 I = 0; I < 8; ++I)
		{
			Place(Cluster, 81.6f + Warp[I][0] - 0.5f * Warp[I][1], 16.4f - 7.0f, Warp[I][1], 14.0f,
				Button(FName(*FString::Printf(TEXT("warp_%d"), I)), SNew(SBox), true, T.Tooltips[I], "Command", KspPanelCmd::TimeWarpButton, I));
		}
		// METDisplay.cs:72: the button's label names the clock shown, the mission's or the universe's
		const auto Name = [this]()
		{
			FLinearColor Ignored = FLinearColor::White;
			return FText::FromString(KspPlainText(FKspSceneFlow::Localize(Shown.Time.ClockMode ? TEXT("#autoLOC_6001498") : TEXT("#autoLOC_900615"), nullptr), Ignored));
		};
		const TSharedRef<SWidget> Plain = Assets->Sprite(TEXT("METButton_0@METButton")) ? Picture(TEXT("METButton_0@METButton")) : Plate(FString());
		Place(Cluster, 160.0f, 36.0f, 43.0f, 27.0f, Button("clock_mode", SNew(SOverlay)
			+ SOverlay::Slot()[Plain]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(STextBlock).Tag("clock_mode_label").Font(Assets->Font(10, true))
				.ColorAndOpacity(FSlateColor(FLinearColor::White)).Text_Lambda(Name)],
			true, FString(), "Command", KspPanelCmd::ClockMode));
	}
	FLinearColor Ignored = FLinearColor::White;
	for (int32 I = 0; I < 8; ++I)
	{
		const TSharedPtr<SButton> B = Buttons.FindRef(FName(*FString::Printf(TEXT("warp_%d"), I)));
		if (B)
		{
			B->SetToolTipText(FText::FromString(KspPlainText(T.Tooltips[I], Ignored)));
			B->SetVisibility(T.bHigh || I < 4 ? EVisibility::Visible : EVisibility::Collapsed);
		}
	}
}

// ---- crew portraits ----------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> SKspFlightPanels::Portrait(const FKspPortrait& P, int32 Crew, const FSlateBrush* Face)
{
	const FString Id = FString::Printf(TEXT("%u_%d"), P.PartId, Crew);
	TSharedRef<SOverlay> Cell = SNew(SOverlay);
	const TSharedRef<SBorder> Root = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("NoBorder")).Padding(0.0f)
		[
			SNew(SBox).WidthOverride(128.0f).HeightOverride(150.0f)[Cell]
		];
	// PortraitMask (118 x 118): the picture of the kerbal in his seat, or a placeholder while there is none
	const bool bAlive = P.State == KspKerbalState::Alive || P.State == KspKerbalState::BailedOut;
	Place(Cell, 5.0f, 5.0f, 118.0f, 118.0f, SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(bAlive ? FLinearColor(0.06f, 0.08f, 0.1f, 0.95f) : FLinearColor(0.02f, 0.02f, 0.02f, 0.95f))
		[
			SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				bAlive && Face ? TSharedRef<SWidget>(SNew(SBox).WidthOverride(118.0f).HeightOverride(118.0f)
						[SNew(SImage).Tag(FName(*(TEXT("portrait_face_") + Id))).Image(Face)])
				: bAlive ? Picture(TEXT("OrbitIcons_Kerbal"))
					: Label(P.State == KspKerbalState::Dead ? TEXT("DEAD") : TEXT("NO SIGNAL"), 14, Grey, true, FName(*(TEXT("portrait_state_") + Id)))
			]
		]);
	// Name Tag (120 x 22) under it
	Place(Cell, 4.0f, 127.0f, 120.0f, 22.0f, SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(Dark).HAlign(HAlign_Center).VAlign(VAlign_Center)[Label(P.Name, 10, FLinearColor::White, true, FName(*(TEXT("eva_name_") + Id)))]);
	if (P.bGee)
	{
		// GeeMeter (8 x 91) at the left
		const TSharedRef<SWidget> Meter = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Dark).Padding(1.0f)
			.VAlign(VAlign_Bottom).ToolTipText(FText::FromString(P.GeeTooltip))
			[
				SNew(SBox).HeightOverride(89.0f * FMath::Clamp(P.GeeFill, 0.0f, 1.0f))
				[
					SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(1.0f, 0.55f, 0.1f))
				]
			];
		Place(Cell, 6.0f, 6.0f, 8.0f, 91.0f, Meter);
	}
	// HoverObjects: the role at the bottom, IVA and EVA (36 x 20) at the top right, while the pointer is over the portrait
	const TWeakPtr<SBorder> Over = Root;
	const auto Hover = [Over]() { return Over.IsValid() && Over.Pin()->IsHovered() ? EVisibility::Visible : EVisibility::Hidden; };
	Cell->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(5.0f, 98.0f, 0.0f, 0.0f)
	[
		SNew(SBox).WidthOverride(118.0f).HeightOverride(25.0f).Visibility_Lambda(Hover)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Dark).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				Label(FString::Printf(TEXT("%s %d"), *P.Role, P.Level), 9, FLinearColor::White, false, FName(*(TEXT("portrait_role_") + Id)))
			]
		]
	];
	if (P.bButtons)
	{
		const auto Side = [&](const TCHAR* Verb, float Y, bool bEnabled, const FString& Tip, FName Action, int32 A, int32 B, const FString& Text)
		{
			const TSharedRef<SWidget> Pushed = Button(FName(*FString::Printf(TEXT("%s_%s"), Verb, *Id)), Plate(FString(Verb).ToUpper()), bEnabled, Tip, Action, A, B, Text);
			Pushed->SetVisibility(TAttribute<EVisibility>::CreateLambda(Hover));
			Place(Cell, 128.0f - 6.0f - 36.0f, Y, 36.0f, 20.0f, Pushed);
		};
		Side(TEXT("iva"), 6.0f, P.bIvaEnabled, P.IvaTooltip, "Iva", 0, 0, P.Name);
		Side(TEXT("eva"), 26.0f, P.bEvaEnabled && Crew >= 0, P.EvaTooltip, "Eva", int32(P.PartId), Crew, FString());
	}
	Controls.Add(FName(*(TEXT("portrait_") + Id)), Root);
	return Root;
}

void SKspFlightPanels::BuildPortraits()
{
	const FKspPortraitView& V = Shown.Portraits;
	Drop(TEXT("portrait"));
	Drop(TEXT("eva_"));
	Drop(TEXT("iva_"));
	Controls.Add("PortraitPanel", PortraitFrame);
	bool bAny = false;
	for (const FKspPortrait& P : V.Portraits)
	{
		bAny |= P.bVisible;
	}
	PortraitFrame->SetVisibility(bAny && !Shown.bInside ? EVisibility::Visible : EVisibility::Collapsed);
	if (!bAny)
	{
		return;
	}
	const TWeakPtr<SBorder> Gallery = PortraitFrame;
	const auto SlotButton = [this, Gallery](FName Name, const TCHAR* Sign, bool bOver, bool bIdle, bool bEnabled, int32 Command, int32 I0)
	{
		const TSharedRef<SWidget> Pushed = Button(Name, Plate(Sign, 11), bEnabled, FString(), "Command", Command, I0);
		Pushed->SetVisibility(TAttribute<EVisibility>::CreateLambda([Gallery, bOver, bIdle]()
		{
			const bool bHovered = Gallery.IsValid() && Gallery.Pin()->IsHovered();
			return (bHovered ? bOver : bIdle) ? EVisibility::Visible : EVisibility::Hidden;
		}));
		return SNew(SBox).WidthOverride(18.0f).HeightOverride(18.0f)[Pushed];
	};
	const auto Arrow = [this](FName Name, const TCHAR* Sign, bool bEnabled, int32 Step)
	{
		return SNew(SBox).WidthOverride(18.0f).HeightOverride(42.0f)
			[Button(Name, Plate(Sign, 14), bEnabled, FString(), "Command", KspPanelCmd::PortraitScroll, Step)];
	};
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Row->AddSlot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 2.0f, 7.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SlotButton("portraits_add", TEXT("+"), V.bAdd, V.bAddIdle, V.bAddEnabled, KspPanelCmd::PortraitSlots, 1)]
		+ SVerticalBox::Slot().AutoHeight()[SlotButton("portraits_remove", TEXT("-"), V.bRemove, V.bRemoveIdle, V.bRemoveEnabled, KspPanelCmd::PortraitSlots, -1)]
	];
	if (V.bArrows)
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Top).Padding(0.0f, 57.0f, 0.0f, 0.0f)[Arrow("portraits_left", TEXT("<"), V.bLeft, -1)];
	}
	for (int32 I = 0; I < V.Portraits.Num(); ++I)
	{
		if (V.Portraits[I].bVisible)
		{
			Row->AddSlot().AutoWidth()[Portrait(V.Portraits[I], Shown.CrewIndex.IsValidIndex(I) ? Shown.CrewIndex[I] : -1, Shown.Faces.IsValidIndex(I) ? Shown.Faces[I] : nullptr)];
		}
	}
	if (V.bArrows)
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Top).Padding(0.0f, 57.0f, 0.0f, 0.0f)[Arrow("portraits_right", TEXT(">"), V.bRight, 1)];
	}
	PortraitFrame->SetContent(Row);
}

// ---- action groups -----------------------------------------------------------------------------------------------------------

void SKspFlightPanels::BuildActions()
{
	const FKspActionLauncher& A = Shown.Actions;
	Drop(TEXT("action_app"));
	Drop(TEXT("action_set_"));
	Drop(TEXT("action_edit"));
	ActionFrame->SetVisibility(A.bValid && A.bAvailable && !Shown.bInside ? EVisibility::Visible : EVisibility::Collapsed);
	if (!A.bValid || !A.bAvailable)
	{
		return;
	}
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (bActionPanelOpen || A.bEditorOpen)
	{
		for (int32 I = 0; I < A.Buttons.Num(); ++I)
		{
			const bool bOn = A.Buttons.Num() == 1 || I == A.Override;
			Box->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Button(FName(*FString::Printf(TEXT("action_set_%d"), I)),
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(bOn ? FLinearColor(0.1f, 0.35f, 0.1f) : FLinearColor(0.09f, 0.1f, 0.12f)).Padding(FMargin(6.0f, 2.0f))
					[Label(A.Buttons[I], 10)], true, FString(), "Command", KspPanelCmd::ActionSetSelect, I)];
		}
		if (A.bEditShown)
		{
			Box->AddSlot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 1.0f)
				[Button("action_edit", Plate(A.EditText, 10), true, FString(), "Command", KspPanelCmd::ActionEditor, A.bEditorOpen ? 0 : 1)];
		}
	}
	// the launcher's button, with the number of the chosen set (ActionGroupsApp.cs)
	TSharedRef<SOverlay> Icon = SNew(SOverlay)
		+ SOverlay::Slot()[Assets->Sprite(TEXT("ActionGroupTick")) ? Picture(TEXT("ActionGroupTick")) : Plate(TEXT("AG"), 12)]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)[Label(A.OverrideText, 11, FLinearColor::White, true, "action_override")];
	Box->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0.0f, 2.0f)[SNew(SBox).WidthOverride(38.0f).HeightOverride(38.0f)
		[
			Button("action_app", Icon, true, FString(), "ActionPanel")
		]];
	ActionFrame->SetContent(Box);
}

void SKspFlightPanels::BuildEditor()
{
	Drop(TEXT("ag_"));
	Drop(TEXT("agr"));
	Drop(TEXT("aga"));
	Drop(TEXT("action_close"));
	const FKspActionLauncher& A = Shown.Actions;
	EditorFrame->SetVisibility(A.bEditorOpen ? EVisibility::Visible : EVisibility::Collapsed);
	if (!A.bEditorOpen)
	{
		return;
	}
	TSharedRef<SVerticalBox> Columns[3] = { SNew(SVerticalBox), SNew(SVerticalBox), SNew(SVerticalBox) };
	const auto Head = [this](const TSharedRef<SVerticalBox>& Box, const FString& Text)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 3.0f)[Label(Text, 10, Grey, true)];
	};
	const auto Line = [this](const TSharedRef<SVerticalBox>& Box, FName Name, const FString& Text, bool bOn, FName Action, int32 I, int32 J, const FString& Extra)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Button(Name, SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(bOn ? FLinearColor(0.1f, 0.35f, 0.1f) : FLinearColor(0.09f, 0.1f, 0.12f)).Padding(FMargin(6.0f, 1.0f))
			[Label(Text, 10)], true, FString(), Action, I, J, Extra)];
	};
	Head(Columns[0], TEXT("Groups (* used)"));
	for (const FKspEditorActionGroup& G : Shown.Editor.Groups)
	{
		FLinearColor Ignored = FLinearColor::White;
		Line(Columns[0], FName(*FString::Printf(TEXT("ag_%d_%d"), G.Type, G.Group)), KspPlainText(G.Title, Ignored) + (G.bUsed ? TEXT(" *") : TEXT("")),
			G.bSelected, "ActionGroup", G.Type, G.Group, FString());
	}
	const auto Column = [&](const TSharedRef<SVerticalBox>& Box, const TArray<FKspEditorActionItem>& Items, const TCHAR* Prefix, FName Action)
	{
		for (const FKspEditorActionItem& Item : Items)
		{
			if (Item.Kind == 0)
			{
				Head(Box, Item.Label);
			}
			else if (Item.Kind == 3)
			{
				Line(Box, FName(*FString::Printf(TEXT("agreset_%u"), Item.PartId)), Item.PartId == 0 ? TEXT("Reset all to defaults") : TEXT("Reset part"), false,
					"ActionReset", int32(Item.PartId), 0, FString());
			}
			else
			{
				Line(Box, FName(*FString::Printf(TEXT("%s_%u_%d_%s"), Prefix, Item.PartId, Item.ModuleIndex, *Item.Name)), Item.Label, false, Action,
					int32(Item.PartId), Item.ModuleIndex, Item.Name);
			}
		}
	};
	Head(Columns[1], TEXT("In the group (click: remove)"));
	Column(Columns[1], Shown.Editor.InGroup, TEXT("agr"), "ActionRemove");
	Head(Columns[2], Shown.Editor.Selected.IsEmpty() ? TEXT("Click a part of the ship") : TEXT("Of the parts (click: add)"));
	Column(Columns[2], Shown.Editor.OfParts, TEXT("aga"), "ActionAdd");
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const TSharedRef<SVerticalBox>& Box : Columns)
	{
		Row->AddSlot().AutoWidth().Padding(4.0f, 0.0f)[SNew(SBox).WidthOverride(180.0f).HeightOverride(420.0f)[SNew(SScrollBox) + SScrollBox::Slot()[Box]]];
	}
	EditorFrame->SetContent(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[Button("action_close", Plate(TEXT("Close"), 10), true, FString(), "Command", KspPanelCmd::ActionEditor, 0)]
		+ SVerticalBox::Slot().AutoHeight()[Row]);
}

// ---- the map's information panels --------------------------------------------------------------------------------------------

void SKspFlightPanels::BuildKb()
{
	Drop(TEXT("kb_"));
	const bool bShown = Shown.bMap && !Shown.Apps.IsEmpty();
	KbFrame->SetVisibility(bShown ? EVisibility::Visible : EVisibility::Collapsed);
	if (!bShown)
	{
		return;
	}
	TSharedRef<SHorizontalBox> Toolbar = SNew(SHorizontalBox);
	for (const FKspKbApp& App : Shown.Apps)
	{
		const bool bOn = App.Id == Shown.OpenApp;
		Toolbar->AddSlot().AutoWidth().Padding(1.0f, 0.0f)[Button(FName(*FString::Printf(TEXT("kb_%d"), App.Id)),
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(bOn ? FLinearColor(0.1f, 0.35f, 0.1f) : FLinearColor(0.09f, 0.1f, 0.12f)).Padding(FMargin(6.0f, 3.0f))
				[Label(App.Name, 10)], true, App.Title, "KbApp", bOn ? 0 : App.Id)];
	}
	TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox);
	int32 Section = -1, N = 0;
	bool bResources = false;
	for (const FKspKbRowData& R : Shown.Rows)
	{
		const int32 Index = N++;
		const FName LabelTag(*FString::Printf(TEXT("kb_label_%d"), Index)), ValueTag(*FString::Printf(TEXT("kb_value_%d"), Index));
		if (R.Kind == KspKbRow::Section)
		{
			++Section;
			Lines->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 1.0f)[Button(FName(*FString::Printf(TEXT("kb_section_%d"), Section)),
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.09f, 0.1f, 0.12f)).Padding(FMargin(4.0f, 1.0f))
					[Label((Folded.Contains(Section) ? TEXT("+ ") : TEXT("- ")) + R.Label, 10, FLinearColor::White, true, LabelTag)], true, FString(), "KbSection", Section)];
			continue;
		}
		if (Section >= 0 && Folded.Contains(Section))
		{
			continue;
		}
		if (R.Kind == KspKbRow::Name)
		{
			Lines->AddSlot().AutoHeight()[Label(R.Label, 13, FLinearColor::White, true, LabelTag)];
		}
		else if (R.Kind == KspKbRow::Text || R.Kind == KspKbRow::Box)
		{
			FLinearColor Colour = FLinearColor::White;
			const FString Plain = KspPlainText(R.Label, Colour);
			Lines->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[SNew(STextBlock).Tag(LabelTag).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(Colour))
				.AutoWrapText(true).Text(FText::FromString(Plain))];
		}
		else
		{
			// pair, flag, crew, signal strength, resource: the name at the left, the value at the right
			FString Value = R.Value;
			if (R.Kind == KspKbRow::Crew)
			{
				Value = FString::Printf(TEXT("%s %d  %s"), *R.Extra, FMath::RoundToInt32(R.Number), *R.Value);
			}
			else if (R.Kind == KspKbRow::Signal)
			{
				Value = FString::Printf(TEXT("%.0f %%"), 100.0 * R.Number);
			}
			bResources |= R.Kind == KspKbRow::Resource;
			// KbApp_PlanetResources.cs: a resource's line is a toggle for its overlay on the body
			const bool bResource = R.Kind == KspKbRow::Resource;
			const bool bOverlayOn = bResource && Shown.bOverlay && Shown.OverlayResource == R.Label;
			const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[Label(R.Label, 10, bOverlayOn ? FLinearColor(0.55f, 0.85f, 0.45f) : Grey, false, LabelTag)]
				+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).Padding(8.0f, 0.0f, 0.0f, 0.0f)[Label(Value, 10, FLinearColor::White, false, ValueTag)];
			if (bResource)
			{
				Lines->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
				[
					Button(FName(*FString::Printf(TEXT("kb_resource_%d"), Index)),
						SNew(SBox).WidthOverride(270.0f)[Line], true, FString(), "Overlay", KspMapCmd::OverlaySelect, 0, R.Label)
				];
				continue;
			}
			Lines->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Line];
		}
	}
	TSharedRef<SVerticalBox> All = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[Toolbar];
	if (Shown.OpenApp == KspKbApp::PlanetResources)
	{
		const TCHAR* Names[3] = { TEXT("Surface"), TEXT("Ocean"), TEXT("Atmosphere") };
		TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
		for (int32 I = 0; I < 3; ++I)
		{
			Tabs->AddSlot().AutoWidth().Padding(1.0f, 0.0f)
				[Button(FName(*FString::Printf(TEXT("kb_tab_%d"), I)), Plate(Names[I]), true, FString(), "Command", KspPanelCmd::KbResourceTab, I)];
		}
		All->AddSlot().AutoHeight().Padding(0.0f, 4.0f)[Tabs];
		All->AddSlot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Button("kb_sort_name", Plate(TEXT("By name")), true, FString(), "KbSort", 0)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)[Button("kb_sort_value", Plate(TEXT("By amount")), true, FString(), "KbSort", 1)]
		];
		// the overlay's footer: its colour, its style and the cut-off in steps of ten per cent
		const TCHAR* Colors[4] = { TEXT("Mono"), TEXT("Inverse"), TEXT("Heat green"), TEXT("Heat blue") };
		const TCHAR* Styles[3] = { TEXT("Lines"), TEXT("Dots"), TEXT("Solid") };
		All->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Button("kb_overlay_color", Plate(Colors[FMath::Clamp(Shown.OverlayColor, 0, 3)]), true, FString(), "Overlay",
				KspMapCmd::OverlayColor, (Shown.OverlayColor + 1) % 4)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)[Button("kb_overlay_style", Plate(Styles[FMath::Clamp(Shown.OverlayStyle - 1, 0, 2)]), true,
				FString(), "Overlay", KspMapCmd::OverlayStyle, Shown.OverlayStyle % 3 + 1)]
			+ SHorizontalBox::Slot().AutoWidth()[Button("kb_overlay_less", Plate(TEXT("-")), Shown.OverlayCutoff > 0, FString(), "Overlay",
				KspMapCmd::OverlayCutoff, Shown.OverlayCutoff - 10)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 2.0f)[Label(FString::Printf(TEXT("Cut-off %d %%"), Shown.OverlayCutoff), 10)]
			+ SHorizontalBox::Slot().AutoWidth()[Button("kb_overlay_more", Plate(TEXT("+")), Shown.OverlayCutoff < 100, FString(), "Overlay",
				KspMapCmd::OverlayCutoff, Shown.OverlayCutoff + 10)]
		];
	}
	if (Shown.OpenApp != 0)
	{
		All->AddSlot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(290.0f).MaxDesiredHeight(520.0f)[SNew(SScrollBox) + SScrollBox::Slot()[Lines]]
		];
	}
	KbFrame->SetContent(All);
}
