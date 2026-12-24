#include "KspDebugWindow.h"

#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FSlateFontInfo DebugFont(int32 Size = 10) { return FCoreStyle::GetDefaultFontStyle("Mono", Size); }

	FLinearColor StatusColor(int32 Status)
	{
		return Status == KspConsoleStatus::Ok ? FLinearColor(0.85f, 0.9f, 0.85f)
			: Status == KspConsoleStatus::Unavailable ? FLinearColor(1.0f, 0.8f, 0.3f)
			: FLinearColor(1.0f, 0.45f, 0.4f);
	}
}

void SKspDebugWindow::Construct(const FArguments& Args)
{
	OnRun = Args._OnRun;
	OnSet = Args._OnSet;
	OnPage = Args._OnPage;
	OnClosed = Args._OnClosed;

	const TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
	const TCHAR* Names[] = { TEXT("console"), TEXT("cheats"), TEXT("physics"), TEXT("contracts"), TEXT("kerbals") };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
	{
		Tabs->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 3.0f, 0.0f)
		[
			Button(FName(*(FString(TEXT("tab_")) + Names[I])), Names[I], [this, I]() { ShowPage(EKspDebugPage(I)); })
		];
	}
	Tabs->AddSlot().FillWidth(1.0f);
	Tabs->AddSlot().AutoWidth()[Button("close", TEXT("X"), [this]() { OnClosed.ExecuteIfBound(); })];

	const TSharedRef<SWidget> Console = SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1.0f)[SAssignNew(Output, SScrollBox)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SAssignNew(Input, SEditableTextBox)
			.Font(DebugFont())
			.HintText(FText::FromString(TEXT("/help lists the commands")))
			.ClearKeyboardFocusOnCommit(false)
			.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Type)
			{
				if (Type == ETextCommit::OnEnter)
				{
					Submit();
				}
			})
			.OnKeyDownHandler_Lambda([this](const FGeometry&, const FKeyEvent& Event)
			{
				if (Event.GetKey() == EKeys::Up || Event.GetKey() == EKeys::Down)
				{
					Walk(Event.GetKey() == EKeys::Up);
					return FReply::Handled();
				}
				return FReply::Unhandled();
			})
		];

	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(12.0f)
		[
			SAssignNew(Frame, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FSlateColor(FLinearColor(0.015f, 0.02f, 0.028f, 0.95f))).Padding(8.0f)
			[
				SNew(SBox).WidthOverride(680.0f).HeightOverride(440.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Tabs]
					+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 6.0f)
					[
						SAssignNew(Switcher, SWidgetSwitcher)
						+ SWidgetSwitcher::Slot()[Console]
						+ SWidgetSwitcher::Slot()[PageBox(Cheats)]
						+ SWidgetSwitcher::Slot()[PageBox(Physics)]
						+ SWidgetSwitcher::Slot()[PageBox(Contracts)]
						+ SWidgetSwitcher::Slot()[PageBox(Kerbals)]
					]
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Status, STextBlock).Font(DebugFont(9)).AutoWrapText(true)]
				]
			]
		]
	];
}

TSharedRef<SWidget> SKspDebugWindow::PageBox(TSharedPtr<SVerticalBox>& Box)
{
	return SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Box, SVerticalBox)];
}

TSharedRef<SWidget> SKspDebugWindow::Button(FName Name, const FString& Text, TFunction<void()> Click)
{
	Clicks.Add(Name, Click);
	// not focusable: a focused button would take Space, which is KSP's stage key
	return SNew(SButton).IsFocusable(false).ContentPadding(FMargin(6.0f, 1.0f))
		.OnClicked_Lambda([this, Name]()
		{
			Press(Name);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(FText::FromString(Text)).Font(DebugFont())
		];
}

TSharedRef<STextBlock> SKspDebugWindow::Label(const FString& Text, const FLinearColor& Color)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(DebugFont()).ColorAndOpacity(FSlateColor(Color));
}

bool SKspDebugWindow::Press(FName Name)
{
	const TFunction<void()>* Found = Clicks.Find(Name);
	if (!Found)
	{
		return false;
	}
	// a copy: the click may rebuild the page, which replaces the map's entry
	const TFunction<void()> Click = *Found;
	Click();
	return true;
}

void SKspDebugWindow::ShowPage(EKspDebugPage InPage)
{
	Page = InPage;
	Switcher->SetActiveWidgetIndex(int32(Page));
	Status->SetText(FText::GetEmpty());
	OnPage.ExecuteIfBound(Page);
}

bool SKspDebugWindow::HasTextFocus() const
{
	// only the text fields are focusable
	return HasKeyboardFocus() || HasFocusedDescendants();
}

void SKspDebugWindow::FocusInput()
{
	if (Page == EKspDebugPage::Console && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(Input, EFocusCause::SetDirectly);
	}
}

