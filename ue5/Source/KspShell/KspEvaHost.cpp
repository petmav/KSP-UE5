#include "KspEvaHost.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "KspEva.h"
#include "KspHudAssets.h"
#include "KspPartWindowHost.h"
#include "KspSceneFlow.h"
#include "KspScreenLayers.h"
#include "KspShell.h"
#include "KspSim.h"

namespace KspEvaHostLocal
{
	/** Bits of FKspInputFrame's masks (Unity's mouse buttons 0 and 1). */
	constexpr uint32 LeftButton = 1u << 0, RightButton = 1u << 1;
	/** Mouse.Left.GetClick (Mouse.cs:73): the button is up again within GameSettings.DOUBLECLICK_MOUSESPEED, else it is a drag. */
	constexpr double ClickSeconds = 0.2;
	/** The crew changes rarely, and reading it asks core once per part. */
	constexpr double CrewSeconds = 0.5;
	/** ScreenMessages.PostScreenMessage(..., 5f, UPPER_CENTER): CrewHatchController.cs:189 */
	constexpr double SaidSeconds = 5.0;
	/** PartItemTransfer.scMsgInstruction (PartItemTransfer.cs:43) */
	constexpr double InstructionSeconds = 15.0;
	/** Highlighter.colorPartTransferSourceHighlight, ...SourceHover, ...DestHighlight, ...DestHover (Highlighter.cs:255-261) */
	const FLinearColor SourceColour(66.0f / 85.0f, 0.3176471f, 0.007843138f), SourceHover(1.0f, 0.694f, 0.0f);
	const FLinearColor TargetColour(0.5490196f, 1.0f, 0.8588235f), TargetHover(0.04313726f, 83.0f / 85.0f, 0.9176471f);
	constexpr int32 UpperCentre = 0, KerbalEva = 4;

	FString Tourist() { return TEXT("Tourist"); }
}
using namespace KspEvaHostLocal;

void FKspEvaHost::HandleInput(const FKspInputFrame& Input, const FKspSim& Sim)
{
	const FKspCameraState& View = Sim.Camera();
	const double Now = double(Input.RealTimeSinceStartup);
	const FVector2D Size(Input.ScreenWidth, Input.ScreenHeight);
	const bool bFlight = View.bValid && !View.bMapValid && Size.X > 0.0 && Size.Y > 0.0;
	if (MenuPart != 0)
	{
		HoverPart = 0;
		// CrewHatchDialog.LateUpdate: a press beside it closes it
		if ((Input.MouseButtonsDown & (LeftButton | RightButton)) != 0 && !(Widget && Widget->IsPointerOverMenu()))
		{
			MenuPart = 0;
		}
		ClickStart = -1.0;
		return;
	}
	HoverPart = 0;
	TransferHover = 0;
	if (bTransfer)
	{
		// PartSelector.LateUpdate: a click of either button on a highlighted part; the hatches do not answer meanwhile (CrewHatchController.cs:102)
		if (!bFlight || !Input.bHasFocus || Input.bUiHoverLock || Sim.IsMouseLookLocked() || Sim.FrameState().bPaused)
		{
			ClickStart = -1.0;
			return;
		}
		TransferHover = FKspPartWindowHost::PickPart(Sim, FVector2D(Input.MousePosition.X, Size.Y - Input.MousePosition.Y), Size);
		if (Input.MouseButtonsDown & (LeftButton | RightButton))
		{
			ClickStart = Now;
		}
		if ((Input.MouseButtonsUp & (LeftButton | RightButton)) && ClickStart >= 0.0)
		{
			FLinearColor Colour;
			if (Now - ClickStart <= ClickSeconds && TransferHover != 0 && PartHighlight(TransferHover, Colour))
			{
				PickPart(TransferHover);
			}
			ClickStart = -1.0;
		}
		return;
	}
	// CrewHatchController.LateUpdate (CrewHatchController.cs:91)
	if (!bFlight || !Input.bHasFocus || Input.bUiHoverLock || Sim.IsMouseLookLocked() || Sim.FrameState().bPaused || Data.bQuestion)
	{
		ClickStart = -1.0;
		return;
	}
	const FVector2D Pixel(Input.MousePosition.X, Size.Y - Input.MousePosition.Y);   // Unity's origin is the lower left corner
	const double Scale = 2.0 * FMath::Tan(0.5 * FMath::DegreesToRadians(double(View.VerticalFov))) / Size.Y;
	const FVector Ray = View.Rotation.RotateVector(FVector(1.0, (Pixel.X - 0.5 * Size.X) * Scale, (0.5 * Size.Y - Pixel.Y) * Scale).GetSafeNormal());
	Data.Pointer = Pixel / Size;
	if (!FKspEva::PickHatch(Sim, View.Position, Ray, HoverPart, HoverHatch))
	{
		HoverPart = 0;
		ClickStart = -1.0;
		return;
	}
	if (Input.MouseButtonsDown & LeftButton)
	{
		ClickStart = Now;
	}
	if ((Input.MouseButtonsUp & LeftButton) && ClickStart >= 0.0)
	{
		if (Now - ClickStart <= ClickSeconds)
		{
			OpenMenu(HoverPart, HoverHatch, Data.Pointer, Sim);
			HoverPart = 0;
		}
		ClickStart = -1.0;
	}
}

