#pragma once

#include "CoreMinimal.h"
#include "KspEvaPose.h"
#include "Styling/SlateBrush.h"
#include "UObject/Object.h"
#include "Widgets/SLeafWidget.h"

#include "KspMenuScene.generated.h"

class FJsonObject;
class FPreviewScene;
class UKspEvaAssets;
class UKspPartAssets;
class UKspSkyAssets;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTexture2D;
class UTextureRenderTarget2D;
struct FKspEvaModel;

/** One of the menu scene's 3D texts; with a box it is a TextProButton3D. */
struct FKspMenuLabel
{
	/** The object's name in the scene ("Start Game", "Back", "Header" ...). */
	FName Name;
	FString Text;
	/** MainMenu's stage it belongs to: 0 or 1. */
	int32 Stage = 0;
	bool bButton = false;
	/** Set by the owner: an entry that leads nowhere is drawn grey and takes no click. */
	bool bEnabled = true;
	FLinearColor Color = FLinearColor::White, Hover = FLinearColor::White, Down = FLinearColor::White;
	/** The object's pose and scale in Unity's world. */
	FVector Position = FVector::ZeroVector, Scale = FVector::OneVector;
	FQuat Rotation = FQuat::Identity;
	/** The text's and the collider's rectangle in the object's own units (x right, y up). */
	FBox2D TextBox{ ForceInit }, HitBox{ ForceInit };
	/** The text composed from the font's distance field, white with its shape in the alpha. */
	UTexture2D* Picture = nullptr;
	FSlateBrush Brush;
};

/**
 * The main menu's 3D scene as ue5/Tools/extract_menu_assets.py took it from the game (level2): one of the two areas of MainMenuEnvLogic with
 * its kerbals, planets, terrain and lights, the logo and the 3D text buttons, seen by the menu's camera, in a scene of its own drawn into a
 * render target.
 *
 * MainMenuEnvLogic.cs: the camera goes to the stage's pivot (SmoothDamp position, Lerp rotation), the stage stays across visits, and the area
 * is the starting one on the first visit and one at random afterwards. Without the files nothing is loaded and the shell keeps its flat menu.
 */
UCLASS()
class KSPSHELL_API UKspMenuScene : public UObject
{
	GENERATED_BODY()

public:
	UKspMenuScene();
	virtual ~UKspMenuScene() override;

	/** Reads the description below ArtRoot (ue5/GameAssets); false when the extraction is not there. Localise turns "#autoLOC_..." into text. */
	bool Load(const FString& InArtRoot, const FString& RepoRoot, TFunctionRef<FString(const FString&)> Localise);
	bool IsLoaded() const { return Doc.IsValid(); }

	/** Builds the scene of an area ("MunScene", "OrbitScene"); empty: MainMenuEnvLogic.Awake's choice. */
	void Show(UKspPartAssets& Assets, const FString& Area = FString());
	/** Lets the scene go (the meshes and textures stay loaded). */
	void Hide();
	bool IsShown() const { return Scene.IsValid(); }
	const FString& GetArea() const { return AreaName; }
	/** Animates, moves the camera and draws the picture of a view of this size in pixels. */
	void Tick(double Dt, FIntPoint Size);

	int32 GetStage() const;
	/** MainMenuEnvLogic.GoToStage. */
	void GoToStage(int32 Stage);

