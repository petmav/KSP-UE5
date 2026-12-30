#include "KspHud.h"

#include "KspHudAssets.h"
#include "KspHudGauges.h"
#include "KspNeedle.h"
#include "KspNavball.h"
#include "KspSim.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FLinearColor DarkPanel(0.015f, 0.015f, 0.015f, 0.8f);
	const FLinearColor LightPanel(0.45f, 0.45f, 0.45f, 0.9f);

	void Set(const TSharedPtr<STextBlock>& Block, const FString& Value)
	{
		if (Block->GetText().ToString() != Value)
		{
			Block->SetText(FText::FromString(Value));
		}
	}

	/** A widget at pixel position inside a fixed-size cluster. */
	void Place(const TSharedRef<SOverlay>& Cluster, float X, float Y, float W, float H, const TSharedRef<SWidget>& Widget)
	{
		Cluster->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(X, Y, 0.0f, 0.0f)[SNew(SBox).WidthOverride(W).HeightOverride(H)[Widget]];
	}

	TSharedRef<SWidget> Centred(const TSharedRef<SWidget>& Widget)
	{
		return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[Widget];
	}

	void SetRich(const TSharedPtr<STextBlock>& Block, const FString& Rich)
	{
		FLinearColor Color = FLinearColor::Black;
		Set(Block, KspPlainText(Rich, Color));
		Block->SetColorAndOpacity(FSlateColor(Color));
	}
}

TSharedRef<STextBlock> SKspHud::Text(FName InTag, float Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Tag(InTag).Font(Assets->Font(Size, bBold)).ColorAndOpacity(FSlateColor(Color));
}

TSharedRef<SWidget> SKspHud::Panel(FName Name, const FString& Art, const FLinearColor& Fallback, float Padding, TSharedRef<SWidget> Content)
{
	const bool bArt = !Art.IsEmpty() && Assets->Sprite(Art) != nullptr;
	TSharedRef<SBorder> Border = SNew(SBorder).BorderImage(bArt ? FCoreStyle::Get().GetBrush("NoBorder") : FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FSlateColor(Fallback)).Padding(Padding)[Content];
	Panels.Add(Border);
	Controls.Add(Name, Border);
	return Border;
}

TSharedRef<SWidget> SKspHud::Sprite(const FString& Name)
{
	return SNew(SKspSprite, Assets->Sprite(Name)).Visibility(EVisibility::HitTestInvisible);
}

TSharedPtr<SKspNeedle> SKspHud::AddNeedle(const TSharedRef<SOverlay>& Cluster, const TCHAR* GameObject, const FVector2f& Centre, float RestAngle,
	float Inner, float Outer, const TCHAR* Sprite, float Width, const FLinearColor& Tint)
{
	const FKspRotationalGauge* Found = RotationalGauges.Find(GameObject);
	if (!Found)
	{
		return nullptr;   // without the extraction the numbers alone are shown
	}
	TSharedPtr<SKspNeedle> Needle;
	Place(Cluster, Centre.X - Outer, Centre.Y - Outer, 2.0f * Outer, 2.0f * Outer,
		SAssignNew(Needle, SKspNeedle, *Found).Visibility(EVisibility::HitTestInvisible).RestAngle(RestAngle).Inner(Inner).Outer(Outer)
			.Sprite(Assets->Sprite(Sprite)).Width(Width).Tint(Tint));
	return Needle;
}

TSharedRef<SWidget> SKspHud::Button(FName Name, int32 Command, int32 I0, TSharedRef<SWidget> Content)
{
	// not focusable: a focused button would take Space, which is KSP's stage key
	TSharedRef<SButton> Widget = SNew(SButton).IsFocusable(false).ButtonStyle(FCoreStyle::Get(), Name == "speed" || Name == "altimeter" || Name == "dock_translate" || Name == "dock_rotate" ? "NoBorder" : "Button").ContentPadding(0.0f).OnClicked_Lambda([this, Command, I0]()
	{
		OnCommand.ExecuteIfBound(Command, I0);
		return FReply::Handled();
	})[Content];
	Controls.Add(Name, Widget);
	return Widget;
}

