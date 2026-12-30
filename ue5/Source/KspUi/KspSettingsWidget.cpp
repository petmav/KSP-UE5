#include "KspSettingsWidget.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "Styling/CoreStyle.h"
#include "KspStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FLinearColor Grey(0.45f, 0.45f, 0.45f);
	const FLinearColor Heading(0.55f, 0.75f, 0.25f);
	const FLinearColor Lit(0.35f, 0.55f, 0.12f);
	const FLinearColor Warning(1.0f, 0.1f, 0.05f);

	FString Key(const FKspSettingsRow& Row)
	{
		return Row.Setting.IsEmpty() ? FString::FromInt(Row.Index) : Row.Setting;
	}

	bool IsToggle(int32 Kind)
	{
		return Kind >= KspRow::Toggle && Kind <= KspRow::TrackIRToggle;
	}

	bool IsSlider(int32 Kind)
	{
		return Kind == KspRow::FloatSlider || Kind == KspRow::IntSlider || Kind == KspRow::ChoiceSlider || Kind == KspRow::AxisScale;
	}

	const FSlateBrush* White()
	{
		return FCoreStyle::Get().GetBrush("WhiteBrush");
	}
}

void SKspSettings::Construct(const FArguments& InArgs, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnAction = InArgs._OnAction;
}

void SKspSettings::Update(const FKspSettingsView& InView)
{
	const FString Next = Structure(InView);
	View = InView;
	if (Next != Built)
	{
		Built = Next;
		Rebuild();
	}
	Refresh();
}

FString SKspSettings::Structure(const FKspSettingsView& In) const
{
	FString Out = FString::Printf(TEXT("%d|%d|%d|%d%d%d|%d|%d|%s%s|"), In.bMini, In.Page, In.Rows.Num(), In.Binding.bActive, In.Binding.bModes, In.Binding.Mode,
		In.Popup, In.bResetAsked, *In.Binding.Current, *In.PopupText);
	for (const FKspSettingsRow& Row : In.Rows)
	{
		// a toggle's state, a button's text and a greyed row are part of what is built; slider positions and value texts are not
		Out += FString::Printf(TEXT("%d.%d.%d.%d%d%d"), Row.Kind, Row.bEnabled, IsToggle(Row.Kind) ? int32(Row.Value) : 0, Row.bHighlighted, Row.bInverted[0],
			Row.bInverted[1]);
		if (Row.Kind == KspRow::KeyBinding || Row.Kind == KspRow::AxisBinding)
		{
			Out += Row.ValueText + TEXT("/") + Row.SecondText;
		}
		Out += TEXT(";");
	}
	return Out;
}

const FKspSettingsRow* SKspSettings::FindRow(int32 Index) const
{
	return View.Rows.FindByPredicate([Index](const FKspSettingsRow& R) { return R.Index == Index; });
}

TSharedRef<STextBlock> SKspSettings::Text(const FString& Name, const FString& Value, float Size, bool bBold, const FLinearColor& Colour, float Wrap)
{
	const TSharedRef<STextBlock> Block = SNew(STextBlock).Text(FText::FromString(KspPlainText(Value))).Font(Assets->Font(Size, bBold)).ColorAndOpacity(Colour)
		.WrapTextAt(Wrap);
	if (!Name.IsEmpty())
	{
		Texts.Add(FName(*Name), Block);
	}
	return Block;
}

TSharedRef<SWidget> SKspSettings::Button(const FString& Name, const FString& Label, const FKspSettingsAction& Action, bool bEnabled, bool bLit, float Size)
{
	const TSharedRef<SButton> Widget = SNew(SButton).ButtonStyle(&KspStyle::Button()).IsFocusable(false).HAlign(HAlign_Center).VAlign(VAlign_Center).IsEnabled(bEnabled)
		.ContentPadding(FMargin(0.0f, 1.0f))
		.ButtonColorAndOpacity(bLit ? Lit : FLinearColor::White)
		.OnClicked_Lambda([this, Action]()
		{
			// the action may rebuild this widget's content
			const TSharedRef<SWidget> Self = AsShared();
			OnAction.ExecuteIfBound(Action);
			return FReply::Handled();
		})
		[
			Text(TEXT("label_") + Name, Label, Size)
		];
	Controls.Add(FName(*Name), Widget);
	return Widget;
}

