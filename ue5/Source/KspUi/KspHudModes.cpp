// The flight HUD's mode buttons and the docking mode's lamps (WP-UE-14e): staging, docking, map, maneuver, as FlightUIModeController.cs has
// them. What a press does is core's (kspcore_frame.h, KSPCORE_CMD_FLIGHT_UI_MODE with i1 = 1). The pictures are the game's; where they stand is
// this shell's (the canvas transforms are not extracted): KSP has them in this order at the lower left too.
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspHudGauges.h"
#include "KspNavball.h"
#include "KspSim.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** Off and On are the symbol's two pictures. The maneuver button's symbol is matched by its look: the prefab's reference is not extracted. */
	struct FModeButton
	{
		const TCHAR* Name;
		const TCHAR* Plate;
		const TCHAR* Off;
		const TCHAR* On;
		const TCHAR* Text;
		const TCHAR* Tip;
	};
	const FModeButton ModeButtons[4] = {
		{ TEXT("mode_staging"), TEXT("FlightUIModeButtons_Staging"), TEXT("FlightUIModeButtons_Staging_stateMap_0"), TEXT("FlightUIModeButtons_Staging_stateMap_1"), TEXT("STG"), TEXT("Show or hide the stages. While they are hidden, Space does not stage.") },
		{ TEXT("mode_docking"), TEXT("FlightUIModeButtons_Dock"), TEXT("FlightUIModeButtons_Dock_stateMap_0"), TEXT("FlightUIModeButtons_Dock_stateMap_1"), TEXT("DOCK"), TEXT("Docking mode: W A S D move the ship, Space switches between moving and turning.") },
		{ TEXT("mode_map"), TEXT("FlightUIModeButtons_Map"), TEXT("FlightUIModeButtons_Map_stateMap_0"), TEXT("FlightUIModeButtons_Map_stateMap_1"), TEXT("MAP"), TEXT("Map view") },
		{ TEXT("mode_maneuver"), TEXT("FlightUIModeButtons_Maneuver"), TEXT("ManNode_Maneuvers_0"), TEXT("ManNode_Maneuvers_1"), TEXT("NODE"), TEXT("Maneuver mode") },
	};

	// Half the size of the pictures. In a cell of 128 x 128 pixels the button itself is 112 x 66, its middle at (64, 56).
	constexpr float ModeCell = 64.0f, ModePlateHeight = 36.0f, ModeRaise = 28.0f - 0.5f * ModePlateHeight;
	constexpr float LampCell = 32.0f;   // of 82 pixels, most of them the glow of the lit lamp

	/** The cells are higher than the buttons (ModePlateHeight): the padding below is negative then, or the overlay would press them flat. */
	void PutMode(const TSharedRef<SOverlay>& Cluster, float X, float Y, float W, float H, const TSharedRef<SWidget>& Widget)
	{
		Cluster->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(X, Y, 0.0f, FMath::Min(0.0f, ModePlateHeight - Y - H))
			[SNew(SBox).WidthOverride(W).HeightOverride(H)[Widget]];
	}
}

