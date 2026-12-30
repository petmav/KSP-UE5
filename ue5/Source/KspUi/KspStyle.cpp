#include "KspStyle.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "KspUiLog.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"

namespace
{
	const FLinearColor Fill(0.030f, 0.040f, 0.055f, 0.97f);
	const FLinearColor Inner(0.012f, 0.017f, 0.025f, 1.0f);
	const FLinearColor Edge(0.16f, 0.22f, 0.30f, 1.0f);
	const FLinearColor Face(0.070f, 0.100f, 0.140f, 1.0f);
	const FLinearColor Over(0.130f, 0.190f, 0.270f, 1.0f);
	const FLinearColor Down(0.040f, 0.060f, 0.085f, 1.0f);
	const FLinearColor Bright(0.55f, 0.72f, 0.90f, 1.0f);

	FSlateRoundedBoxBrush Rounded(const FLinearColor& Colour, const FLinearColor& EdgeColour, float Radius = 4.0f)
	{
		return FSlateRoundedBoxBrush(Colour, Radius, EdgeColour, 1.0f);
	}

	/** Everything a screen takes from here. */
	struct FLook
	{
		FLinearColor Title, Text, Muted;
		FSlateBrush Window, MenuWindow, Box;
		FButtonStyle Button;
		FCheckBoxStyle CheckBox;
		FSliderStyle Slider;
		FScrollBarStyle ScrollBar;
		FEditableTextBoxStyle TextField;
		bool bSkin = false;
	};

	void Flat(FLook& L)
	{
		L.bSkin = false;
		L.Title = Bright;
		L.Text = FLinearColor(0.85f, 0.87f, 0.90f);
		L.Muted = FLinearColor(0.42f, 0.47f, 0.55f);
		L.Window = Rounded(Fill, Edge, 6.0f);
		L.MenuWindow = L.Window;
		L.Box = Rounded(Inner, Edge);
		L.Button = FButtonStyle()
			.SetNormal(Rounded(Face, Edge))
			.SetHovered(Rounded(Over, Bright))
			.SetPressed(Rounded(Down, Bright))
			.SetDisabled(Rounded(Inner, Down))
			.SetNormalForeground(FSlateColor(L.Text))
			.SetHoveredForeground(FSlateColor(FLinearColor::White))
			.SetPressedForeground(FSlateColor(FLinearColor::White))
			.SetDisabledForeground(FSlateColor(L.Muted))
			.SetNormalPadding(FMargin(0.0f))
			.SetPressedPadding(FMargin(0.0f, 1.0f, 0.0f, 0.0f));
		// the engine's marks on this style's boxes
		L.CheckBox = FCoreStyle::Get().GetWidgetStyle<FCheckBoxStyle>("Checkbox");
		L.CheckBox.SetForegroundColor(FSlateColor(L.Text));
		L.CheckBox.SetBorderBackgroundColor(FSlateColor(Edge));
		L.Slider = FSliderStyle()
			.SetNormalBarImage(Rounded(Inner, Edge, 2.0f))
			.SetHoveredBarImage(Rounded(Inner, Bright, 2.0f))
			.SetNormalThumbImage(FSlateRoundedBoxBrush(Bright, 3.0f, FVector2f(10.0f, 16.0f)))
			.SetHoveredThumbImage(FSlateRoundedBoxBrush(FLinearColor::White, 3.0f, FVector2f(10.0f, 16.0f)))
			.SetBarThickness(6.0f);
		L.ScrollBar = FScrollBarStyle()
			.SetNormalThumbImage(Rounded(Face, Edge))
			.SetHoveredThumbImage(Rounded(Over, Bright))
			.SetDraggedThumbImage(Rounded(Down, Bright))
			.SetVerticalBackgroundImage(Rounded(Inner, Down, 2.0f))
			.SetHorizontalBackgroundImage(Rounded(Inner, Down, 2.0f));
		L.TextField = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		L.TextField.SetBackgroundImageNormal(Rounded(Inner, Edge));
		L.TextField.SetBackgroundImageHovered(Rounded(Inner, Bright));
		L.TextField.SetBackgroundImageFocused(Rounded(Inner, Bright));
		L.TextField.SetBackgroundImageReadOnly(Rounded(Inner, Down));
		L.TextField.SetBackgroundColor(FSlateColor(FLinearColor::White));
		L.TextField.SetForegroundColor(FSlateColor(L.Text));
	}

