#include "KspTrainingList.h"

#include "KspHudAssets.h"
#include "KspRichText.h"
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
	// ScenarioLoadDialog's prefab: the window, the list and the right column, the banner of the game's files and the description's height
	constexpr float WindowWidth = 540.0f;
	constexpr float ListWidth = 212.0f;
	constexpr float RightWidth = 322.0f;
	constexpr float BannerHeight = 120.0f;
	constexpr float BodyHeight = 430.0f;
	constexpr float DescriptionHeight = 243.0f;

	const FLinearColor TitleColor(FColor(255, 209, 0));
	const FLinearColor TextColor(FColor(199, 202, 183));
	const FLinearColor NoteColor(FColor(255, 165, 0));
	const FLinearColor WindowFill(FColor(52, 56, 62, 255));
	const FLinearColor BoxFill(FColor(26, 28, 32, 255));
	const FLinearColor SelectedFill(FColor(80, 90, 60, 255));

	const FSlateBrush* White()
	{
		return FCoreStyle::Get().GetBrush("WhiteBrush");
	}
}

void SKspTrainingList::Construct(const FArguments& Args, const FKspTrainingView& InView, TSharedRef<FKspHudAssets> InAssets)
{
	View = InView;
	OnStart = Args._OnStart;
	OnCancel = Args._OnCancel;
	Banner = Args._Banner;
	Assets = InAssets;
	Rebuild();
}

void SKspTrainingList::Add(FName Name, const TSharedRef<SButton>& Button)
{
	Controls.Add(Name, Button);
}

TSharedPtr<SWidget> SKspTrainingList::Control(FName Name) const
{
	return Controls.FindRef(Name);
}

bool SKspTrainingList::Press(FName Name)
{
	const TSharedPtr<SButton> Button = Controls.FindRef(Name);
	if (!Button || !Button->IsEnabled())
	{
		return false;
	}
	const TSharedRef<SWidget> Keep = AsShared();
	Button->SimulateClick();
	return true;
}

FString SKspTrainingList::GetDescription() const
{
	return Description;
}

void SKspTrainingList::Select(int32 Index)
{
	Selected = Index;
	Rebuild();
}