TSharedRef<SWidget> SKspSettings::Slider(const FString& Name, const FKspSettingsAction& Action, double Value, double Min, double Max, double Step, bool bEnabled)
{
	TSharedPtr<SSlider> Widget;
	const float Range = float(Max - Min);
	const TSharedRef<SBox> Box = SNew(SBox).WidthOverride(130.0f).HeightOverride(16.0f)
	[
		SAssignNew(Widget, SSlider).Style(&KspStyle::Slider()).IsFocusable(false).IsEnabled(bEnabled).MinValue(float(Min)).MaxValue(float(Max))
			.StepSize(Step > 0.0 && Range > 0.0f ? float(Step) : 0.01f).MouseUsesStep(Step > 0.0).Value(float(Value))
			.OnValueChanged_Lambda([this, Action](float To)
			{
				FKspSettingsAction Moved = Action;
				Moved.Value = To;
				OnAction.ExecuteIfBound(Moved);
			})
	];
	Controls.Add(FName(*Name), Widget);
	Sliders.Add({ Widget, FName(*Name), Action.Row, Action.Variant,
		Action.Verb == FName("sens") ? 1 : Action.Verb == FName("dead") ? 2 : 0 });
	return Box;
}

TSharedRef<SWidget> SKspSettings::BuildRow(const FKspSettingsRow& Row)
{
	const FString Id = Key(Row);
	const auto Act = [&Row](const TCHAR* Verb, int32 Variant = 0, double Value = 0.0) { return FKspSettingsAction{ FName(Verb), Row.Index, Variant, Value }; };
	const FLinearColor Colour = Row.bEnabled ? FLinearColor::White : Grey;
	// the label column: half of a settings column
	const float Wrap = View.bMini ? 200.0f : 190.0f;

	if (Row.Kind == KspRow::Label || Row.Kind == KspRow::LayoutOs)
	{
		FLinearColor Own = Colour;
		if (Row.Color.StartsWith(TEXT("#")))
		{
			Own = FLinearColor(FColor::FromHex(Row.Color));
		}
		const FString Shown = Row.ValueText.IsEmpty() || Row.ValueText == Row.Title ? Row.Title : Row.Title + TEXT(" ") + Row.ValueText;
		return Text(TEXT("title_") + Id, Shown, Row.FontSize > 0 ? float(Row.FontSize) * 0.75f : 11.0f, false, Own, View.bMini ? 420.0f : 380.0f);
	}
	if (Row.Kind == KspRow::GroupTitle)
	{
		return Text(TEXT("title_") + Id, Row.Title, 12.0f, true, Heading);
	}
	if (IsToggle(Row.Kind))
	{
		const TSharedRef<SWidget> Box = Button(TEXT("toggle_") + Id, Row.Value != 0.0 ? TEXT("[x]") : TEXT("[  ]"), Act(TEXT("toggle"), 0, Row.Value != 0.0 ? 0.0 : 1.0),
			Row.bEnabled, Row.Value != 0.0);
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(46.0f)[Box]]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(6.0f, 0.0f)
			[Text(TEXT("title_") + Id, Row.Title, 11.0f, false, Colour, View.bMini ? 380.0f : 330.0f)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(TEXT("value_") + Id, Row.ValueText == Row.Title ? FString() : Row.ValueText, 10.0f, false, Grey)];
	}
	if (Row.Kind == KspRow::Button || Row.Kind == KspRow::LayoutApply)
	{
		return Button(TEXT("press_") + Id, Row.Title, Act(TEXT("press"), 0, 1.0), Row.bEnabled);
	}
	if (Row.Kind == KspRow::KeyBinding)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(TEXT("title_") + Id, Row.Title, 11.0f, false, Colour, Wrap)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[SNew(SBox).WidthOverride(92.0f)[Button(TEXT("key_") + Id + TEXT("_0"), Row.ValueText, Act(TEXT("bind"), 0), Row.bEnabled, false, 10.0f)]]
			+ SHorizontalBox::Slot().AutoWidth()
			[SNew(SBox).WidthOverride(92.0f)[Button(TEXT("key_") + Id + TEXT("_1"), Row.SecondText, Act(TEXT("bind"), 1), Row.bEnabled, false, 10.0f)]];
	}
	if (Row.Kind == KspRow::AxisBinding)
	{
		const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(TEXT("title_") + Id, Row.Title, 11.0f, true, Colour)];
		for (int32 V = 0; V < 2; ++V)
		{
			const FString Suffix = FString::Printf(TEXT("_%d"), V);
			const TSharedRef<SHorizontalBox> Top = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(70.0f)[Text(FString(), View.Label(V == 0 ? TEXT("primary") : TEXT("secondary")), 10.0f, false, Grey)]]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[Button(TEXT("axis_") + Id + Suffix, V == 0 ? Row.ValueText : Row.SecondText, Act(TEXT("bind"), V), Row.bEnabled, false, 10.0f)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
				[Button(TEXT("invert_") + Id + Suffix, View.Label(TEXT("invert")), Act(TEXT("invert"), V, Row.bInverted[V] ? 0.0 : 1.0), Row.bEnabled, Row.bInverted[V],
					10.0f)];
			const auto Line = [this, &Row, &Id, &Suffix, V, &Act](const TCHAR* Verb, const TCHAR* Label, double Position, const FString& Shown) -> TSharedRef<SWidget>
			{
				return SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(110.0f)[Text(FString(), View.Label(Label), 10.0f, false, Grey)]]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[Slider(FString(Verb) + TEXT("_") + Id + Suffix, Act(Verb, V), Position, 0.0, 1.0, 0.0, Row.bEnabled)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f)
					[Text(FString(Verb) + TEXT("text_") + Id + Suffix, Shown, 10.0f)];
			};
			Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)[Top];
			Box->AddSlot().AutoHeight()[Line(TEXT("sens"), TEXT("sensitivity"), Row.Sensitivity[V], Row.SensitivityText[V])];
			Box->AddSlot().AutoHeight()[Line(TEXT("dead"), TEXT("deadzone"), Row.Deadzone[V], Row.DeadzoneText[V])];
		}
		return Box;
	}

	// sliders and "<" ">" choices: the title, then the control with its value text
	const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text(TEXT("title_") + Id, Row.Title, 11.0f, false, Colour, Wrap)];
	const FLinearColor ValueColour = Row.bHighlighted ? Warning : Colour;
	if (IsSlider(Row.Kind))
	{
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center)[Slider(TEXT("slider_") + Id, Act(TEXT("set")), Row.Value, Row.Min, Row.Max, Row.Step, Row.bEnabled)];
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[SNew(SBox).WidthOverride(78.0f)[Text(TEXT("value_") + Id, Row.ValueText, 10.0f, false, ValueColour)]];
	}
	else
	{
		Line->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(40.0f)[Button(TEXT("prev_") + Id, TEXT("<"), Act(TEXT("press"), 0, -1.0), Row.bEnabled)]];
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)
			[SNew(SBox).WidthOverride(110.0f).HAlign(HAlign_Center)[Text(TEXT("value_") + Id, Row.ValueText, 10.0f, false, ValueColour)]];
		Line->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(40.0f)[Button(TEXT("next_") + Id, TEXT(">"), Act(TEXT("press"), 0, 1.0), Row.bEnabled)]];
	}
	return Line;
}