	FLook& Look()
	{
		static FLook* Made = []
		{
			FLook* L = new FLook;
			Flat(*L);
			return L;
		}();
		return *Made;
	}

	/** The extraction's skin, read sprite by sprite; bOk falls when anything a style needs is not there. */
	struct FSkin
	{
		FString Folder;
		TSharedPtr<FJsonObject> Skins;
		TMap<FString, UTexture2D*> Textures;
		bool bOk = true;

		TSharedPtr<FJsonObject> Element(const TCHAR* Skin, const TCHAR* Name)
		{
			const TSharedPtr<FJsonObject>*S = nullptr, *Elements = nullptr, *E = nullptr;
			if (Skins->TryGetObjectField(Skin, S) && (*S)->TryGetObjectField(TEXT("elements"), Elements) && (*Elements)->TryGetObjectField(Name, E))
			{
				return *E;
			}
			bOk = false;
			return MakeShared<FJsonObject>();
		}

		TSharedPtr<FJsonObject> State(const TCHAR* Skin, const TCHAR* Name, const TCHAR* StateName)
		{
			const TSharedPtr<FJsonObject>* Out = nullptr;
			if (Element(Skin, Name)->TryGetObjectField(StateName, Out))
			{
				return *Out;
			}
			bOk = false;
			return MakeShared<FJsonObject>();
		}

		float Fixed(const TCHAR* Name, const TCHAR* Field)
		{
			double Value = 0.0;
			Element(TEXT("default"), Name)->TryGetNumberField(Field, Value);
			bOk = bOk && Value > 0.0;
			return float(Value);
		}

		FLinearColor Colour(const TCHAR* Name, const TCHAR* StateName = TEXT("normal"), const TCHAR* Skin = TEXT("default"))
		{
			const TArray<TSharedPtr<FJsonValue>>* C = nullptr;
			if (!State(Skin, Name, StateName)->TryGetArrayField(TEXT("textColor"), C) || C->Num() != 4)
			{
				bOk = false;
				return FLinearColor::White;
			}
			// Unity's colours are what the screen shows
			const auto Byte = [C](int32 I) { return uint8(FMath::Clamp(FMath::RoundToInt((*C)[I]->AsNumber() * 255.0), 0, 255)); };
			return FLinearColor::FromSRGBColor(FColor(Byte(0), Byte(1), Byte(2), Byte(3)));
		}

		/** A state's sprite: nine-slice by its border, or the whole picture when it has none; Size overrides the sprite's own. */
		FSlateBrush Brush(const TCHAR* Name, const TCHAR* StateName, const FVector2f& Size = FVector2f::ZeroVector, const TCHAR* Skin = TEXT("default"))
		{
			FSlateBrush Out;
			const TSharedPtr<FJsonObject>* Sprite = nullptr;
			FString File;
			const TArray<TSharedPtr<FJsonValue>>* B = nullptr;
			if (!State(Skin, Name, StateName)->TryGetObjectField(TEXT("sprite"), Sprite) || !(*Sprite)->TryGetStringField(TEXT("file"), File)
				|| !(*Sprite)->TryGetArrayField(TEXT("border"), B) || B->Num() != 4)
			{
				bOk = false;
				return Out;
			}
			UTexture2D*& Texture = Textures.FindOrAdd(File);
			if (!Texture)
			{
				const FString Path = FPaths::Combine(Folder, File);
				Texture = FPaths::FileExists(Path) ? FImageUtils::ImportFileAsTexture2D(Path) : nullptr;
				if (!Texture)
				{
					bOk = false;
					return Out;
				}
				// the styles hold it for the module's life
				Texture->AddToRoot();
			}
			const float W = float(Texture->GetSizeX()), H = float(Texture->GetSizeY());
			Out.SetResourceObject(Texture);
			Out.ImageSize = FVector2D(Size.IsZero() ? FVector2f(W, H) : Size);
			const FMargin Border(float((*B)[0]->AsNumber()), float((*B)[1]->AsNumber()), float((*B)[2]->AsNumber()), float((*B)[3]->AsNumber()));
			const bool bSliced = Border.Left > 0.0f || Border.Top > 0.0f;
			Out.DrawAs = bSliced ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
			Out.Margin = bSliced ? FMargin(Border.Left / W, Border.Top / H, Border.Right / W, Border.Bottom / H) : FMargin(0.0f);
			return Out;
		}
	};