// The sprite FlightTopBarExtended is 277 x 151; its digit window, measured in its pixels: the ASL / AGL slot at x 9..30, six digit cells
// of 22 px from x 31, the unit cell at x 163..184, all at y 76..113.
TSharedRef<SWidget> SKspHud::BuildAltimeter()
{
	const FLinearColor Ink(0.01f, 0.01f, 0.01f);
	const bool bArt = Assets->Sprite("FlightTopBarExtended_ASL_AGL_with_shadows") != nullptr;
	const FLinearColor Digits = bArt ? Ink : FLinearColor::White;
	TSharedRef<SOverlay> Cluster = SNew(SOverlay);
	Place(Cluster, 0.0f, 0.0f, 277.0f, 151.0f, Sprite("FlightTopBarExtended_ASL_AGL_with_shadows"));
	Place(Cluster, 0.0f, 0.0f, 277.0f, 151.0f, SAssignNew(AtmosphereGauge, SKspAtmosphereGauge, Assets.ToSharedRef()));
	SAssignNew(AltMode, STextBlock).Tag("alt_mode").Font(Assets->Font(Assets->HasFont() ? 10 : 8, true)).ColorAndOpacity(FSlateColor(FLinearColor::White));
	Place(Cluster, 9.0f, 76.0f, 22.0f, 37.0f, Button("altimeter", KspCommand::AltimeterMode, 0, Centred(AltMode.ToSharedRef())));
	AltDigits.SetNum(DigitCells);
	for (int32 Drum = 0; Drum < DigitCells; ++Drum)
	{
		AltDigits[Drum] = Text(FName(*FString::Printf(TEXT("alt_digit_%d"), Drum)), 20, Digits, true);
		Place(Cluster, 31.0f + 22.0f * float(DigitCells - 1 - Drum), 76.0f, 22.0f, 37.0f, Centred(AltDigits[Drum].ToSharedRef()));
	}
	AltSign = Text("alt_sign", 16, FLinearColor::Red, true);
	Place(Cluster, 27.0f, 76.0f, 10.0f, 37.0f, Centred(AltSign.ToSharedRef()));
	AltUnit = Text("alt_unit", 16, FLinearColor::White, true);
	Place(Cluster, 163.0f, 76.0f, 22.0f, 37.0f, Centred(AltUnit.ToSharedRef()));
	return SNew(SBox).WidthOverride(277.0f).HeightOverride(151.0f)[Cluster];
}