TSharedRef<SWidget> SKspSettings::BuildBody()
{
	int32 Columns = 1;
	for (const FKspSettingsSection& Section : View.Sections)
	{
		Columns = FMath::Max(Columns, Section.Column + 1);
	}
	const TSharedRef<SHorizontalBox> Body = SNew(SHorizontalBox);
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
		for (int32 S = 0; S < View.Sections.Num(); ++S)
		{
			if (View.Sections[S].Column != Column)
			{
				continue;
			}
			Stack->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 3.0f)[Text(FString::Printf(TEXT("section_%d"), S), View.Sections[S].Title, 13.0f, true, Heading)];
			for (const FKspSettingsRow& Row : View.Rows)
			{
				if (Row.Section == S)
				{
					Stack->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[BuildRow(Row)];
				}
			}
		}
		Body->AddSlot().FillWidth(1.0f).Padding(8.0f, 0.0f)[Stack];
	}
	return Body;
}

TSharedRef<SWidget> SKspSettings::BuildOverlay()
{
	const TSharedRef<SVerticalBox> Panel = SNew(SVerticalBox);
	const auto Line = [this, &Panel](const FString& Name, const FString& Value, float Size, bool bBold)
	{
		Panel->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(4.0f)[Text(Name, Value, Size, bBold, FLinearColor::White, 440.0f)];
	};
	const TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	const auto Add = [this, &Buttons](const TCHAR* Name, const FString& Label, const TCHAR* Verb, double Value)
	{
		Buttons->AddSlot().AutoWidth().Padding(4.0f)
			[SNew(SBox).MinDesiredWidth(120.0f).HeightOverride(28.0f)[Button(Name, Label, { FName(Verb), INDEX_NONE, 0, Value })]];
	};
	if (View.Binding.bActive)
	{
		Line(TEXT("bind_title"), View.Binding.Title, 16.0f, true);
		Line(TEXT("bind_description"), View.Binding.Description, 11.0f, false);
		Line(TEXT("bind_current"), View.Binding.Current, 12.0f, false);
		if (View.Binding.bModes)
		{
			const TSharedRef<SHorizontalBox> Modes = SNew(SHorizontalBox);
			const TCHAR* const Names[] = { TEXT("staging"), TEXT("docktranslate"), TEXT("dockrotate") };
			for (int32 I = 0; I < 3; ++I)
			{
				const int32 Bit = 1 << I;
				Modes->AddSlot().AutoWidth().Padding(3.0f)
					[Button(FString::Printf(TEXT("bind_mode_%d"), Bit), View.Label(Names[I]), { FName("bind_mode"), INDEX_NONE, Bit, 0.0 }, true,
						(View.Binding.Mode & Bit) != 0)];
			}
			Panel->AddSlot().AutoHeight().HAlign(HAlign_Center)[Modes];
		}
		Add(TEXT("bind_clear"), View.Label(TEXT("clear")), TEXT("bind_clear"), 0.0);
		Add(TEXT("bind_accept"), View.Label(TEXT("bind_accept")), TEXT("bind_accept"), 0.0);
		Add(TEXT("bind_cancel"), View.Label(TEXT("bind_cancel")), TEXT("bind_cancel"), 0.0);
	}
	else if (View.Popup != 0)
	{
		Line(TEXT("popup_text"), View.PopupText, 12.0f, false);
		Add(TEXT("popup_yes"), View.Label(TEXT("yes")), TEXT("popup"), 1.0);
		Add(TEXT("popup_no"), View.Label(TEXT("no")), TEXT("popup"), 0.0);
	}
	else if (View.bResetAsked)
	{
		Line(TEXT("reset_title"), View.Label(TEXT("reset_title")), 16.0f, true);
		Line(TEXT("reset_text"), View.Label(TEXT("reset_text")), 12.0f, false);
		Add(TEXT("reset_yes"), View.Label(TEXT("reset_yes")), TEXT("reset_answer"), 1.0);
		Add(TEXT("reset_no"), View.Label(TEXT("reset_no")), TEXT("reset_answer"), 0.0);
	}
	else
	{
		return SNullWidget::NullWidget;
	}
	Panel->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(4.0f, 10.0f, 4.0f, 4.0f)[Buttons];
	// the box behind takes the clicks that would reach the screen
	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.7f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		[
			SNew(SBorder).BorderImage(KspStyle::Window()).Padding(14.0f)
			[
				SNew(SBox).WidthOverride(460.0f)[Panel]
			]
		];
}