void SKspTrainingList::Rebuild()
{
	Controls.Reset();
	const FKspTraining* Entry = View.Entries.IsValidIndex(Selected) ? &View.Entries[Selected] : nullptr;
	const FSlateFontInfo Font = Assets->Font(12.0f), Bold = Assets->Font(12.0f, true), Head = Assets->Font(18.0f, true);
	const auto Label = [this](const TCHAR* Name) { return View.Labels.FindRef(FName(Name)); };

	const auto MakeButton = [this, Bold](FName Name, const FString& Caption, bool bEnabled, TFunction<void()> Clicked)
	{
		TSharedPtr<SButton> Button;
		SAssignNew(Button, SButton).IsFocusable(false).HAlign(HAlign_Center).ContentPadding(FMargin(18.0f, 4.0f)).IsEnabled(bEnabled)
			.OnClicked_Lambda([Clicked]
			{
				Clicked();
				return FReply::Handled();
			})
		[
			SNew(STextBlock).Text(FText::FromString(Caption)).Font(Bold)
		];
		Add(Name, Button.ToSharedRef());
		return Button.ToSharedRef();
	};

	const TSharedRef<SScrollBox> List = SNew(SScrollBox);
	for (int32 I = 0; I < View.Entries.Num(); ++I)
	{
		const FKspTraining& E = View.Entries[I];
		TSharedPtr<SButton> Button;
		const TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SKspRichText).Text(E.Title.IsEmpty() ? E.Name : E.Title).Width(ListWidth - 40.0f).Font(Bold).Color(FLinearColor::White)
			];
		if (!E.bSupported)
		{
			Lines->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Label(TEXT("unsupported_short")))).Font(Assets->Font(10.0f)).ColorAndOpacity(NoteColor)];
		}
		SAssignNew(Button, SButton).IsFocusable(false).HAlign(HAlign_Left).ContentPadding(FMargin(8.0f, 8.0f)).IsEnabled(E.bCompatible && !bAsking)
			.ButtonColorAndOpacity(I == Selected ? SelectedFill : FLinearColor::White)
			.OnClicked_Lambda([this, I]
			{
				Select(I);
				return FReply::Handled();
			})
		[
			Lines
		];
		Add(FName(*(TEXT("entry_") + E.Name)), Button.ToSharedRef());
		List->AddSlot().Padding(2.0f)[Button.ToSharedRef()];
	}

	BannerBrush = FSlateBrush();
	if (Entry)
	{
		if (const FSlateBrush* Picture = Banner.IsBound() ? Banner.Execute(Entry->Banner) : nullptr)
		{
			BannerBrush = *Picture;
		}
	}
	Description = Entry ? Entry->Description : Label(TEXT("select_text"));
	const TSharedRef<SVerticalBox> Right = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BoxFill).Padding(0.0f)
			[
				SNew(SBox).WidthOverride(RightWidth).HeightOverride(BannerHeight)
				[
					SNew(SImage).Image(&BannerBrush).Visibility(BannerBrush.GetResourceObject() ? EVisibility::Visible : EVisibility::Hidden)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 6.0f)
		[
			SNew(SKspRichText).Text(Entry ? Entry->Title : Label(TEXT("select_title"))).Width(RightWidth - 8.0f).Font(Assets->Font(16.0f, true)).Color(TitleColor)
		];
	const TSharedRef<SVerticalBox> Text = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(SKspRichText).Text(Description).Width(RightWidth - 30.0f).Font(Font).BoldFont(Bold).Color(TextColor)];
	if (Entry && !Entry->bSupported)
	{
		const FString Note = Label(TEXT("unsupported"));
		Description += TEXT("\n\n") + Note;
		Text->AddSlot().AutoHeight().Padding(0.0f, 10.0f)[SNew(SKspRichText).Text(Note).Width(RightWidth - 30.0f).Font(Bold).Color(NoteColor)];
	}
	if (Entry && !Entry->LinkCaption.IsEmpty() && !Entry->LinkUrl.IsEmpty())
	{
		Text->AddSlot().AutoHeight().Padding(0.0f, 6.0f)
		[
			SNew(SKspRichText).Text(Entry->LinkCaption + TEXT(": ") + Entry->LinkUrl).Width(RightWidth - 30.0f).Font(Font).Color(TitleColor)
		];
	}
	Right->AddSlot().AutoHeight()
	[
		SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BoxFill).Padding(6.0f)
		[
			SNew(SBox).WidthOverride(RightWidth - 12.0f).HeightOverride(DescriptionHeight)
			[
				SNew(SScrollBox) + SScrollBox::Slot()[Text]
			]
		]
	];

	const bool bResumes = Entry && Entry->bResumable && View.bScenarios;
	const TSharedRef<SHorizontalBox> Footer = SNew(SHorizontalBox);
	if (View.bScenarios)
	{
		Footer->AddSlot().AutoWidth()[MakeButton(TEXT("restart"), Label(TEXT("restart")), bResumes && !bAsking, [this]
		{
			bAsking = true;
			Rebuild();
		})];
	}
	Footer->AddSlot().FillWidth(1.0f)[SNew(SBox)];
	Footer->AddSlot().AutoWidth().Padding(4.0f, 0.0f)[MakeButton(TEXT("cancel"), Label(TEXT("cancel")), !bAsking, [this] { OnCancel.ExecuteIfBound(); })];
	Footer->AddSlot().AutoWidth()[MakeButton(TEXT("load"), Label(bResumes ? TEXT("resume") : TEXT("start")), Entry && Entry->bCompatible && !bAsking, [this]
	{
		if (View.Entries.IsValidIndex(Selected))
		{
			// a training always starts from the beginning (ScenarioLoadDialog.cs: selecting one deletes its resume folder)
			const FString Name = View.Entries[Selected].Name;
			OnStart.ExecuteIfBound(Name, !View.bScenarios);
		}
	})];

	const TSharedRef<SVerticalBox> Window = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(4.0f)[SNew(STextBlock).Text(FText::FromString(View.Header)).Font(Head).ColorAndOpacity(TitleColor)]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(BodyHeight)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(ListWidth)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BoxFill).Padding(2.0f)[List]]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f, 0.0f, 0.0f)[Right]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)[Footer];

	const TSharedRef<SOverlay> Layers = SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(WindowFill).Padding(2.0f)[SNew(SBox).WidthOverride(WindowWidth)[Window]]
		];
	if (bAsking)
	{
		Layers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(FColor(20, 22, 26, 255))).Padding(14.0f)
			[
				SNew(SBox).WidthOverride(320.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(STextBlock).Text(FText::FromString(Label(TEXT("restart_title")))).Font(Assets->Font(16.0f, true)).ColorAndOpacity(TitleColor)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)[SNew(SKspRichText).Text(Label(TEXT("restart_text"))).Width(320.0f).Font(Font).Color(TextColor)]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(6.0f)[MakeButton(TEXT("restart_yes"), Label(TEXT("yes")), true, [this]
						{
							const FString Name = View.Entries[Selected].Name;
							OnStart.ExecuteIfBound(Name, true);
						})]
						+ SHorizontalBox::Slot().AutoWidth().Padding(6.0f)[MakeButton(TEXT("restart_no"), Label(TEXT("no")), true, [this]
						{
							// DismissRestartGame: nothing stays selected
							bAsking = false;
							Selected = INDEX_NONE;
							Rebuild();
						})]
					]
				]
			]
		];
	}
	ChildSlot
	[
		SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)).HAlign(HAlign_Fill).VAlign(VAlign_Fill)[Layers]
	];
}