// NavBall_BG_Baked (290 x 236) frames the ball: its ring is centred on (145, 121), it has a dark box for the speed at the top (centre
// (145, 22)) and one for the heading at the bottom; NavBallSpeedGaugeFrame and NavBallHeadingFrame go over them.
TSharedRef<SWidget> SKspHud::BuildNavball()
{
	constexpr float Top = 6.0f;   // the speed frame overhangs the background's top edge
	const float Ball = SKspNavball::Diameter;
	const FLinearColor Green(0.2f, 0.9f, 0.2f);
	TSharedRef<SOverlay> Cluster = SNew(SOverlay);
	Place(Cluster, 145.0f - 0.5f * Ball, Top + 121.0f - 0.5f * Ball, Ball, Ball, SAssignNew(Navball, SKspNavball, &Assets.ToSharedRef().Get()));
	Place(Cluster, 145.0f - 0.5f * Ball, Top + 121.0f - 0.5f * Ball, Ball, Ball, Sprite("navBall_shading"));
	Place(Cluster, 0.0f, Top, 290.0f, 236.0f, Sprite("NavBall_BG_Baked"));
	Place(Cluster, 145.0f - 58.5f, Top + 121.0f - 7.0f, 117.0f, 36.0f, Sprite("NavBallCursor"));

	Place(Cluster, 62.5f, Top - 6.0f, 165.0f, 56.0f, Sprite("NavBallSpeedGaugeFrame"));
	SpeedTitle = Text("speed_title", 10, Green);
	SpeedValue = Text("speed_text", 16, Green, true);
	Place(Cluster, 76.0f, Top + 1.0f, 138.0f, 41.0f, Button("speed", KspCommand::CycleSpeedMode, 0,
		SNew(SBox).Padding(FMargin(4.0f, 1.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SpeedTitle.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[SpeedValue.ToSharedRef()]
		]));

	Place(Cluster, 80.0f, Top + 206.0f, 125.0f, 44.0f, Sprite("NavBallHeadingFrame"));
	Heading = Text("heading", 14);
	Place(Cluster, 127.0f, Top + 210.0f, 61.0f, 24.0f, Centred(Heading.ToSharedRef()));
	// The throttle and G pointers turn about the point the prefab's ThrottleGaugePointer / GeeGaugePointer sit at, (-0.7, +8.15) down from the
	// frame's centre (sharedassets7.assets RectTransforms: SideGauges, the pointer at (0, 10), NavBall_OverlayMask at 79.5); their pictures
	// are 20 long at radius 122, the throttle's to the left and the G force's to the right
	ThrottleNeedle = AddNeedle(Cluster, TEXT("ThrottleGaugePointer"), FVector2f(144.3f, Top + 126.15f), 180.0f, 112.0f, 132.0f, TEXT("GaugeNeedle"), 12.0f);
	GeeNeedle = AddNeedle(Cluster, TEXT("GeeGaugePointer"), FVector2f(144.3f, Top + 126.15f), 0.0f, 112.0f, 132.0f, TEXT("GaugeNeedle"), 12.0f);
	return SNew(SBox).WidthOverride(290.0f).HeightOverride(Top + 250.0f)[Cluster];
}

void SKspHud::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnCommand = Args._OnCommand;
	OnMissionDialog = Args._OnMissionDialog;

	RotationalGauges = LoadKspRotationalGauges(Assets->GetRoot());
	VerticalSpeed = Text("vs_text", 14, FLinearColor::White, true);
	Maneuver = Text("maneuver_readout", 12);
	SinkLed = SNew(SBox).WidthOverride(10.0f).HeightOverride(10.0f)
		[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FSlateColor(FLinearColor::Red))];

	const TSharedRef<SWidget> Altimeter = Panel("AltimeterPanel", "FlightTopBarExtended_ASL_AGL_with_shadows", DarkPanel, 0.0f, BuildAltimeter());
	TSharedRef<SOverlay> Gauge = SNew(SOverlay);
	Place(Gauge, 0.0f, 0.0f, 110.0f, 110.0f, Sprite("GaugeVerticalSpeed"));
	Place(Gauge, 58.0f, 45.0f, 46.0f, 20.0f, Centred(VerticalSpeed.ToSharedRef()));
	Place(Gauge, 50.0f, 28.0f, 10.0f, 10.0f, SinkLed.ToSharedRef());
	// the prefab's dial is 83 x 85 with the pointer's parent at (-1, +1) from its centre and a pointer 22 long to the left (RectTransforms
	// GaugeVerticalSpeed, GaugeVerticalSpeedPointerParent, GaugeVerticalSpeedPointer of sharedassets7.assets), here drawn 110 x 110
	VerticalSpeedNeedle = AddNeedle(Gauge, TEXT("GaugeVerticalSpeed"), FVector2f(55.0f - 110.0f / 83.0f, 55.0f - 110.0f / 85.0f), 180.0f, 0.0f,
		22.0f * 110.0f / 83.0f, TEXT("GaugePointer"), 6.0f * 110.0f / 83.0f, FLinearColor::FromSRGBColor(FColor(255, 199, 0)));
	const TSharedRef<SWidget> Sink = Panel("VerticalSpeedPanel", "GaugeVerticalSpeed", DarkPanel, 0.0f,
		SNew(SBox).WidthOverride(110.0f).HeightOverride(110.0f)[Gauge]);

	const TSharedRef<SWidget> Ball = Panel("NavballPanel", "NavBall_BG_Baked", FLinearColor(0.015f, 0.015f, 0.015f, 0.35f), 0.0f, BuildNavball());
	// RCS 8, SAS 16: KSPActionGroup (KSPActionGroup.cs); the lamps are KSP's sprites, set from core's flight view
	SasLamp = SNew(SKspSprite, Assets->Sprite("LEDSASOff")).WholeCell(true).Tag("sas_lamp");
	RcsLamp = SNew(SKspSprite, Assets->Sprite("LEDRCSOff")).WholeCell(true).Tag("rcs_lamp");
	const TSharedRef<SWidget> Toggles = Panel("TogglePanel", FString(), DarkPanel, 6.0f,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SasLamp.ToSharedRef()]
		+ SVerticalBox::Slot().AutoHeight()[Button("sas", KspCommand::ActionGroup, 16,
			SNew(STextBlock).Margin(FMargin(8.0f, 2.0f)).Text(FText::FromString(TEXT("SAS"))).Font(Assets->Font(12)))]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 4.0f, 0.0f, 0.0f)[RcsLamp.ToSharedRef()]
		+ SVerticalBox::Slot().AutoHeight()[Button("rcs", KspCommand::ActionGroup, 8,
			SNew(STextBlock).Margin(FMargin(8.0f, 2.0f)).Text(FText::FromString(TEXT("RCS"))).Font(Assets->Font(12)))]);

	// the numbers of the two pointers at the navball, under plain captions
	auto Dial = [this](const TCHAR* Caption, TSharedPtr<STextBlock>& Block, const TCHAR* InTag)
	{
		Block = Text(InTag, 13, FLinearColor::White, true);
		return SNew(SBox).WidthOverride(64.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(Caption)).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(FLinearColor(0.6f, 0.6f, 0.6f)))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Block.ToSharedRef()]
		];
	};
	const TSharedRef<SWidget> Gauges = Panel("GaugePanel", FString(), DarkPanel, 4.0f,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Dial(TEXT("Throttle"), Throttle, TEXT("throttle_text"))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)[Dial(TEXT("G force"), Gee, TEXT("gee_text"))]);
	const TSharedRef<SWidget> SasModes = Panel("SasPanel", FString(), DarkPanel, 3.0f, SAssignNew(SasBox, SHorizontalBox));
	SasModes->SetVisibility(EVisibility::Collapsed);

	const TSharedRef<SWidget> Staging = Panel("StagingPanel", FString(), DarkPanel, 6.0f,
		SNew(SBox).MinDesiredWidth(150.0f)[SAssignNew(StagingBox, SVerticalBox)]);
	// the resource app's frame is not among the flight HUD sprites
	const TSharedRef<SWidget> Resources = Panel("ResourcePanel", FString(), LightPanel, 6.0f,
		SNew(SBox).WidthOverride(230.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[Button("resource_mode", KspCommand::ResourceMode, 0,
				SNew(STextBlock).Margin(FMargin(8.0f, 2.0f)).Text(FText::FromString(TEXT("Vessel / Stage"))).Font(Assets->Font(10)))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(ResourceBox, SVerticalBox)]
		]);

	TSharedRef<SOverlay> Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top)
		[
			SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SHorizontalBox::Slot().AutoWidth()[Altimeter]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 0.0f, 0.0f)[Sink]
		]
		// the navball keeps its place at the bottom centre: equal fill slots on both sides, and what comes and goes above it (the SAS modes,
		// the maneuver readout) is in its own slot so that its width moves nothing
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom)
		[
			SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Bottom)
			[
				SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Toggles]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Gauges]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Ball]
			// the box stays while the burn panel in it is collapsed: without this slot the navball would move out of the middle
			+ SHorizontalBox::Slot().FillWidth(1.0f)[SNew(SBox).Visibility(EVisibility::SelfHitTestInvisible).HAlign(HAlign_Left).VAlign(VAlign_Bottom)[BuildBurn()]]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom)
		[
			SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Maneuver.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SasModes]
			// the map view's navball button during a lesson (NavBallToggle; KSPCORE_CMD_TUTORIAL_NAVBALL = 451)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Button("navball_toggle", 451, 0,
				SNew(STextBlock).Margin(FMargin(12.0f, 2.0f)).Text(FText::FromString(TEXT("NavBall"))).Font(Assets->Font(12)))]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility(EVisibility::HitTestInvisible).HeightOverride_Lambda([Ball]() { return FOptionalSize(float(Ball->GetDesiredSize().Y)); })
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom)
		[
			// the control gauges' quadrant is in the corner, as the game has it; the mode buttons and the stages stand on it
			SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
			[
				SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[BuildModes()]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Staging]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[SAssignNew(ControlGauges, SKspControlGauges, Assets.ToSharedRef())]
		]
		// under the clock and the warp arrows of the flight panels (KspFlightPanels)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(0.0f, 72.0f, 0.0f, 0.0f)[BuildFilter()]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top)[Resources]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center)[BuildMission()]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[BuildMissionDialog()];

	// ScreenMessageStyle: upper centre, upper left, upper right, lower centre, kerbal EVA (placed with the upper centre)
	const EHorizontalAlignment Horizontal[5] = { HAlign_Center, HAlign_Left, HAlign_Right, HAlign_Center, HAlign_Center };
	const EVerticalAlignment Vertical[5] = { VAlign_Top, VAlign_Top, VAlign_Top, VAlign_Bottom, VAlign_Top };
	const float Inset[5] = { 160.0f, 160.0f, 320.0f, 300.0f, 190.0f };
	const TSharedRef<SOverlay> Lines = SNew(SOverlay).Visibility(EVisibility::HitTestInvisible);
	MessageLayer = Lines;
	for (int32 I = 0; I < 5; ++I)
	{
		SAssignNew(MessageBoxes[I], SVerticalBox).Visibility(EVisibility::HitTestInvisible);
		Lines->AddSlot().HAlign(Horizontal[I]).VAlign(Vertical[I])
			.Padding(FMargin(10.0f, Vertical[I] == VAlign_Top ? Inset[I] : 0.0f, 10.0f, Vertical[I] == VAlign_Bottom ? Inset[I] : 0.0f))
			[MessageBoxes[I].ToSharedRef()];
	}
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot[Root];
}

