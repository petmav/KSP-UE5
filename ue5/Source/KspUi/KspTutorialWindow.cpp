#include "KspTutorialWindow.h"

#include "KspHudAssets.h"
#include "KspRichText.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// the skin's text colours, display values
	const FLinearColor TitleColor(FColor(255, 209, 0));
	const FLinearColor LabelColor(FColor(199, 202, 183));
	const FLinearColor NameColor(FColor(194, 255, 0));    // customStyles[1] "Bold Label"
	const FLinearColor BoxColor(FColor(204, 204, 204));
	const FLinearColor ButtonColor(FColor(242, 198, 0));
	const FLinearColor WindowFill(FColor(52, 56, 62, 245));
	const FLinearColor BoxFill(FColor(26, 28, 32, 255));
	constexpr float Padding = 8.0f;
	/** instructorPortraitSize (TutorialScenario.cs:192) and the picture inside it. */
	constexpr float PortraitBox = 128.0f;
	constexpr float PortraitPicture = 124.0f;

	const FSlateBrush* White()
	{
		return FCoreStyle::Get().GetBrush("WhiteBrush");
	}

	/** A scene capture's colour, without its alpha: a capture leaves 0 there, and the picture would not be seen. */
	class SOpaquePicture : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOpaquePicture) {}
			SLATE_ATTRIBUTE(const FSlateBrush*, Image)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args) { Image = Args._Image; }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(PortraitPicture); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements, int32 Layer,
			const FWidgetStyle&, bool) const override
		{
			if (const FSlateBrush* Brush = Image.Get(nullptr))
			{
				FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(), Brush,
					ESlateDrawEffect::NoBlending | ESlateDrawEffect::IgnoreTextureAlpha);
			}
			return Layer;
		}

	private:
		TAttribute<const FSlateBrush*> Image;
	};
}

void SKspTutorialWindow::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnPress = Args._OnPress;
	Picture = Args._Picture;
	Portrait = Args._Portrait;
	ChildSlot
	[
		SAssignNew(Canvas, SConstraintCanvas)
	];
	SetVisibility(EVisibility::SelfHitTestInvisible);
	Canvas->SetVisibility(EVisibility::SelfHitTestInvisible);
	Canvas->AddSlot()
		.Anchors(FAnchors(0.0f, 0.0f))
		.Alignment(FVector2D::ZeroVector)
		.AutoSize(true)
		.Offset(TAttribute<FMargin>::CreateLambda([this]
		{
			const FVector2D At = Corner(Area);
			return FMargin(float(At.X), float(At.Y), 0.0f, 0.0f);
		}))
	[
		SAssignNew(Frame, SBorder).BorderImage(White()).BorderBackgroundColor(WindowFill).Padding(0.0f)
		[
			SAssignNew(Body, SVerticalBox)
		]
	];
}

void SKspTutorialWindow::Tick(const FGeometry& Geometry, double, float)
{
	if (Geometry.GetLocalSize().X > 0.0)
	{
		Area = Geometry.GetLocalSize();
	}
}

FVector2D SKspTutorialWindow::Corner(const FVector2D& In) const
{
	// PopupDialog with the anchor (0, 1) and that pivot (PopupDialog.cs:169): the rect's x, y are fractions of the screen, from the bottom left
	// a tall page starts higher, so that its buttons are on the screen (the game's canvas is taller than a small window here)
	const double Height = Frame ? Frame->GetDesiredSize().Y : 0.0;
	double Left = Shown.X * In.X;
	const double Keep = RightKeep ? RightKeep(float(In.Y)) : 0.0;
	if (Keep > 0.0 && Frame)
	{
		Left = FMath::Min(Left, FMath::Max(0.0, In.X - Keep - Frame->GetDesiredSize().X));
	}
	return FVector2D(Left, FMath::Min((1.0 - Shown.Y) * In.Y, FMath::Max(0.0, In.Y - Height))) + Drag;
}

FString SKspTutorialWindow::Key(const FKspTutorialWindow& Window)
{
	FString Out = FString::Printf(TEXT("%u %s %f"), Window.Serial, *Window.Title, Window.Width);
	for (const FKspTutorialItem& Item : Window.Items)
	{
		Out += FString::Printf(TEXT("|%d %s %f %f"), int32(Item.Kind), *Item.Image, Item.Size.X, Item.Size.Y);
	}
	return Out;
}