	TArray<FKspMenuLabel>& GetLabels() { return Labels; }
	FKspMenuLabel* FindLabel(FName Name);
	/** DistanceFadeUI: 1 near the camera, 0 far from it. */
	float Alpha(const FKspMenuLabel& Label) const;
	/** Where a point of the label's plane is in the view, in pixels of the last Tick's size; false behind the camera. */
	bool Project(const FKspMenuLabel& Label, const FVector2D& Local, FVector2D& OutPixel) const;
	const FSlateBrush* Brush() const { return Target ? &Picture : nullptr; }
	UTextureRenderTarget2D* GetTarget() const { return Target; }
	FIntPoint GetViewSize() const { return ViewSize; }
	/** What could not be read. */
	const TArray<FString>& GetMissing() const { return Missing; }

private:
	struct FBehaviour
	{
		enum class EType : uint8 { Rotato, Bobber, Clip, Random } Type = EType::Clip;
		int32 Node = 0;
		double Speed = 0.0, Seed = 0.0;
		FVector Offsets = FVector::OneVector;
		FString Idle;
		TArray<FString> Anims;
	};
	struct FVoice
	{
		int32 State = INDEX_NONE;
		double Time = 0.0;
		float Weight = 0.0f;
	};
	/** One of the extraction's models, standing in the scene. */
	struct FActorModel
	{
		const FKspEvaModel* Model = nullptr;
		FString Name;
		KspEva::FPose Pose;
		TArray<TWeakObjectPtr<UStaticMeshComponent>> Pieces;
		TArray<TWeakObjectPtr<UProceduralMeshComponent>> Skins;
		TArray<FBehaviour> Behaviours;
		/** MenuRandomKerbalAnims: the clips playing, and when the next one comes. */
		FVoice Base, Over;
		double NextRandom = 0.0, Time = 0.0, Spin = 0.0;
		bool bAnimated = false, bDirty = true;
	};

	void BuildLabels(const FJsonObject& Root, TFunctionRef<FString(const FString&)> Localise);
	void AddModel(const FJsonObject& Entry, UKspPartAssets& Assets);
	void AddTerrain(const FJsonObject& Entry, UKspPartAssets& Assets);
	void AddSky();
	void AddLights(const TArray<TSharedPtr<FJsonValue>>& Lights);
	void Attach(UPrimitiveComponent* Component);
	void Animate(FActorModel& Actor, double Dt);
	void Draw(FActorModel& Actor);
	FTransform CameraTransform() const;

	FString ArtRoot, AreaName;
	TSharedPtr<FJsonObject> Doc;
	TArray<FKspMenuLabel> Labels;
	TArray<FString> Missing;
	TArray<FActorModel> Actors;
	/** The galaxy cube's faces and their places around the camera. */
	TArray<TPair<TWeakObjectPtr<UStaticMeshComponent>, FTransform>> Stars;
	TSharedPtr<FPreviewScene> Scene;
	FSlateBrush Picture;
	/** The camera in Unity's world, and MainMenuEnvLogic's smoothing. */
	FVector CameraPosition = FVector::ZeroVector, CameraVelocity = FVector::ZeroVector;
	FQuat CameraRotation = FQuat::Identity;
	double Clock = 0.0;
	FIntPoint ViewSize = FIntPoint::ZeroValue;

	UPROPERTY(Transient)
	TObjectPtr<UKspEvaAssets> OwnAssets;
	UPROPERTY(Transient)
	TObjectPtr<UKspSkyAssets> PlanetTextures;
	UPROPERTY(Transient)
	TObjectPtr<UKspSkyAssets> Sky;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Keep;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> LabelPictures;
	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> Capture;
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> Target;
};

DECLARE_DELEGATE_OneParam(FKspMenuLabelClicked, FName);

/**
 * The menu scene on the screen: its picture over the whole view and the 3D texts projected onto it, with TextProButton3D's mouse: the hover
 * colour while the pointer is on a button, the down colour while pressed, a tap when released on it within half a second. Arrows and Enter
 * walk the buttons of the stage (MainMenu.cs's MenuNavHandler).
 */
class KSPSHELL_API SKspMenuScene : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspMenuScene) {}
		SLATE_EVENT(FKspMenuLabelClicked, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UKspMenuScene* InScene);
	/** The button under this point of the widget's own space, none otherwise. */
	FName HitTest(const FGeometry& Geometry, const FVector2D& LocalPoint) const;
	/** The middle of a button on the screen (absolute Slate coordinates) as of the last tick (tests). */
	bool ScreenCentre(FName Name, FVector2D& Out) const;
	FName GetHovered() const { return Hovered; }
	/** MenuNavHandler: -1 up, +1 down; the first press highlights the first button. */
	void Navigate(int32 Step);
	/** MenuNavHandler's Accept: taps the highlighted button. */
	void Accept();

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1280.0, 720.0); }
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

private:
	TWeakObjectPtr<UKspMenuScene> Scene;
	FKspMenuLabelClicked OnClicked;
	FName Hovered, Pressed;
	double PressedAt = 0.0;
	FGeometry LastGeometry;
};