void SKspHud::SetNavWaypoint(const FKspNavWaypoint& Waypoint)
{
	Navball->SetWaypoint(Waypoint, Waypoint.bActive && !Waypoint.Icon.IsEmpty() ? Assets->Sprite(TEXT("waypoints/") + Waypoint.Icon) : nullptr);
}

bool SKspHud::NavWaypointOffset(FVector2f& Out) const
{
	return Navball->WaypointOffset(Out);
}

bool SKspHud::NavMarkerOffset(int32 Index, FVector2f& Out) const
{
	return Navball->MarkerOffset(Index, Out);
}

bool SKspHud::IsPointerOverUi() const
{
	for (const TSharedPtr<SWidget>& Widget : Panels)
	{
		if (Widget->GetVisibility().IsVisible() && Widget->IsHovered())
		{
			return true;
		}
	}
	return false;
}

void SKspHud::SetLesson(uint64 InLocks, const TOptional<bool>& MapNavball)
{
	if (InLocks != LessonLocks)
	{
		SasKey.Reset();   // the SAS mode buttons are made again with what is locked now
	}
	LessonLocks = InLocks;
	LessonNavball = MapNavball;
}

void SKspHud::SetInside(bool bIn)
{
	if (bIn == bInside)
	{
		return;
	}
	bInside = bIn;
	for (const FName Name : { FName("NavballPanel"), FName("TogglePanel"), FName("GaugePanel"), FName("SasPanel") })
	{
		if (const TSharedPtr<SWidget> Panel = Controls.FindRef(Name))
		{
			if (bIn)
			{
				Folded.Add(Name, Panel->GetVisibility());
				Panel->SetVisibility(EVisibility::Collapsed);
			}
			else if (const EVisibility* Was = Folded.Find(Name))
			{
				Panel->SetVisibility(*Was);
			}
		}
	}
	SasKey.Reset();   // the SAS mode buttons are made again
}

