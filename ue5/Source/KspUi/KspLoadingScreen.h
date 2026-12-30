#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class STextBlock;
class UTexture2D;

/**
 * KSP's loading screen (LoadingScreen.cs): one of the game's pictures with one of its tips, from the extraction's loading/
 * (ue5/Tools/extract_menu_assets.py). The picture fills the view (cropped, as its aspect fitter does); the tip stands above the black bar
 * of the progress, on the prefab's 720-line canvas.
 */
class KSPUI_API SKspLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspLoadingScreen) {}
	SLATE_END_ARGS()

	/** Null when the extraction has no loading screens. Localise may give an empty string; the extraction's English text is then shown. */
	static TSharedPtr<SKspLoadingScreen> Make(const FString& ArtRoot, const FKspHudAssets& Assets, TFunction<FString(const FString&)> Localise);
	virtual ~SKspLoadingScreen() override;

	void Construct(const FArguments& InArgs, const FKspHudAssets& Assets, UTexture2D* InPicture, const FString& InTip);
	/** The text in the progress bar. */
	void SetMessage(const FString& Message);
	const FString& GetTip() const { return Tip; }
	/** The picture's file (tests). */
	const FString& GetFile() const { return File; }

private:
	FSlateBrush Brush;
	TObjectPtr<UTexture2D> Picture;
	TSharedPtr<STextBlock> Progress;
	FString Tip, File;
};