void SKspSettings::Rebuild()
{
	const float Offset = Scroll ? Scroll->GetScrollOffset() : 0.0f;
	const bool bSamePage = Controls.Contains(FName(*FString::Printf(TEXT("shown_%d"), View.Page)));
	Controls.Reset();
	Texts.Reset();
	Sliders.Reset();
	Controls.Add(FName(*FString::Printf(TEXT("shown_%d"), View.Page)), nullptr);

	const TSharedRef<SVerticalBox> Screen = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(4.0f)[Text(TEXT("title"), View.Label(TEXT("title")), 18.0f, true)];
	if (!View.bMini && View.Pages.IsValidIndex(View.Page))
	{
		const TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
		const TSharedRef<SHorizontalBox> Subs = SNew(SHorizontalBox);
		int32 Last = INDEX_NONE;
		for (int32 I = 0; I < View.Pages.Num(); ++I)
		{
			const FKspSettingsPage& Page = View.Pages[I];
			const bool bTabShown = Page.Tab == View.Pages[View.Page].Tab;
			if (Page.Tab != Last)
			{
				Last = Page.Tab;
				Tabs->AddSlot().AutoWidth().Padding(2.0f)
				[SNew(SBox).MinDesiredWidth(130.0f).HeightOverride(28.0f)
					[Button(FString::Printf(TEXT("tab_%d"), Page.Tab), Page.TabTitle, { FName("page"), I, 0, 0.0 }, true, bTabShown, 12.0f)]];
			}
			if (bTabShown && Page.SubTab >= 0)
			{
				Subs->AddSlot().AutoWidth().Padding(2.0f)
				[SNew(SBox).MinDesiredWidth(110.0f).HeightOverride(24.0f)
					[Button(FString::Printf(TEXT("page_%d"), I), Page.SubTabTitle, { FName("page"), I, 0, 0.0 }, true, I == View.Page)]];
			}
		}
		Screen->AddSlot().AutoHeight().HAlign(HAlign_Center)[Tabs];
		Screen->AddSlot().AutoHeight().HAlign(HAlign_Center)[Subs];
	}
	Screen->AddSlot().FillHeight(1.0f).Padding(4.0f)
	[
		SNew(SBorder).BorderImage(KspStyle::Box()).Padding(6.0f)
		[
			SAssignNew(Scroll, SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[BuildBody()]
		]
	];
	const TSharedRef<SHorizontalBox> Bar = SNew(SHorizontalBox);
	const auto Add = [this, &Bar](const TCHAR* Name, const FString& Label)
	{
		Bar->AddSlot().AutoWidth().Padding(3.0f)
			[SNew(SBox).MinDesiredWidth(View.bMini ? 90.0f : 130.0f).HeightOverride(30.0f)[Button(Name, Label, { FName(Name), INDEX_NONE, 0, 0.0 }, true, false, 13.0f)]];
	};
	if (!View.bMini)
	{
		Add(TEXT("reset"), View.Label(TEXT("reset")));
		Bar->AddSlot().FillWidth(1.0f)[SNew(SBox)];
		Add(TEXT("revert"), View.Label(TEXT("revert")));
		Add(TEXT("cancel"), View.Label(TEXT("cancel")));
		Add(TEXT("apply"), View.Label(TEXT("apply")));
		Add(TEXT("accept"), View.Label(TEXT("accept")));
	}
	else
	{
		Bar->AddSlot().FillWidth(1.0f)[SNew(SBox)];
		Add(TEXT("apply"), View.Label(TEXT("apply")));
		Add(TEXT("accept"), View.Label(TEXT("accept")));
		Add(TEXT("cancel"), View.Label(TEXT("close")));
	}
	Screen->AddSlot().AutoHeight().Padding(4.0f)[Bar];

	TSharedRef<SWidget> Root = SNullWidget::NullWidget;
	if (View.bMini)
	{
		// MiniSettings: a window 450 units wide over the flight (MiniSettings.cs:76)
		Root = SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBorder).BorderImage(KspStyle::Window()).Padding(10.0f)
			[
				SNew(SBox).WidthOverride(480.0f).HeightOverride(620.0f)[Screen]
			]
		];
	}
	else
	{
		Root = SNew(SBorder).BorderImage(White()).BorderBackgroundColor(KspStyle::Backdrop()).HAlign(HAlign_Center).VAlign(VAlign_Fill).Padding(16.0f)
		[
			// with the game's skin the screen stands in a window of it: over the main menu scene the rows must not show the scene through
			SNew(SBox).WidthOverride(1200.0f)
			[
				KspStyle::HasSkin() ? TSharedRef<SWidget>(SNew(SBorder).BorderImage(KspStyle::Window()).Padding(6.0f)[Screen]) : TSharedRef<SWidget>(Screen)
			]
		];
	}
	ChildSlot
	[
		SNew(SOverlay) + SOverlay::Slot()[Root] + SOverlay::Slot()[BuildOverlay()]
	];
	if (bSamePage && Scroll)
	{
		Scroll->SetScrollOffset(Offset);
	}
}