void SKspHud::ApplyLesson(bool bMapView)
{
	// ControlTypes (ControlTypes.cs): SAS, RCS, MAP_TOGGLE, FLIGHTUIMODE
	const auto Enable = [this](const TCHAR* Name, uint64 Lock)
	{
		if (const TSharedPtr<SWidget> Widget = Controls.FindRef(Name))
		{
			Widget->SetEnabled((LessonLocks & Lock) == 0);
		}
	};
	Enable(TEXT("sas"), 0x20ull);
	Enable(TEXT("rcs"), 0x2000000ull);
	Enable(TEXT("mode_map"), 0x20000000000000ull);
	for (const TCHAR* Name : { TEXT("mode_staging"), TEXT("mode_docking"), TEXT("mode_maneuver") })
	{
		Enable(Name, 0x40000000000000ull);
	}
	const bool bToggle = bMapView && LessonNavball.IsSet();
	Controls["navball_toggle"]->SetVisibility(bToggle ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["NavballPanel"]->SetVisibility(!bToggle || LessonNavball.GetValue() ? EVisibility::Visible : EVisibility::Collapsed);
}

void SKspHud::Update(const FKspHudData& Data)
{
	const FKspReadoutsView& R = Data.Readouts;
	const FKspNavballView& N = Data.Navball;
	Navball->SetView(N);
	Set(Heading, N.Heading);
	Set(Maneuver, N.bManeuver ? N.ManeuverReadout : FString());

	Set(SpeedTitle, R.SpeedTitle);
	Set(SpeedValue, R.SpeedText);
	SpeedTitle->SetJustification(R.SpeedAlignment == 0 ? ETextJustify::Left : R.SpeedAlignment == 2 ? ETextJustify::Right : ETextJustify::Center);

	Set(AltMode, !R.bValid ? FString() : R.AltimeterMode == 2 ? TEXT("AGL") : TEXT("ASL"));
	for (int32 Drum = 0; Drum < AltDigits.Num(); ++Drum)
	{
		Set(AltDigits[Drum], R.bValid && R.DrumDigits.IsValidIndex(Drum) ? FString::FromInt(int32(R.DrumDigits[Drum])) : FString());
	}
	Set(AltSign, R.bValid && R.bNegative ? TEXT("-") : FString());
	Set(AltUnit, R.bValid && R.bHasUnitDrum && R.UnitDigit != 0.0 ? FString::FromInt(int32(R.UnitDigit)) : FString());
	Set(VerticalSpeed, R.bValid ? FString::Printf(TEXT("%.1f"), R.VerticalSpeed) : FString());
	SinkLed->SetVisibility(R.bValid && R.bSinkRateLed ? EVisibility::HitTestInvisible : EVisibility::Hidden);
	// as VerticalSpeedGauge.cs:26 sets it
	if (VerticalSpeedNeedle && R.bValid)
	{
		VerticalSpeedNeedle->SetValue(float(R.VerticalSpeed));
	}

	RebuildStaging(Data.Staging);
	UpdateFlight(Data.Flight);
	UpdateModes(Data.FlightUi, Data.bMapView);
	ApplyLesson(Data.bMapView);
	UpdateBurn(Data.Burn);
	UpdateFilter(Data.bMapView, Data.MapFilter, Data.FilterCounts);
	UpdateMission(Data.Mission);
	RebuildResources(Data.Resources);
	RebuildMessages(Data.Messages);
	if (bInside)
	{
		for (const FName Name : { FName("NavballPanel"), FName("SasPanel") })
		{
			Controls[Name]->SetVisibility(EVisibility::Collapsed);
		}
	}
}

void SKspHud::RebuildStaging(const FKspStagingView& Staging)
{
	FString Key = FString::Printf(TEXT("%d:%d"), int32(Staging.bValid), Staging.CurrentStage);
	for (const FKspStagingStage& Stage : Staging.Stages)
	{
		Key += FString::Printf(TEXT("|%d"), Stage.InverseStage);
		for (const FKspStagingIcon& Icon : Stage.Icons)
		{
			Key += FString::Printf(TEXT(",%u.%d.%d.%u.%s"), Icon.PartId, int32(Icon.bActive), int32(Icon.bGrouped), Icon.GroupedCount, *Icon.Icon);
		}
		Key += FString::Printf(TEXT(";%d.%.0f.%.2f.%.1f"), int32(Stage.bHasDeltaV), Stage.DvActual, Stage.TwrActual, Stage.BurnTime);
	}
	Key += FString::Printf(TEXT("#%d.%.0f"), int32(Staging.bDeltaVReady), Staging.TotalDvActual);
	if (Key == StagingKey)
	{
		return;
	}
	StagingKey = Key;
	StagingBox->ClearChildren();
	if (!Staging.bValid)
	{
		return;
	}
	auto Line = [this](FName InTag, const FString& Value, float Size, float Indent, bool bBold)
	{
		TSharedRef<STextBlock> Block = Text(InTag, Size, FLinearColor::White, bBold);
		Block->SetText(FText::FromString(Value));
		StagingBox->AddSlot().AutoHeight().Padding(Indent, 0.0f, 0.0f, 0.0f)[Block];
	};
	{
		const bool bArt = Assets->Sprite("StageTumblerBackground") != nullptr;
		TSharedRef<STextBlock> Current = Text("stage_current", 16, bArt ? FLinearColor::Black : FLinearColor::White, true);
		Current->SetText(FText::FromString(FString::Printf(TEXT("STAGE %d"), Staging.CurrentStage)));
		StagingBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SBox).WidthOverride(74.0f).HeightOverride(30.0f)[Sprite("StageTumblerBackground")]]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[Current]
		];
	}
	// the vessel total and the per-stage values of VesselDeltaV (KSP shows the actual ones in flight)
	if (Staging.bDeltaVReady)
	{
		Line(TEXT("dv_total"), FString::Printf(TEXT("dV %.0f m/s"), Staging.TotalDvActual), 11, 0.0f, true);
	}
	// stage 0 is the bottom of the stack
	for (int32 S = Staging.Stages.Num() - 1; S >= 0; --S)
	{
		const FKspStagingStage& Stage = Staging.Stages[S];
		Line(FName(*FString::Printf(TEXT("stage_%d"), S)), FString::FromInt(Stage.InverseStage), 12, 0.0f, true);
		if (Stage.bHasDeltaV && (Stage.DvActual > 0.0f || Stage.BurnTime > 0.0))
		{
			TSharedRef<SHorizontalBox> Values = SNew(SHorizontalBox);
			auto Value = [this, &Values, S](const TCHAR* Prefix, const FString& Shown)
			{
				TSharedRef<STextBlock> Block = Text(FName(*FString::Printf(TEXT("%s_%d"), Prefix, S)), 9, FLinearColor(0.7f, 1.0f, 0.7f));
				Block->SetText(FText::FromString(Shown));
				Values->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)[Block];
			};
			Value(TEXT("stage_dv"), FString::Printf(TEXT("%.0f m/s"), Stage.DvActual));
			Value(TEXT("stage_twr"), FString::Printf(TEXT("TWR %.2f"), Stage.TwrActual));
			Value(TEXT("stage_burn"), FString::Printf(TEXT("%.1f s"), Stage.BurnTime));
			StagingBox->AddSlot().AutoHeight().Padding(14.0f, 0.0f, 0.0f, 0.0f)[Values];
		}
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (const FKspStagingIcon& Icon : Stage.Icons)
		{
			if (!Icon.bActive || Icon.bGrouped)
			{
				continue;
			}
			const FName InTag(*FString::Printf(TEXT("icon_%u"), Icon.PartId));
			if (const FKspHudSprite* Picture = Assets->StageIcon(Icon.Icon))
			{
				TSharedRef<STextBlock> Count = Text(InTag, 9);
				Count->SetText(FText::FromString(Icon.GroupedCount > 0 ? FString::Printf(TEXT("+%u"), Icon.GroupedCount) : FString()));
				Row->AddSlot().AutoWidth().VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(24.0f).HeightOverride(24.0f)
						[SNew(SKspSprite, Picture).Tag(FName(*FString::Printf(TEXT("iconimg_%u"), Icon.PartId)))]]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Count]
				];
			}
			else
			{
				Line(InTag, Icon.GroupedCount > 0 ? FString::Printf(TEXT("%s +%u"), *Icon.Icon, Icon.GroupedCount) : Icon.Icon, 10, 14.0f, false);
			}
		}
		StagingBox->AddSlot().AutoHeight().Padding(14.0f, 0.0f, 0.0f, 0.0f)[Row];
	}
}