	/** The game's skin over a flat look; false leaves L half done (the caller makes it flat again). */
	bool Skinned(FLook& L, const FString& ArtRoot)
	{
		FSkin S;
		S.Folder = FPaths::Combine(ArtRoot, TEXT("skin"));
		FString Text;
		TSharedPtr<FJsonObject> Doc;
		const TSharedPtr<FJsonObject>* Skins = nullptr;
		if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(S.Folder, TEXT("skin.json")))
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc || !Doc->TryGetObjectField(TEXT("skins"), Skins))
		{
			return false;
		}
		S.Skins = *Skins;
		L.Title = S.Colour(TEXT("window"));
		L.Text = S.Colour(TEXT("label"));
		L.Muted = S.Colour(TEXT("muted"), TEXT("normal"), TEXT("menu"));
		L.Window = S.Brush(TEXT("window"), TEXT("normal"));
		L.MenuWindow = S.Brush(TEXT("window"), TEXT("normal"), FVector2f::ZeroVector, TEXT("menu"));
		L.Box = S.Brush(TEXT("box"), TEXT("normal"));

		// UIButtonPrefab swaps sprites: highlight under the pointer, active while pressed; the skin has no disabled sprite, so the normal
		// one is shaded (this shell's choice, to show what cannot be pressed)
		FSlateBrush Disabled = S.Brush(TEXT("button"), TEXT("normal"));
		Disabled.TintColor = FSlateColor(FLinearColor(0.25f, 0.25f, 0.25f, 0.8f));
		L.Button
			.SetNormal(S.Brush(TEXT("button"), TEXT("normal")))
			.SetHovered(S.Brush(TEXT("button"), TEXT("highlight")))
			.SetPressed(S.Brush(TEXT("button"), TEXT("active")))
			.SetDisabled(Disabled)
			.SetNormalForeground(FSlateColor(S.Colour(TEXT("button"))))
			.SetHoveredForeground(FSlateColor(S.Colour(TEXT("button"), TEXT("highlight"))))
			.SetPressedForeground(FSlateColor(S.Colour(TEXT("button"), TEXT("active"))))
			.SetDisabledForeground(FSlateColor(L.Muted))
			.SetNormalPadding(FMargin(0.0f))
			.SetPressedPadding(FMargin(0.0f));

		// DialogGUIToggle's LED: off, on (active), under the pointer (highlight)
		const FVector2f Led(S.Fixed(TEXT("toggle"), TEXT("fixedWidth")), S.Fixed(TEXT("toggle"), TEXT("fixedHeight")));
		L.CheckBox = FCheckBoxStyle()
			.SetCheckBoxType(ESlateCheckBoxType::CheckBox)
			.SetUncheckedImage(S.Brush(TEXT("toggle"), TEXT("normal"), Led))
			.SetUncheckedHoveredImage(S.Brush(TEXT("toggle"), TEXT("highlight"), Led))
			.SetUncheckedPressedImage(S.Brush(TEXT("toggle"), TEXT("highlight"), Led))
			.SetCheckedImage(S.Brush(TEXT("toggle"), TEXT("active"), Led))
			.SetCheckedHoveredImage(S.Brush(TEXT("toggle"), TEXT("active"), Led))
			.SetCheckedPressedImage(S.Brush(TEXT("toggle"), TEXT("highlight"), Led))
			.SetForegroundColor(FSlateColor(L.Text));

		const FVector2f Thumb(S.Fixed(TEXT("horizontalSliderThumb"), TEXT("fixedWidth")), S.Fixed(TEXT("horizontalSliderThumb"), TEXT("fixedHeight")));
		L.Slider = FSliderStyle()
			.SetNormalBarImage(S.Brush(TEXT("horizontalSlider"), TEXT("normal")))
			.SetHoveredBarImage(S.Brush(TEXT("horizontalSlider"), TEXT("normal")))
			.SetDisabledBarImage(S.Brush(TEXT("horizontalSlider"), TEXT("normal")))
			.SetNormalThumbImage(S.Brush(TEXT("horizontalSliderThumb"), TEXT("normal"), Thumb))
			.SetHoveredThumbImage(S.Brush(TEXT("horizontalSliderThumb"), TEXT("highlight"), Thumb))
			.SetDisabledThumbImage(S.Brush(TEXT("horizontalSliderThumb"), TEXT("normal"), Thumb))
			.SetBarThickness(S.Fixed(TEXT("horizontalSlider"), TEXT("fixedHeight")));

		L.ScrollBar = FScrollBarStyle()
			.SetNormalThumbImage(S.Brush(TEXT("verticalScrollbarThumb"), TEXT("normal")))
			.SetHoveredThumbImage(S.Brush(TEXT("verticalScrollbarThumb"), TEXT("normal")))
			.SetDraggedThumbImage(S.Brush(TEXT("verticalScrollbarThumb"), TEXT("normal")))
			.SetVerticalBackgroundImage(S.Brush(TEXT("verticalScrollbar"), TEXT("normal")))
			.SetHorizontalBackgroundImage(S.Brush(TEXT("verticalScrollbar"), TEXT("normal")))
			.SetThickness(S.Fixed(TEXT("verticalScrollbar"), TEXT("fixedWidth")));

		L.TextField.SetBackgroundImageNormal(S.Brush(TEXT("textField"), TEXT("normal")));
		L.TextField.SetBackgroundImageHovered(S.Brush(TEXT("textField"), TEXT("highlight")));
		L.TextField.SetBackgroundImageFocused(S.Brush(TEXT("textField"), TEXT("active")));
		L.TextField.SetBackgroundImageReadOnly(S.Brush(TEXT("textField"), TEXT("normal")));
		L.TextField.SetForegroundColor(FSlateColor(S.Colour(TEXT("textField"))));
		L.bSkin = S.bOk;
		return S.bOk;
	}
}