bool FKspEvaHost::PartHighlight(uint32 PartId, FLinearColor& OutColour) const
{
	if (PartId != 0 && PartId == HoverPart)
	{
		OutColour = HighlightColour();
		return true;
	}
	if (!bTransfer)
	{
		return false;
	}
	const bool bHover = PartId == TransferHover;
	if (Transfer.FreeParts.Contains(PartId))
	{
		OutColour = bHover ? TargetHover : TargetColour;
		return true;
	}
	if (PartId == Transfer.PartId || Transfer.FullParts.Contains(PartId))
	{
		OutColour = bHover ? SourceHover : SourceColour;
		return true;
	}
	return false;
}

void FKspEvaHost::OpenMenu(uint32 PartId, int32 Hatch, const FVector2D& Fraction, const FKspSim& Sim)
{
	MenuPart = PartId;
	MenuHatch = Hatch;
	Data.MenuAt = Fraction;
	const FKspVesselState* Active = Sim.ActiveVessel();
	MenuVessel = Active ? Active->Id : 0;
	MenuSituation = Active ? Active->Situation : 0;
	MenuParts = Active ? Active->PartCount : 0;
	MenuCamera = Sim.Camera().Mode;
}

FKspEvaCrewList FKspEvaHost::MenuOf(const FKspSim& Sim, uint32 PartId) const
{
	// CrewHatchDialog.CreatePanelContent (CrewHatchDialog.cs:139). Its second line counts the seats too, which core does not tell here
	FKspEvaCrewList Out;
	const FString Title = Sim.PartTitle(PartId);
	Out.Title = FKspSceneFlow::Localize(TEXT("#autoLOC_900979"), &Title);
	TArray<FKspEvaCrew> Crew;
	FKspEva::ReadCrew(Sim, PartId, Crew);
	if (Crew.IsEmpty())
	{
		Out.Note = FKspSceneFlow::Localize(TEXT("#autoLOC_6002404"));
	}
	for (int32 I = 0; I < Crew.Num(); ++I)
	{
		Out.Rows.Add({ PartId, I, Crew[I].Name, FString::Printf(TEXT("%s %d"), *Crew[I].Trait, Crew[I].Level), Crew[I].Trait != Tourist() });
	}
	return Out;
}

FKspEvaCrewList FKspEvaHost::CrewOf(const FKspSim& Sim) const
{
	FKspEvaCrewList Out;
	const FKspVesselState* Active = Sim.ActiveVessel();
	if (!Active || Active->VesselType == KspVesselType::Eva)
	{
		return Out;
	}
	const TConstArrayView<FKspPartState> Parts = Sim.Parts();
	TArray<FKspEvaCrew> Crew;
	for (uint32 P = Active->FirstPart; P < Active->FirstPart + Active->PartCount && P < uint32(Parts.Num()); ++P)
	{
		if (Parts[P].Flags & 1u)
		{
			continue;   // dead
		}
		FKspEva::ReadCrew(Sim, Parts[P].Id, Crew);
		for (int32 I = 0; I < Crew.Num(); ++I)
		{
			Out.Rows.Add({ Parts[P].Id, I, Crew[I].Name, FString::Printf(TEXT("%s %d, %s"), *Crew[I].Trait, Crew[I].Level, *Sim.PartTitle(Parts[P].Id)),
				Crew[I].Trait != Tourist() });
		}
	}
	Out.Title = FString::Printf(TEXT("%s %d"), *FKspSceneFlow::Localize(TEXT("#autoLOC_900979")).Replace(TEXT("<<1>>"), TEXT("")).TrimStartAndEnd(), Out.Rows.Num());
	return Out;
}