void SKspHud::UpdateFlight(const FKspFlightView& Flight)
{
	ControlGauges->SetVisibility(Flight.bValid ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	ControlGauges->Update(Flight, float(FApp::GetDeltaTime()));
	AtmosphereGauge->Update(Flight, float(FApp::GetDeltaTime()));
	Set(Throttle, Flight.bValid ? FString::Printf(TEXT("%.0f %%"), 100.0f * Flight.Throttle) : FString());
	Set(Gee, Flight.bValid ? FString::Printf(TEXT("%.2f G"), Flight.GForce) : FString());
	// ThrottleGauge.cs:14 and GeeGauge.cs:14 (a kerbal's jetpack has its own HUD here)
	if (ThrottleNeedle && Flight.bValid)
	{
		ThrottleNeedle->SetValue(float(Flight.Throttle));
	}
	if (GeeNeedle && Flight.bValid)
	{
		GeeNeedle->SetValue(float(Flight.GForce));
	}

	const FString Key = FString::Printf(TEXT("%d%d%d%d.%u.%u.%u"), int32(Flight.bValid), int32(Flight.bSas), int32(Flight.bRcs),
		int32(Flight.bSasUiVisible), Flight.SasShown, Flight.SasUsable, Flight.SasLit);
	if (Key == SasKey)
	{
		return;
	}
	SasKey = Key;
	auto Lamp = [this](const TSharedPtr<SWidget>& Widget, const TCHAR* Name)
	{
		StaticCastSharedPtr<SKspSprite>(Widget)->SetSprite(Assets->Sprite(Name));
	};
	Lamp(SasLamp, Flight.bSas ? TEXT("LEDSASOn") : TEXT("LEDSASOff"));
	Lamp(RcsLamp, Flight.bRcs ? TEXT("LEDRCSOn") : TEXT("LEDRCSOff"));

	// VesselAutopilot.AutopilotMode order; the sprites are matched by name (the button prefab's references are not extracted)
	static const TCHAR* const Sprites[10] = { TEXT("stability"), TEXT("prograde"), TEXT("retrograde"), TEXT("normal"), TEXT("antinormal"),
		TEXT("radial"), TEXT("antiradial"), TEXT("target"), TEXT("antitarget"), TEXT("manoeuver") };
	SasBox->ClearChildren();
	for (int32 Mode = 0; Mode < 10; ++Mode)
	{
		Controls.Remove(FName(*FString::Printf(TEXT("sas_mode_%d"), Mode)));
	}
	const bool bShow = Flight.bValid && Flight.bSasUiVisible && Flight.SasShown != 0;
	if (const TSharedPtr<SWidget> SasPanel = Controls.FindRef("SasPanel"))
	{
		SasPanel->SetVisibility(bShow ? EVisibility::Visible : EVisibility::Collapsed);
	}
	for (int32 Mode = 0; bShow && Mode < 10; ++Mode)
	{
		if (!(Flight.SasShown & (1u << Mode)))
		{
			continue;
		}
		const bool bUsable = (Flight.SasUsable & (1u << Mode)) != 0;
		const bool bLit = (Flight.SasLit & (1u << Mode)) != 0;
		TSharedRef<SWidget> Picture = Assets->Sprite(Sprites[Mode]) ? Sprite(Sprites[Mode])
			: TSharedRef<SWidget>(SNew(STextBlock).Font(Assets->Font(9)).Text(FText::FromString(Sprites[Mode])));
		TSharedRef<SWidget> Widget = Button(FName(*FString::Printf(TEXT("sas_mode_%d"), Mode)), KspCommand::SasMode, Mode,
			SNew(SBox).WidthOverride(24.0f).HeightOverride(24.0f)[Picture]);
		Widget->SetEnabled(bUsable && (LessonLocks & 0x20ull) == 0);
		SasBox->AddSlot().AutoWidth()
		[
			SNew(SBorder).Padding(1.0f).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FSlateColor(bLit ? FLinearColor(0.1f, 0.6f, 0.9f) : FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)))[Widget]
		];
	}
}

