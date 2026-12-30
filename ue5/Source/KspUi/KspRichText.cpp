#include "KspRichText.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"

bool SKspRichText::ParseColor(const FString& Value, FLinearColor& Out)
{
	FString Text = Value.TrimStartAndEnd().TrimQuotes();
	if (Text.StartsWith(TEXT("#")))
	{
		const FString Hex = Text.RightChop(1);
		if (Hex.Len() != 6 && Hex.Len() != 8)
		{
			return false;
		}
		// the tag gives display values; Slate takes linear ones
		Out = FLinearColor(FColor::FromHex(Hex));
		return true;
	}
	// Unity's rich text names
	static const TPair<const TCHAR*, const TCHAR*> Names[] = { { TEXT("aqua"), TEXT("00ffff") }, { TEXT("black"), TEXT("000000") }, { TEXT("blue"), TEXT("0000ff") },
		{ TEXT("brown"), TEXT("a52a2a") }, { TEXT("cyan"), TEXT("00ffff") }, { TEXT("darkblue"), TEXT("0000a0") }, { TEXT("fuchsia"), TEXT("ff00ff") },
		{ TEXT("green"), TEXT("008000") }, { TEXT("grey"), TEXT("808080") }, { TEXT("lightblue"), TEXT("add8e6") }, { TEXT("lime"), TEXT("00ff00") },
		{ TEXT("magenta"), TEXT("ff00ff") }, { TEXT("maroon"), TEXT("800000") }, { TEXT("navy"), TEXT("000080") }, { TEXT("olive"), TEXT("808000") },
		{ TEXT("orange"), TEXT("ffa500") }, { TEXT("purple"), TEXT("800080") }, { TEXT("red"), TEXT("ff0000") }, { TEXT("silver"), TEXT("c0c0c0") },
		{ TEXT("teal"), TEXT("008080") }, { TEXT("white"), TEXT("ffffff") }, { TEXT("yellow"), TEXT("ffff00") } };
	for (const TPair<const TCHAR*, const TCHAR*>& Name : Names)
	{
		if (Text.Equals(Name.Key, ESearchCase::IgnoreCase))
		{
			Out = FLinearColor(FColor::FromHex(Name.Value));
			return true;
		}
	}
	return false;
}

void SKspRichText::Construct(const FArguments& Args)
{
	Raw = Args._Text;
	Width = Args._Width;
	Font = Args._Font;
	BoldFont = Args._BoldFont.HasValidFont() ? Args._BoldFont : Args._Font;
	Color = Args._Color;
	Layout();
}

void SKspRichText::SetText(const FString& InText)
{
	if (InText != Raw)
	{
		Raw = InText;
		Layout();
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SKspRichText::Layout()
{
	Runs.Reset();
	const TSharedPtr<FSlateFontMeasure> Measure = FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer()
		? TSharedPtr<FSlateFontMeasure>(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()) : nullptr;
	const auto Extent = [&](const FString& S, const FSlateFontInfo& F) -> FVector2D
	{
		return Measure ? FVector2D(Measure->Measure(S, F)) : FVector2D(S.Len() * F.Size * 0.6, F.Size * 1.3);
	};
	const float LineHeight = float(Extent(TEXT("Ag"), Font).Y);
	float X = 0.0f, Y = 0.0f, Widest = 0.0f;
	TArray<FLinearColor> Colors;
	int32 Bold = 0;
	const FString Text = Raw.Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\\n"), TEXT("\n")).Replace(TEXT("\t"), TEXT("    "));
	const auto Put = [&](const FString& Word, bool bSpaceBefore)
	{
		const FSlateFontInfo& Used = Bold > 0 ? BoldFont : Font;
		const FString With = bSpaceBefore && X > 0.0f ? TEXT(" ") + Word : Word;
		float W = float(Extent(With, Used).X);
		FString Shown = With;
		if (X > 0.0f && X + W > Width)
		{
			X = 0.0f;
			Y += LineHeight;
			Shown = Word;
			W = float(Extent(Shown, Used).X);
		}
		const FLinearColor C = Colors.IsEmpty() ? Color : Colors.Last();
		if (!Runs.IsEmpty() && Runs.Last().At.Y == Y && Runs.Last().bBold == (Bold > 0) && Runs.Last().Color == C)
		{
			Runs.Last().Text += Shown;
		}
		else
		{
			Runs.Add({ Shown, C, Bold > 0, FVector2f(X, Y) });
		}
		X += W;
		Widest = FMath::Max(Widest, X);
	};
	FString Word;
	bool bSpace = false;
	const auto Flush = [&]()
	{
		if (!Word.IsEmpty())
		{
			Put(Word, bSpace);
			Word.Reset();
			bSpace = false;
		}
	};
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const TCHAR Ch = Text[I];
		if (Ch == TEXT('<'))
		{
			const int32 End = Text.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I);
			const FString Markup = End == INDEX_NONE ? FString() : Text.Mid(I + 1, End - I - 1);
			const bool bTag = !Markup.IsEmpty() && (FChar::IsAlpha(Markup[0]) || Markup[0] == TEXT('/'));
			if (bTag)
			{
				Flush();
				if (Markup.StartsWith(TEXT("color="), ESearchCase::IgnoreCase))
				{
					FLinearColor C = Color;
					ParseColor(Markup.RightChop(6), C);
					Colors.Add(C);
				}
				else if (Markup.Equals(TEXT("/color"), ESearchCase::IgnoreCase) && !Colors.IsEmpty())
				{
					Colors.Pop();
				}
				else if (Markup.Equals(TEXT("b"), ESearchCase::IgnoreCase))
				{
					++Bold;
				}
				else if (Markup.Equals(TEXT("/b"), ESearchCase::IgnoreCase) && Bold > 0)
				{
					--Bold;
				}
				I = End;
				continue;
			}
		}
		if (Ch == TEXT(' '))
		{
			Flush();
			bSpace = true;
		}
		else if (Ch == TEXT('\n'))
		{
			Flush();
			bSpace = false;
			X = 0.0f;
			Y += LineHeight;
		}
		else
		{
			Word.AppendChar(Ch);
		}
	}
	Flush();
	Size = FVector2D(Widest, Y + LineHeight);
}

FString SKspRichText::PlainText() const
{
	FString Out;
	float Y = 0.0f;
	for (const FRun& Run : Runs)
	{
		if (!Out.IsEmpty() && Run.At.Y != Y)
		{
			Out += TEXT(" ");
		}
		Y = Run.At.Y;
		Out += Run.Text;
	}
	return Out;
}

bool SKspRichText::ColorOf(const FString& Part, FLinearColor& Out) const
{
	for (const FRun& Run : Runs)
	{
		if (Run.Text.Contains(Part))
		{
			Out = Run.Color;
			return true;
		}
	}
	return false;
}

FVector2D SKspRichText::ComputeDesiredSize(float) const
{
	return Size;
}

int32 SKspRichText::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	for (const FRun& Run : Runs)
	{
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(float(Size.X), float(Size.Y)), FSlateLayoutTransform(Run.At)), Run.Text,
			Run.bBold ? BoldFont : Font, ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect,
			Run.Color * Style.GetColorAndOpacityTint());
	}
	return Layer;
}
