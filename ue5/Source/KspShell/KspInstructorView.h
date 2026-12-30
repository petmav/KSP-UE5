#pragma once

#include "CoreMinimal.h"
#include "KspEvaPose.h"
#include "Styling/SlateBrush.h"
#include "UObject/Object.h"

#include "KspInstructorView.generated.h"

class FPreviewScene;
class UKspEvaAssets;
class UKspPartAssets;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;
struct FKspEvaModel;

/**
 * The tutorials' instructor in the lesson's window (WP-UE-57): the game's prefab with its backdrop, camera and two lights
 * (ue5/Tools/extract_instructor_models.py), in a scene of its own, drawn into a render target the window shows.
 *
 * KerbalInstructor.cs: the idle clip loops; PlayEmote crossfades to the emote over 0.5 s and, unless the emote loops, back to idle when it
 * ends. The light is the game's: its ambient value in the material parameters and the prefab's directional lights (mainlight for the shader's
 * sun, backlight added by the engine).
 */
UCLASS()
class KSPSHELL_API UKspInstructorView : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 Size = 248;

	UKspInstructorView();
	virtual ~UKspInstructorView() override;

	/** The folder of the extraction (ue5/GameAssets/instructors); set before the first use. */
	FString Folder;

	/** Shows this prefab (builds it when it is another one). False: the extraction lacks it, the window then has an empty box. */
	bool Show(const FString& Prefab, UKspPartAssets& Assets);
	/** A new play of a clip (KerbalInstructor.PlayEmote). */
	void Play(const FString& Clip);
	/** Advances the animation and draws the picture. */
	void Tick(double Dt);
	/** The camera's picture; null until the first one. */
	const FSlateBrush* Brush() const { return Model ? &Picture : nullptr; }
	/** The clips playing now with their weights, "name:weight ..." (tests). */
	FString Playing() const;
	UTextureRenderTarget2D* GetTarget() const { return Target; }
	const FString& GetPrefab() const { return Shown; }

private:
	struct FVoice
	{
		int32 State = INDEX_NONE;
		double Time = 0.0;
		float Weight = 0.0f;
	};

	void Build(const FString& Prefab, UKspPartAssets& Assets);
	void Release();
	void Draw();

	FString Shown;
	const FKspEvaModel* Model = nullptr;
	TSharedPtr<FPreviewScene> Scene;
	UPROPERTY(Transient)
	TObjectPtr<UKspEvaAssets> OwnAssets;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> Skins;
	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> Capture;
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> Target;
	FSlateBrush Picture;
	KspEva::FPose Pose;
	/** The idle clip and the emote over it; the emote's weight is its crossfade. */
	int32 IdleState = INDEX_NONE;
	double IdleTime = 0.0;
	FVoice Emote;
	bool bEmoteEnding = false;
};