void FKspEvaHost::Say(const FString& Text)
{
	if (!Text.IsEmpty())
	{
		Said.Emplace(Text, SaidSeconds);
	}
}

void FKspEvaHost::RemoveWidget()
{
	if (bInViewport && Widget && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
	}
	bInViewport = false;
}

void FKspEvaHost::Close()
{
	RemoveWidget();
	Widget.Reset();
	WidgetAssets = nullptr;
	Data = FKspEvaHudData();
	HoverPart = 0;
	MenuPart = 0;
	ClickStart = -1.0;
	Leaving.Reset();
	Starting.Reset();
	Transfer = FKspCrewTransfer();
	bTransfer = false;
	Picked = 0;
	TransferHover = 0;
	Answer.Reset();
	CrewAge = 0.0;
	CrewVessel = 0;
	Refusal.Reset();
	Said.Reset();
	Messages.Reset();
}

bool FKspEvaHost::IsPointerOver() const
{
	return Widget && bInViewport && Widget->IsPointerOver();
}

void FKspEvaHost::Update(UWorld* World, FKspSim& Sim, const FKspHudAssets* Assets, TConstArrayView<FKspScreenMessage> Posted, double Dt)
{
	// a refusal of the frame before: core has posted most of them as KSP does, the others are said here
	if (!Refusal.IsEmpty())
	{
		if (!Posted.ContainsByPredicate([this](const FKspScreenMessage& M) { return M.Text == Refusal; }))
		{
			Say(Refusal);
		}
		Refusal.Reset();
	}
	for (int32 I = Said.Num() - 1; I >= 0; --I)
	{
		Said[I].Value -= Dt;
		if (Said[I].Value <= 0.0)
		{
			Said.RemoveAt(I);
		}
	}

	const FKspVesselState* Active = Sim.ActiveVessel();
	const int32 ActiveId = Active ? Active->Id : 0;
	for (const FLeave& Go : Leaving)
	{
		FString Why;
		if (const int32 Kerbal = FKspEva::Start(Sim, Go.PartId, Go.CrewIndex, Go.Hatch, Why))
		{
			LastKerbal = Kerbal;
			UE_LOG(LogKspShell, Log, TEXT("EVA: crew member %d of part %u is vessel %d"), Go.CrewIndex, Go.PartId, Kerbal);
		}
		else
		{
			UE_LOG(LogKspShell, Log, TEXT("EVA refused: %s"), *Why);
			Refusal = Why;
		}
		MenuPart = 0;   // CrewHatchDialog.OnBtnEVA ends it either way
		CrewAge = 0.0;
	}
	Leaving.Reset();
	for (const TPair<uint32, FString>& Start : Starting)
	{
		Sim.StartCrewTransfer(Start.Key, Start.Value);
		MenuPart = 0;   // CrewHatchController.OnTransferBtn ends the dialog
	}
	Starting.Reset();
	if (Picked != 0 && bTransfer)
	{
		Sim.PickCrewTransfer(Picked);
	}
	Picked = 0;
	const bool bWasTransfer = bTransfer;
	bTransfer = Sim.ReadCrewTransfer(Transfer);
	TransferSeconds = bTransfer && bWasTransfer ? TransferSeconds + Dt : 0.0;
	if (bWasTransfer && !bTransfer)
	{
		CrewAge = 0.0;   // who sits where may have changed
		TransferHover = 0;
	}
	if (Answer.IsSet())
	{
		FString Why;
		if (!Answer.GetValue())
		{
			FKspEva::DeclineBoard(Sim, ActiveId);
		}
		else if (!FKspEva::Board(Sim, ActiveId, Why))
		{
			Refusal = Why;
		}
		Answer.Reset();
		CrewAge = 0.0;
	}

	const FKspCameraState& View = Sim.Camera();
	const bool bFlight = View.bValid && !View.bMapValid;
	if (MenuPart != 0 && (!bFlight || Sim.FrameState().bPaused || ActiveId != MenuVessel || (Active && (Active->Situation != MenuSituation || Active->PartCount != MenuParts)) ||
		View.Mode != MenuCamera || !Sim.Parts().ContainsByPredicate([this](const FKspPartState& P) { return P.Id == MenuPart && !(P.Flags & 1u); })))
	{
		MenuPart = 0;
	}
	if (!bFlight)
	{
		HoverPart = 0;
	}

	// the kerbal under control
	Messages.Reset();
	Data.bQuestion = false;
	FKspEvaState State;
	if (Active && Active->VesselType == KspVesselType::Eva && FKspEva::ReadState(Sim, ActiveId, State))
	{
		TArray<FString> Lines;
		State.Prompts.ParseIntoArrayLines(Lines);
		for (const FString& Line : Lines)
		{
			FKspScreenMessage& M = Messages.AddDefaulted_GetRef();
			M.Style = KerbalEva;
			M.Text = Line;
		}
		if (State.Has(KspEvaFlag::BoardQuestion))
		{
			// KerbalEVA.checkExperiments (KerbalEVA.cs:6687)
			const FString Airlock = Sim.PartTitle(State.AirlockPartId);
			Data.bQuestion = true;
			Data.QuestionText = FKspSceneFlow::Localize(TEXT("#autoLOC_116006"), &Airlock);
			Data.QuestionTitle = FKspSceneFlow::Localize(TEXT("#autoLOC_116007"));
			Data.QuestionYes = FKspSceneFlow::Localize(TEXT("#autoLOC_116008"));
			Data.QuestionNo = FKspSceneFlow::Localize(TEXT("#autoLOC_116009"));
		}
	}
	if (bTransfer && TransferSeconds < InstructionSeconds)
	{
		// gone with the transfer (PartItemTransfer.cs:125): that is why core gives it here and not as a message
		FKspScreenMessage& M = Messages.AddDefaulted_GetRef();
		M.Style = UpperCentre;
		M.Text = Transfer.Instruction;
		M.Duration = float(InstructionSeconds);
	}
	for (const TPair<FString, double>& Line : Said)
	{
		FKspScreenMessage& M = Messages.AddDefaulted_GetRef();
		M.Style = UpperCentre;
		M.Text = Line.Key;
		M.Duration = float(SaidSeconds);
	}

	// the crew of the ship
	CrewAge -= Dt;
	const uint32 PartCount = Active ? Active->PartCount : 0;
	if (CrewAge <= 0.0 || ActiveId != CrewVessel || PartCount != CrewParts)
	{
		CrewAge = CrewSeconds;
		CrewVessel = ActiveId;
		CrewParts = PartCount;
		Data.Crew = CrewOf(Sim);
	}
	Data.Tooltip = HoverPart != 0 ? FKspSceneFlow::Localize(TEXT("#autoLOC_6002259")) : FString();
	Data.bMenu = MenuPart != 0;
	Data.Menu = Data.bMenu ? MenuOf(Sim, MenuPart) : FKspEvaCrewList();

	if (!Assets || Assets != WidgetAssets)
	{
		RemoveWidget();
		Widget.Reset();
		WidgetAssets = Assets;
	}
	if (!Assets || !bFlight)
	{
		RemoveWidget();   // back when the flight view is
		return;
	}
	if (!Widget)
	{
		// the clicks are kept for the next Update: a command must not come from inside a widget's own handler
		SAssignNew(Widget, SKspEvaHud, Assets)
			.OnLeave_Lambda([this](uint32 Part, int32 Index, bool bMenu) { Leave(Part, Index, bMenu ? MenuHatch : FKspEva::AnyHatch); })
			.OnTransfer_Lambda([this](uint32 Part, const FString& Kerbal) { StartTransfer(Part, Kerbal); })
			.OnAnswer_Lambda([this](bool bYes) { Answer = bYes; });
	}
	Widget->Update(Data);
	if (!bInViewport && World && World->GetFirstPlayerController() && GEngine->GameViewport && World->GetGameViewport() == GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(Widget.ToSharedRef(), KspScreenLayer::Dialogs);
		bInViewport = true;
	}
}