void SKspHud::RebuildResources(const TArray<FKspResourceRow>& Rows)
{
	FString Key;
	for (const FKspResourceRow& Row : Rows)
	{
		Key += FString::Printf(TEXT("%d.%s|"), Row.ResourceId, *Row.Name);
	}
	if (Key != ResourceKey)
	{
		ResourceKey = Key;
		ResourceBox->ClearChildren();
		ResourceAmounts.Reset();
		ResourceMaxes.Reset();
		ResourceRates.Reset();
		ResourceBars.Reset();
		for (const FKspResourceRow& Row : Rows)
		{
			auto Block = [this, &Row](const TCHAR* Prefix, bool bBold)
			{
				return Text(FName(*FString::Printf(TEXT("%s_%d"), Prefix, Row.ResourceId)), 10, FLinearColor::Black, bBold);
			};
			TSharedRef<STextBlock> Name = Block(TEXT("res_name"), true);
			Name->SetText(FText::FromString(Row.Name));
			ResourceAmounts.Add(Block(TEXT("res_amount"), false));
			ResourceMaxes.Add(Block(TEXT("res_max"), false));
			ResourceRates.Add(Block(TEXT("res_rate"), false));
			TSharedPtr<SProgressBar> Bar;
			ResourceBox->AddSlot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 0.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Name]
				+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(6.0f)[SAssignNew(Bar, SProgressBar)]]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f)[ResourceAmounts.Last().ToSharedRef()]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Center)[ResourceRates.Last().ToSharedRef()]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)[ResourceMaxes.Last().ToSharedRef()]
				]
			];
			ResourceBars.Add(Bar);
		}
	}
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		SetRich(ResourceAmounts[I], Rows[I].AmountText);
		SetRich(ResourceMaxes[I], Rows[I].MaxText);
		SetRich(ResourceRates[I], Rows[I].RateText);
		ResourceBars[I]->SetPercent(Rows[I].Bar);
	}
}