void SKspTutorialWindow::Update(const FKspTutorialWindow& Window, const FString& CharacterName)
{
	Shown = Window;
	const FString NewKey = Key(Window) + CharacterName;
	if (NewKey != BuiltKey)
	{
		BuiltKey = NewKey;
		Rebuild(CharacterName);
		return;
	}
	for (int32 I = 0; I < Shown.Items.Num(); ++I)
	{
		if (const TSharedPtr<SKspRichText> Text = Texts.FindRef(I))
		{
			Text->SetText(Shown.Items[I].Text);
		}
		if (const TSharedPtr<SButton> Button = Buttons.FindRef(I))
		{
			Button->SetEnabled(Shown.Items[I].bEnabled);
		}
	}
}

void SKspTutorialWindow::Rebuild(const FString& CharacterName)
{
	Body->ClearChildren();
	ItemWidgets.Reset();
	ItemWidgets.SetNum(Shown.Items.Num());
	Texts.Reset();
	Buttons.Reset();
	ImageBrushes.Reset();
	const float Width = FMath::Max(Shown.Width, 200.0f);
	const float Inner = Width - 2.0f * Padding;
	const FSlateFontInfo Font = Assets->Font(12.0f), Bold = Assets->Font(12.0f, true);

	// the title bar moves the window
	Body->AddSlot().AutoHeight()
	[
		SAssignNew(Title, SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(FColor(34, 36, 40))).Padding(FMargin(Padding, 5.0f))
			.Cursor(EMouseCursor::CardinalCross)
			.OnMouseButtonDown_Lambda([this](const FGeometry&, const FPointerEvent& Event)
			{
				if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
				{
					return FReply::Unhandled();
				}
				bDragging = true;
				DragStart = Event.GetScreenSpacePosition();
				DragAtStart = Drag;
				return FReply::Handled().CaptureMouse(Title.ToSharedRef());
			})
			.OnMouseMove_Lambda([this](const FGeometry& Geometry, const FPointerEvent& Event)
			{
				if (!bDragging)
				{
					return FReply::Unhandled();
				}
				Drag = DragAtStart + (Event.GetScreenSpacePosition() - DragStart) / FMath::Max(Geometry.Scale, 0.01f);
				return FReply::Handled();
			})
			.OnMouseButtonUp_Lambda([this](const FGeometry&, const FPointerEvent& Event)
			{
				if (!bDragging || Event.GetEffectingButton() != EKeys::LeftMouseButton)
				{
					return FReply::Unhandled();
				}
				bDragging = false;
				return FReply::Handled().ReleaseMouseCapture();
			})
		[
			SNew(SBox).WidthOverride(Inner).HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(Shown.Title)).Font(Assets->Font(16.0f, true)).ColorAndOpacity(TitleColor)
			]
		]
	];

	// instructorSetup (TutorialScenario.cs:244): the portrait box and the name
	Body->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(Padding, Padding, Padding, 2.0f)
	[
		SNew(SBox).WidthOverride(PortraitBox).HeightOverride(PortraitBox)
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BoxFill).Padding((PortraitBox - PortraitPicture) * 0.5f)
			[
				SNew(SOpaquePicture).Image(Portrait)
			]
		]
	];
	Body->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(Padding, 0.0f, Padding, 4.0f)
	[
		SNew(STextBlock).Text(FText::FromString(CharacterName)).Font(Bold).ColorAndOpacity(NameColor)
	];

	TArray<TSharedPtr<SHorizontalBox>> Rows;
	int32 InRow = 0;
	for (int32 I = 0; I < Shown.Items.Num(); ++I)
	{
		const FKspTutorialItem& Item = Shown.Items[I];
		TSharedPtr<SWidget> Made;
		const float TextWidth = Rows.IsEmpty() ? Inner : Inner * 0.75f;
		switch (Item.Kind)
		{
		case EKspTutorialItem::RowBegin:
		{
			const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
			Made = Row;
			break;
		}
		case EKspTutorialItem::RowEnd:
			if (!Rows.IsEmpty())
			{
				Rows.Pop();
			}
			continue;
		case EKspTutorialItem::Label:
		{
			TSharedRef<SKspRichText> Text = SNew(SKspRichText).Text(Item.Text).Width(TextWidth).Font(Font).BoldFont(Bold).Color(LabelColor);
			Texts.Add(I, Text);
			Made = Text;
			break;
		}
		case EKspTutorialItem::Box:
		{
			TSharedRef<SKspRichText> Text = SNew(SKspRichText).Text(Item.Text).Width(TextWidth - 2.0f * Padding).Font(Font).BoldFont(Bold).Color(BoxColor);
			Texts.Add(I, Text);
			Made = SNew(SBorder).BorderImage(White()).BorderBackgroundColor(BoxFill).Padding(FMargin(Padding, 4.0f)).HAlign(HAlign_Center)[Text];
			break;
		}
		case EKspTutorialItem::Image:
		{
			const FSlateBrush* Source = Picture.IsBound() ? Picture.Execute(Item.Image) : nullptr;
			TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>(Source ? *Source : *FCoreStyle::Get().GetBrush("WhiteBrush"));
			Brush->ImageSize = FVector2f(Item.Size.X, Item.Size.Y);
			Brush->TintColor = FSlateColor(Source ? Item.Tint : FLinearColor(1.0f, 1.0f, 1.0f, 0.08f));
			// uv from the bottom left, as Unity's RawImage takes it
			Brush->SetUVRegion(FBox2f(FVector2f(Item.Uv.Min.X, 1.0f - Item.Uv.Max.Y), FVector2f(Item.Uv.Max.X, 1.0f - Item.Uv.Min.Y)));
			ImageBrushes.Add(Brush);
			Made = SNew(SBox).WidthOverride(Item.Size.X).HeightOverride(Item.Size.Y).HAlign(HAlign_Fill).VAlign(VAlign_Fill)[SNew(SImage).Image(Brush.Get())];
			break;
		}
		case EKspTutorialItem::Button:
		{
			TSharedPtr<SButton> Button;
			SAssignNew(Button, SButton).IsFocusable(false).HAlign(HAlign_Center).ContentPadding(FMargin(12.0f, 3.0f)).IsEnabled(Item.bEnabled)
				.OnClicked_Lambda([this, I]
				{
					OnPress.ExecuteIfBound(I);
					return FReply::Handled();
				})
			[
				SNew(STextBlock).Text(FText::FromString(Item.Text)).Font(Bold).ColorAndOpacity(ButtonColor)
			];
			Buttons.Add(I, Button);
			Made = Button;
			break;
		}
		}
		ItemWidgets[I] = Made;
		if (Rows.IsEmpty())
		{
			const bool bCentred = Item.Kind == EKspTutorialItem::Image || Item.Kind == EKspTutorialItem::RowBegin;
			Body->AddSlot().AutoHeight().HAlign(bCentred ? HAlign_Center : HAlign_Fill).Padding(Padding, 3.0f)[Made.ToSharedRef()];
		}
		else
		{
			Rows.Last()->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(3.0f, 0.0f)[Made.ToSharedRef()];
		}
		if (Item.Kind == EKspTutorialItem::RowBegin)
		{
			Rows.Add(StaticCastSharedPtr<SHorizontalBox>(Made));
			++InRow;
		}
	}
	Body->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(Padding)];
}