void SKspSettings::Refresh()
{
	const auto Set = [this](const FString& Name, const FString& Value)
	{
		if (const TSharedPtr<STextBlock>* Block = Texts.Find(FName(*Name)))
		{
			(*Block)->SetText(FText::FromString(KspPlainText(Value)));
		}
	};
	for (const FKspSettingsRow& Row : View.Rows)
	{
		const FString Id = Key(Row);
		if (IsSlider(Row.Kind) || Row.Kind == KspRow::ChoiceButtons || Row.Kind == KspRow::LayoutSelect)
		{
			Set(TEXT("value_") + Id, Row.ValueText);
			Set(TEXT("title_") + Id, Row.Title);
		}
		if (Row.Kind == KspRow::AxisBinding)
		{
			for (int32 V = 0; V < 2; ++V)
			{
				Set(FString::Printf(TEXT("senstext_%s_%d"), *Id, V), Row.SensitivityText[V]);
				Set(FString::Printf(TEXT("deadtext_%s_%d"), *Id, V), Row.DeadzoneText[V]);
			}
		}
	}
	for (const FSliderValue& Value : Sliders)
	{
		const FKspSettingsRow* Row = FindRow(Value.Row);
		if (Row && !Value.Widget->HasMouseCapture())
		{
			Value.Widget->SetValue(Value.Which == 1 ? Row->Sensitivity[Value.Variant] : Value.Which == 2 ? Row->Deadzone[Value.Variant] : float(Row->Value));
		}
	}
}

TSharedPtr<SWidget> SKspSettings::Control(FName Name) const
{
	return Controls.FindRef(Name);
}

bool SKspSettings::Press(const FString& Name)
{
	const TSharedPtr<SWidget> Widget = Control(FName(*Name));
	if (!Widget || Widget->GetType() != FName("SButton") || !Widget->IsEnabled())
	{
		return false;
	}
	const TSharedRef<SWidget> Self = AsShared();
	StaticCastSharedPtr<SButton>(Widget)->SimulateClick();
	return true;
}

FString SKspSettings::Shown(const FString& Name) const
{
	const TSharedPtr<STextBlock> Block = Texts.FindRef(FName(*Name));
	return Block ? Block->GetText().ToString() : FString();
}