void SKspHud::RebuildMessages(const TArray<FKspScreenMessage>& Messages)
{
	// a post puts its line last in its area (PostMessage's SetAsLastSibling, ScreenMessages.cs:380), a repeated post too
	TArray<FKspScreenMessage> Ordered = Messages;
	Ordered.StableSort([](const FKspScreenMessage& A, const FKspScreenMessage& B) { return A.StartTime < B.StartTime; });
	FString Key;
	for (const FKspScreenMessage& Message : Ordered)
	{
		Key += FString::Printf(TEXT("%d.%s|"), Message.Style, *Message.Text);
	}
	if (Key == MessageKey)
	{
		return;
	}
	MessageKey = Key;
	for (const TSharedPtr<SVerticalBox>& Box : MessageBoxes)
	{
		Box->ClearChildren();
	}
	for (int32 I = 0; I < Ordered.Num(); ++I)
	{
		FLinearColor Color = FLinearColor(1.0f, 0.85f, 0.2f);
		TSharedRef<STextBlock> Block = Text(FName(*FString::Printf(TEXT("msg_%d"), I)), 14, FLinearColor::White, true);
		Block->SetText(FText::FromString(KspPlainText(Ordered[I].Text, Color)));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowOffset(FVector2D(1.0, 1.0));
		MessageBoxes[FMath::Clamp(Ordered[I].Style, 0, 4)]->AddSlot().AutoHeight().HAlign(HAlign_Center)[Block];
	}
}