bool SKspTutorialWindow::IsPointerOver() const
{
	return Frame && Frame->IsHovered();
}

bool SKspTutorialWindow::Press(int32 Item)
{
	const TSharedPtr<SButton> Button = Buttons.FindRef(Item);
	if (!Button || !Button->IsEnabled())
	{
		return false;
	}
	const TSharedRef<SWidget> Keep = AsShared();
	Button->SimulateClick();
	return true;
}

int32 SKspTutorialWindow::FindButton(const FString& Caption) const
{
	int32 Last = INDEX_NONE;
	for (int32 I = 0; I < Shown.Items.Num(); ++I)
	{
		const FKspTutorialItem& Item = Shown.Items[I];
		if (Item.Kind == EKspTutorialItem::Button && Item.bEnabled)
		{
			if (!Caption.IsEmpty() && Item.Text == Caption)
			{
				return I;
			}
			Last = I;
		}
	}
	return Caption.IsEmpty() ? Last : INDEX_NONE;
}

FString SKspTutorialWindow::LineOf(int32 Item) const
{
	const TSharedPtr<SKspRichText> Text = Texts.FindRef(Item);
	return Text ? Text->PlainText() : Shown.Items[Item].Text;
}

FString SKspTutorialWindow::PlainText() const
{
	FString Out = Shown.Title;
	for (int32 I = 0; I < Shown.Items.Num(); ++I)
	{
		Out += TEXT("\n") + LineOf(I);
	}
	return Out;
}