namespace KspStyle
{
	void Load(const FString& ArtRoot)
	{
		static TOptional<FString> Loaded;
		if (Loaded && *Loaded == ArtRoot)
		{
			return;
		}
		Loaded = ArtRoot;
		FLook& L = Look();
		Flat(L);
		if (!ArtRoot.IsEmpty() && !Skinned(L, ArtRoot))
		{
			Flat(L);
			UE_LOG(LogKspUi, Display, TEXT("style: no dialog skin in %s; the shell's flat look is used (ue5/Tools/extract_menu_assets.py)"), *ArtRoot);
		}
	}

	bool HasSkin() { return Look().bSkin; }
	FLinearColor Dim() { return FLinearColor(0.0f, 0.0f, 0.0f, 0.5f); }
	static bool bSceneBehind = false;
	void SetSceneBehind(bool bBehind) { bSceneBehind = bBehind; }
	FLinearColor Backdrop() { return bSceneBehind ? Dim() : FLinearColor(0.004f, 0.006f, 0.011f, 1.0f); }
	FLinearColor TitleText() { return Look().Title; }
	FLinearColor Text() { return Look().Text; }
	FLinearColor MutedText() { return Look().Muted; }
	// over the main menu scene every dialog is the main menu's: MainMenu.guiSkinDef (MainMenu.cs:76), whose window is opaque
	const FSlateBrush* Window() { return bSceneBehind ? &Look().MenuWindow : &Look().Window; }
	const FSlateBrush* MenuWindow() { return &Look().MenuWindow; }
	const FSlateBrush* Box() { return &Look().Box; }
	const FButtonStyle& Button() { return Look().Button; }
	const FCheckBoxStyle& CheckBox() { return Look().CheckBox; }
	const FSliderStyle& Slider() { return Look().Slider; }
	const FScrollBarStyle& ScrollBar() { return Look().ScrollBar; }
	const FEditableTextBoxStyle& TextField() { return Look().TextField; }
}
