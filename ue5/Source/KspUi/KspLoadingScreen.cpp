#include "KspLoadingScreen.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "KspHudAssets.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** The loading screen canvas's reference height; it is matched in height. */
	constexpr float ReferenceHeight = 720.0f;
}

TSharedPtr<SKspLoadingScreen> SKspLoadingScreen::Make(const FString& ArtRoot, const FKspHudAssets& Assets, TFunction<FString(const FString&)> Localise)
{
	const FString Folder = FPaths::Combine(ArtRoot, TEXT("loading"));
	FString Text;
	TSharedPtr<FJsonObject> Doc;
	const TArray<TSharedPtr<FJsonValue>>* States = nullptr;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Folder, TEXT("loading.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc || !Doc->TryGetArrayField(TEXT("states"), States))
	{
		return nullptr;
	}
	// the state whose pictures and tips are drawn at random (loadingScreensListIndex); the logo screens before it are timed ones this shell
	// does not wait for
	const int32 Random = FMath::Clamp(int32(Doc->GetNumberField(TEXT("randomState"))), 0, States->Num() - 1);
	if (States->IsEmpty())
	{
		return nullptr;
	}
	const FJsonObject& State = *(*States)[Random]->AsObject();
	const TArray<TSharedPtr<FJsonValue>>& Images = State.GetArrayField(TEXT("images"));
	const TArray<TSharedPtr<FJsonValue>>& Tips = State.GetArrayField(TEXT("tips"));
	if (Images.IsEmpty())
	{
		return nullptr;
	}
	const FString File = Images[FMath::RandHelper(Images.Num())]->AsObject()->GetStringField(TEXT("file"));
	UTexture2D* Picture = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(Folder, File));
	if (!Picture)
	{
		return nullptr;
	}
	FString Tip;
	if (!Tips.IsEmpty())
	{
		const FString Tag = Tips[FMath::RandHelper(Tips.Num())]->AsString();
		Tip = Localise ? Localise(Tag) : FString();
		if (Tip.IsEmpty() || Tip == Tag)
		{
			const TSharedPtr<FJsonObject>* English = nullptr;
			Tip.Reset();
			if (Doc->TryGetObjectField(TEXT("english"), English))
			{
				(*English)->TryGetStringField(Tag, Tip);
			}
		}
	}
	TSharedRef<SKspLoadingScreen> Screen = SNew(SKspLoadingScreen, Assets, Picture, Tip);
	Screen->File = File;
	return Screen;
}

SKspLoadingScreen::~SKspLoadingScreen()
{
	if (Picture && UObjectInitialized())
	{
		Picture->RemoveFromRoot();
	}
}

void SKspLoadingScreen::Construct(const FArguments& InArgs, const FKspHudAssets& Assets, UTexture2D* InPicture, const FString& InTip)
{
	Tip = InTip;
	Picture = InPicture;
	Picture->AddToRoot();
	Brush.SetResourceObject(InPicture);
	Brush.ImageSize = FVector2D(InPicture->GetSizeX(), InPicture->GetSizeY());
	Brush.DrawAs = ESlateBrushDrawType::Image;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor::Black).Padding(0.0f)
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFill).Clipping(EWidgetClipping::ClipToBounds)
				[
					SNew(SImage).Image(&Brush)
				]
			]
		]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SDPIScaler).DPIScale_Lambda([this]() { return FMath::Max(0.1f, float(GetTickSpaceGeometry().GetLocalSize().Y) / ReferenceHeight); })
			[
				SNew(SBox).HeightOverride(86.0f)
				[
					SNew(SOverlay)
					// the tip: 30 high, 56 above the bottom
					+ SOverlay::Slot().VAlign(VAlign_Top).HAlign(HAlign_Center)
					[
						SNew(SBox).HeightOverride(30.0f).VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(FText::FromString(Tip)).Font(Assets.Font(13.5f)).ShadowOffset(FVector2D(1.0, 1.0))
								.ColorAndOpacity(FLinearColor::FromSRGBColor(FColor(255, 200, 0)))
						]
					]
					// the bar: 799 x 18, its middle 32 above the bottom
					+ SOverlay::Slot().VAlign(VAlign_Bottom).HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 23.0f)
					[
						SNew(SBox).WidthOverride(799.0f).HeightOverride(18.0f)
						[
							SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor::Black).HAlign(HAlign_Center).VAlign(VAlign_Center)
								.Padding(0.0f)
							[
								SAssignNew(Progress, STextBlock).Font(Assets.Font(10.5f)).ColorAndOpacity(FLinearColor::White)
							]
						]
					]
				]
			]
		]
	];
}

void SKspLoadingScreen::SetMessage(const FString& Message)
{
	if (Progress)
	{
		Progress->SetText(FText::FromString(Message));
	}
}