TSharedRef<SWidget> SKspHud::BuildModes()
{
	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible);

	// the docking mode's two lamps (LEDLin.cs, LEDRot.cs). In KSP only Space switches; here a click on a lamp does too
	TSharedRef<SHorizontalBox> Lamps = SNew(SHorizontalBox);
	for (int32 I = 0; I < 2; ++I)
	{
		const bool bRotation = I == 1;
		const FKspHudSprite* Off = Assets->Sprite(bRotation ? TEXT("LED_rot_off") : TEXT("LED_lin_off"));
		const TSharedRef<SKspSprite> Lamp = SNew(SKspSprite, Off).WholeCell(true).Tag(bRotation ? "dock_rot" : "dock_lin");
		DockLamps[I] = Lamp;
		DockTexts[I] = Text(bRotation ? "dock_rot_text" : "dock_lin_text", 9, FLinearColor::White, true);
		DockTexts[I]->SetText(FText::FromString(bRotation ? TEXT("ROT") : TEXT("LIN")));
		const TSharedRef<SWidget> Widget = Button(bRotation ? "dock_rotate" : "dock_translate", KspCommand::DockingRotation, bRotation ? 1 : 0,
			SNew(SBox).WidthOverride(LampCell).HeightOverride(LampCell + 14.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(SBox).WidthOverride(LampCell).HeightOverride(LampCell)[Lamp]]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[DockTexts[I].ToSharedRef()]
			]);
		Widget->SetToolTipText(FText::FromString(bRotation ? TEXT("W A S D turn the ship (Space switches)") : TEXT("W A S D move the ship (Space switches)")));
		Lamps->AddSlot().AutoWidth()[Widget];
	}
	const TSharedRef<SWidget> Docking = Panel("DockingPanel", FString(), FLinearColor(0.015f, 0.015f, 0.015f, 0.8f), 2.0f, Lamps);
	Docking->SetVisibility(EVisibility::Collapsed);
	Column->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)[Docking];

	TSharedRef<SVerticalBox> Buttons = SNew(SVerticalBox);
	for (int32 I = 0; I < 4; ++I)
	{
		const FModeButton& Entry = ModeButtons[I];
		TSharedRef<SOverlay> Cluster = SNew(SOverlay);
		const FKspHudSprite* Plate = Assets->Sprite(FString(Entry.Plate) + TEXT("_0"));
		const FKspHudSprite* Symbol = Assets->Sprite(Entry.Off);
		if (Plate && Symbol)
		{
			PutMode(Cluster, 0.0f, -ModeRaise, ModeCell, ModeCell, SAssignNew(ModePlates[I], SKspSprite, Plate).WholeCell(true).Visibility(EVisibility::HitTestInvisible));
			// three symbols are drawn in a cell like the button's; the maneuver button's is a small picture of its own
			const FVector2f Size = 0.5f * Symbol->Cell;
			PutMode(Cluster, 0.5f * (ModeCell - Size.X), Size.Y >= ModeCell ? -ModeRaise : 0.5f * (ModePlateHeight - Size.Y), Size.X, Size.Y,
				SAssignNew(ModeSymbols[I], SKspSprite, Symbol).WholeCell(true).Visibility(EVisibility::HitTestInvisible));
		}
		else
		{
			ModeTexts[I] = Text(FName(*FString::Printf(TEXT("%s_text"), Entry.Name)), 10, FLinearColor::White, true);
			ModeTexts[I]->SetText(FText::FromString(Entry.Text));
			Cluster->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)[ModeTexts[I].ToSharedRef()];
		}
		// not focusable: Space is the stage key. The map's button says which way: core's command does not toggle
		const TSharedRef<SButton> Widget = SNew(SButton).IsFocusable(false).ButtonStyle(FCoreStyle::Get(), Plate && Symbol ? "NoBorder" : "Button").ContentPadding(0.0f)
			.ToolTipText(FText::FromString(Entry.Tip))
			.OnClicked_Lambda([this, I]()
			{
				static const int32 Modes[4] = { KspFlightUi::Staging, KspFlightUi::Docking, KspFlightUi::Map, KspFlightUi::ManeuverInfo };
				if (Modes[I] == KspFlightUi::Map)
				{
					OnCommand.ExecuteIfBound(KspCommand::MapView, bMapShown ? 0 : 1);
				}
				else
				{
					OnCommand.ExecuteIfBound(KspCommand::FlightUiMode, Modes[I]);
				}
				return FReply::Handled();
			})
			[SNew(SBox).WidthOverride(ModeCell).HeightOverride(ModePlateHeight)[Cluster]];
		Controls.Add(Entry.Name, Widget);
		Buttons->AddSlot().AutoHeight()[Widget];
	}
	const TSharedRef<SWidget> Modes = Panel("ModePanel", FString(), FLinearColor(0.015f, 0.015f, 0.015f, 0.8f), 2.0f, Buttons);
	Modes->SetVisibility(EVisibility::Collapsed);
	Column->AddSlot().AutoHeight()[Modes];
	return Column;
}

void SKspHud::UpdateModes(const FKspFlightUiView& Ui, bool bMapView)
{
	bMapShown = bMapView;
	ControlGauges->SetDocking(Ui.bValid && Ui.Mode == KspFlightUi::Docking);
	Controls["ModePanel"]->SetVisibility(Ui.bValid ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["DockingPanel"]->SetVisibility(Ui.bValid && Ui.Mode == KspFlightUi::Docking ? EVisibility::Visible : EVisibility::Collapsed);
	// StageManager.Visible alone decides over the list, in every mode (StageManager.cs:1357)
	Controls["StagingPanel"]->SetVisibility(Ui.bValid && !Ui.bStageStack ? EVisibility::Collapsed : EVisibility::Visible);
	if (!Ui.bValid)
	{
		return;
	}
	// FlightUIModeController.UpdateHighlighting (:266)
	const bool bLit[4] = { Ui.bStageStack, Ui.Mode == KspFlightUi::Docking, bMapView, Ui.Mode == KspFlightUi::ManeuverInfo || Ui.Mode == KspFlightUi::ManeuverEdit };
	for (int32 I = 0; I < 4; ++I)
	{
		ModesLit[I] = bLit[I];
		const FModeButton& Entry = ModeButtons[I];
		if (ModePlates[I])
		{
			const SButton& Widget = static_cast<const SButton&>(*Controls[Entry.Name]);
			const TCHAR* State = Widget.IsPressed() ? TEXT("_2") : Widget.IsHovered() ? TEXT("_1") : TEXT("_0");
			const FKspHudSprite* Plate = Assets->Sprite(FString(Entry.Plate) + State);
			if (Plate && Plate != ModePlates[I]->GetSprite())
			{
				ModePlates[I]->SetSprite(Plate);
			}
			const FKspHudSprite* Symbol = Assets->Sprite(bLit[I] ? Entry.On : Entry.Off);
			if (Symbol && Symbol != ModeSymbols[I]->GetSprite())
			{
				ModeSymbols[I]->SetSprite(Symbol);
			}
		}
		else
		{
			ModeTexts[I]->SetColorAndOpacity(FSlateColor(bLit[I] ? FLinearColor(0.4f, 1.0f, 0.4f) : FLinearColor(0.6f, 0.6f, 0.6f)));
		}
	}
	for (int32 I = 0; I < 2; ++I)
	{
		const bool bOn = (I == 1) == Ui.bRotation;
		DockTexts[I]->SetColorAndOpacity(FSlateColor(bOn ? FLinearColor::White : FLinearColor(0.35f, 0.35f, 0.35f)));
		const FKspHudSprite* Lamp = Assets->Sprite(FString(I == 1 ? TEXT("LED_rot_") : TEXT("LED_lin_")) + (bOn ? TEXT("on") : TEXT("off")));
		if (Lamp && Lamp != DockLamps[I]->GetSprite())
		{
			DockLamps[I]->SetSprite(Lamp);
		}
	}
}