bool SKspDebugWindow::IsPointerOver() const
{
	return Frame && Frame->IsHovered();
}

FString SKspDebugWindow::GetInputText() const
{
	return Input->GetText().ToString();
}

void SKspDebugWindow::SetInputText(const FString& Text)
{
	Input->SetText(FText::FromString(Text));
}

void SKspDebugWindow::Submit()
{
	const FString Line = GetInputText().TrimStartAndEnd();
	SetInputText(FString());
	if (Line.IsEmpty())
	{
		return;
	}
	History.Add(Line);
	OnRun.ExecuteIfBound(Line);
}

void SKspDebugWindow::Walk(bool bOlder)
{
	FString Text = GetInputText();
	if (bOlder ? History.Older(Text) : History.Newer(Text))
	{
		SetInputText(Text);
	}
}

void SKspDebugWindow::SetLog(const FKspConsoleLog& Log)
{
	if (Log.GetSerial() == LogSerial)
	{
		return;
	}
	LogSerial = Log.GetSerial();
	Output->ClearChildren();
	for (const FKspConsoleLine& Line : Log.GetLines())
	{
		const TSharedRef<STextBlock> Text = Label(Line.Text, Line.bInput ? FLinearColor(0.55f, 0.75f, 1.0f) : StatusColor(Line.Status));
		Text->SetAutoWrapText(true);
		Output->AddSlot()[Text];
	}
	Output->ScrollToEnd();
}

void SKspDebugWindow::SetStatus(const FString& Text, int32 InStatus)
{
	Status->SetText(FText::FromString(Text));
	Status->SetColorAndOpacity(FSlateColor(StatusColor(InStatus)));
}

void SKspDebugWindow::SetValues(const TArray<FKspDebugValue>& Values, const FString& Note)
{
	FString NewCheats = Note, NewPhysics = Note;
	for (const FKspDebugValue& Value : Values)
	{
		(Value.Group == TEXT("physics") ? NewPhysics : NewCheats) +=
			FString::Printf(TEXT("|%s.%s.%d.%.17g"), *Value.Group, *Value.Name, int32(Value.bSwitch), Value.Value);
	}

	if (NewCheats != CheatKey)
	{
		CheatKey = NewCheats;
		Cheats->ClearChildren();
		if (!Note.IsEmpty())
		{
			Cheats->AddSlot().AutoHeight()[Label(Note, StatusColor(KspConsoleStatus::Unavailable))];
		}
		for (const FKspDebugValue& Value : Values)
		{
			if (Value.Group == TEXT("physics"))
			{
				continue;
			}
			if (Value.bSwitch)
			{
				const bool bOn = Value.Value != 0.0;
				const FName Name(*(Value.Group == TEXT("gravity") ? FString(TEXT("gravity_hack")) : TEXT("cheat_") + Value.Name));
				Cheats->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Button(Name, bOn ? TEXT("[x]") : TEXT("[ ]"), [this, Group = Value.Group, Key = Value.Name, bOn]()
						{
							OnSet.ExecuteIfBound(Group, Key, bOn ? 0.0 : 1.0);
						})
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(6.0f, 0.0f, 0.0f, 0.0f).VAlign(VAlign_Center)
					[
						Label(KspDebugModel::SwitchCaption(Value), bOn ? FLinearColor(0.6f, 1.0f, 0.6f) : FLinearColor::White)
					]
				];
			}
			else
			{
				Cheats->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(Value.Group + TEXT(" ") + Value.Name)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SBox).MinDesiredWidth(90.0f)
						[
							SNew(SEditableTextBox).Font(DebugFont()).Text(FText::FromString(KspDebugModel::FormatNumber(Value.Value)))
							.OnTextCommitted_Lambda([this, Group = Value.Group, Key = Value.Name](const FText& Text, ETextCommit::Type Type)
							{
								double Number = 0.0;
								if (Type == ETextCommit::OnEnter && KspDebugModel::ParseNumber(Text.ToString(), Number))
								{
									OnSet.ExecuteIfBound(Group, Key, Number);
								}
							})
						]
					]
				];
			}
		}
	}

	if (NewPhysics != PhysicsKey)
	{
		PhysicsKey = NewPhysics;
		Physics->ClearChildren();
		if (!Note.IsEmpty())
		{
			Physics->AddSlot().AutoHeight()[Label(Note, StatusColor(KspConsoleStatus::Unavailable))];
		}
		else
		{
			Physics->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f).HAlign(HAlign_Left)
			[
				Button("physics_reset", TEXT("reset all"), [this]() { OnRun.ExecuteIfBound(TEXT("/physics reset")); })
			];
		}
		for (const FKspDebugValue& Value : Values)
		{
			if (Value.Group != TEXT("physics"))
			{
				continue;
			}
			const bool bChanged = Value.Value != Value.Original;
			TSharedPtr<SWidget> Editor;
			if (Value.bSwitch)
			{
				const bool bOn = Value.Value != 0.0;
				Editor = Button(FName(*(TEXT("physics_") + Value.Name)), bOn ? TEXT("[x]") : TEXT("[ ]"), [this, Key = Value.Name, bOn]()
				{
					OnSet.ExecuteIfBound(TEXT("physics"), Key, bOn ? 0.0 : 1.0);
				});
			}
			else
			{
				Editor = SNew(SEditableTextBox).Font(DebugFont()).Text(FText::FromString(KspDebugModel::FormatNumber(Value.Value)))
					.OnTextCommitted_Lambda([this, Key = Value.Name](const FText& Text, ETextCommit::Type Type)
					{
						double Number = 0.0;
						if (Type == ETextCommit::OnEnter && KspDebugModel::ParseNumber(Text.ToString(), Number))
						{
							OnSet.ExecuteIfBound(TEXT("physics"), Key, Number);
						}
					});
			}
			Physics->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					Label(Value.Name, bChanged ? FLinearColor(1.0f, 0.85f, 0.4f) : FLinearColor::White)
				]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).MinDesiredWidth(110.0f)[Editor.ToSharedRef()]]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBox).MinDesiredWidth(110.0f)
					[
						Label(TEXT("was ") + KspDebugModel::FormatNumber(Value.Original), FLinearColor(0.6f, 0.6f, 0.6f))
					]
				]
			];
		}
	}
}

void SKspDebugWindow::Rows(SVerticalBox& Box, const TArray<FKspDebugAction>& Actions, const FString& Id, const FString& Text)
{
	const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
	const TSharedRef<STextBlock> Caption = Label(Text);
	Caption->SetAutoWrapText(true);
	Line->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[Caption];
	for (const FKspDebugAction& Action : Actions)
	{
		Line->AddSlot().AutoWidth().Padding(3.0f, 0.0f, 0.0f, 0.0f)
		[
			Button(FName(*(Id + TEXT("_") + Action.Label)), Action.Label, [this, Command = Action.Command]() { OnRun.ExecuteIfBound(Command); })
		];
	}
	Box.AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Line];
}

void SKspDebugWindow::SetContracts(const TArray<FKspDebugContract>& List, const FString& Note)
{
	FString Key = Note + TEXT("#");
	for (const FKspDebugContract& C : List)
	{
		Key += FString::Printf(TEXT("|%d.%d.%d.%d%d.%s"), C.Index, int32(C.bFinished), C.State, int32(C.bCanDecline), int32(C.bCanCancel), *C.Title);
	}
	if (Key == ContractKey)
	{
		return;
	}
	ContractKey = Key;
	Contracts->ClearChildren();
	if (!Note.IsEmpty())
	{
		Contracts->AddSlot().AutoHeight()[Label(Note, StatusColor(KspConsoleStatus::Unavailable))];
	}
	for (const FKspDebugContract& C : List)
	{
		Rows(*Contracts, KspDebugModel::ContractActions(C), FString::Printf(TEXT("%s_%d"), C.bFinished ? TEXT("finished") : TEXT("contract"), C.Index),
			FString::Printf(TEXT("%d %s %s %s: %s"), C.Index, *KspDebugModel::ContractStateName(C.State), *KspDebugModel::ContractPrestigeName(C.Prestige),
				*C.Type, *C.Title));
	}
}

void SKspDebugWindow::SetKerbals(const TArray<FKspDebugKerbal>& List, const FString& Note)
{
	FString Key = Note + TEXT("#");
	for (const FKspDebugKerbal& K : List)
	{
		Key += FString::Printf(TEXT("|%s.%s.%d.%d.%d.%.3f"), *K.Name, *K.Trait, K.Type, K.Status, K.Level, K.Experience);
	}
	if (Key == KerbalKey)
	{
		return;
	}
	KerbalKey = Key;
	Kerbals->ClearChildren();
	if (!Note.IsEmpty())
	{
		Kerbals->AddSlot().AutoHeight()[Label(Note, StatusColor(KspConsoleStatus::Unavailable))];
	}
	for (int32 I = 0; I < List.Num(); ++I)
	{
		const FKspDebugKerbal& K = List[I];
		Rows(*Kerbals, KspDebugModel::KerbalActions(K), FString::Printf(TEXT("kerbal_%d"), I),
			FString::Printf(TEXT("%s, %s %s, %s, level %d, xp %.1f, courage %.2f, stupidity %.2f%s%s"), *K.Name,
				*KspDebugModel::KerbalTypeName(K.Type), *K.Trait, *KspDebugModel::KerbalStatusName(K.Status), K.Level, K.Experience, K.Courage, K.Stupidity,
				K.bVeteran ? TEXT(", veteran") : TEXT(""), K.bBadass ? TEXT(", badass") : TEXT("")));
	}
}
