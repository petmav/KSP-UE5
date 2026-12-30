#pragma once

#include "CoreMinimal.h"
#include "KspEvaPose.h"
#include "KspInterior.h"
#include "KspModel.h"
#include "Styling/SlateBrush.h"
#include "UObject/Object.h"

#include "KspInteriorView.generated.h"

class FKspSim;
class FPreviewScene;
class UKspEvaAssets;
class UKspPartAssets;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;
class UTextureRenderTarget2D;
struct FKspEvaModel;

/** What the last Tick did, milliseconds on the game thread. */
struct FKspInteriorCost
{
	double ReadMs = 0.0, ApplyMs = 0.0, KerbalMs = 0.0, CaptureMs = 0.0, PortraitMs = 0.0;
	int32 Portraits = 0;
};

/**
 * The inside of the active vessel (WP-UE-66): the INTERNAL space and its props from the game's .mu files, the kerbals in their seats, the
 * picture through the eye of the one looked through, and each kerbal's portrait. What is where, what moves and what a click does is core's
 * (kspcore_interior.h).
 *
 * KSP draws the inside with a camera of its own over the outer picture (InternalCamera.cs). Here it lives in a scene of its own (the vessel's
 * frame is its world), is captured with its coverage and drawn over the flight's picture, so that the ship's hull cannot cut into it and the
 * DepthMask meshes of the game's window holes keep their meaning. The portraits are more cameras in the same scene (Kerbal.cs:262), one
 * drawn at a time in turns.
 */
UCLASS()
class KSPSHELL_API UKspInteriorView : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 PortraitSize = 256;
	/** Seconds between two pictures of one kerbal (Kerbal.cs:165: Random(0.1, 0.15)). */
	static constexpr double PortraitInterval = 0.12;

	UKspInteriorView();
	virtual ~UKspInteriorView() override;

	/** The IVA kerbals' extraction (ue5/GameAssets/iva); set before the first use. Without it the seats stay empty. */
	FString KerbalFolder;

	/** After core's frame. World: the flight's. Viewport: of the picture over the screen. bPictures: false without a renderer. */
	void Tick(FKspSim& Sim, UKspPartAssets& Assets, UWorld* World, double Dt, bool bPaused, const FIntPoint& Viewport, bool bPictures);
	void Release();

	/** The camera is inside and there is a picture for it. */
	bool IsInside() const { return bInside; }
	/** The picture to lay over the flight's; null while outside or without M_KspInterior. */
	const FSlateBrush* Overlay() const;
	/** For tests: the camera and the space's meshes, in the vessel's frame; and a camera of their own to look at them with. */
	void Describe(TArray<FString>& Out) const;
	TOptional<FTransform> LookFrom;
	/** A kerbal's portrait; null before its first picture. */
	const FSlateBrush* Portrait(const FString& Kerbal) const;
	/** The button under the pointer (pixels from the viewport's top left), INDEX_NONE: none. */
	int32 ButtonAt(const FVector2D& Pixel, const FIntPoint& Viewport) const;
	/** Where a button's box appears, pixels; false: behind the eye or unknown (tests). */
	bool ButtonPixel(int32 Id, const FIntPoint& Viewport, FVector2D& Out) const;

	// ---- what was built (tests)
	const FKspInteriorState& GetState() const { return State; }
	const TArray<FKspInteriorButton>& GetButtons() const { return Buttons; }
	const TArray<FKspInteriorSeat>& GetSeats() const { return Seats; }
	int32 NumModels() const { return Models.Num(); }
	int32 NumMeshes() const { return NumMeshComponents; }
	int32 NumKerbals() const { return Kerbals.Num(); }
	bool IsKerbalHeadShown(const FString& Kerbal) const;
	/** Where the kerbal's head is now, vessel frame. */
	bool KerbalHead(const FString& Kerbal, FVector& Out) const;
	USceneComponent* FindObject(int32 Model, int32 Prop, const FString& Name) const;
	UTextureRenderTarget2D* GetTarget() const { return Target; }
	UTextureRenderTarget2D* GetPortraitTarget(const FString& Kerbal) const;
	const FKspInteriorCost& GetCost() const { return Cost; }
	/** What could not be shown, each once. */
	const TSet<FString>& GetMissing() const { return Missing; }

private:
	struct FObject
	{
		FString Name;
		USceneComponent* Component = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		/** The .mu renderer of Mesh, for a material of its own. */
		FString File;
		int32 FileMesh = INDEX_NONE;
		FQuat Rest = FQuat::Identity;
		bool bOwnMaterials = false;
	};
	/** A prop, or (Prop -1) the space's own objects. */
	struct FGroup
	{
		int32 Model = 0, Prop = -1;
		TArray<FObject> Objects;
		TMap<FString, int32> ByName;
		/** The .mu cameras: object index -> vertical fov. */
		TMap<int32, float> Cameras;
		/** The same cameras' near planes, cm. */
		TMap<int32, float> CameraNear;
		TArray<TPair<FString, FString>> Textures;
	};
	struct FModelFile
	{
		bool bLoaded = false;
		FKspModelData Data;
		TArray<UStaticMesh*> Meshes;
		/** .mu node -> Data.Meshes. */
		TMap<int32, int32> MeshOfNode;
	};
	struct FKerbal
	{
		FString Name, Part;
		const FKspEvaModel* Model = nullptr;
		USceneComponent* Root = nullptr;
		TArray<UStaticMeshComponent*> Pieces;
		TArray<UProceduralMeshComponent*> Skins;
		KspEva::FPose Pose;
		bool bHelmet = false, bHead = true;
		int32 SeatModel = 0, SeatProp = -1;
		FVector PortraitOffset = FVector::ZeroVector;
		FString PortraitCamera;
		/** Rig states: the idle loop, the head's loop, the others. */
		int32 Idle = INDEX_NONE, Head = INDEX_NONE, Extra = INDEX_NONE;
		TArray<int32> Extras;
		double Time = 0.0, ExtraTime = 0.0, Wait = 10.0;
		float ExtraWeight = 0.0f;
		FRandomStream Random;
		double PortraitDue = 0.0;
	};

	void Build(UKspPartAssets& Assets);
	void BuildKerbals(UKspPartAssets& Assets);
	FModelFile& LoadFile(const FString& Url, UKspPartAssets& Assets);
	/** The objects of a .mu below Parent, added to the group. */
	void AddMesh(FGroup& Group, const FKspInteriorMesh& Mesh, USceneComponent* Parent, UKspPartAssets& Assets);
	UMaterialInterface* Material(const FGroup& Group, const FModelFile& File, int32 Id, const FString& ParentUrl, UKspPartAssets& Assets, bool bOwn);
	int32 AddObject(FGroup& Group, const FString& Name, USceneComponent* Component);
	USceneComponent* AddComponent(USceneComponent* Component, USceneComponent* Parent, const FTransform& Local);
	void Apply(const TArray<FKspInteriorOutput>& Outputs, UKspPartAssets& Assets);
	void Animate(FKerbal& Kerbal, double Dt);
	void Show(FKerbal& Kerbal, bool bHead);
	void Light(UWorld* World, const FKspSim& Sim);
	void CapturePortraits(double Dt);
	FGroup* FindGroup(int32 Model, int32 Prop);
	const FGroup* FindGroup(int32 Model, int32 Prop) const;
	const FObject* Find(int32 Model, int32 Prop, const FString& Name) const;
	/** The ray through a pixel, vessel frame. */
	void Ray(const FVector2D& Pixel, const FIntPoint& Viewport, FVector& Origin, FVector& Direction) const;
	void Miss(const FString& What);

	TSharedPtr<FPreviewScene> Scene;
	UPROPERTY(Transient)
	TObjectPtr<UKspEvaAssets> Kerbal3d;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Kept;
	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> Capture;
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Composite;
	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> PortraitCapture;

	FKspInteriorState State;
	TArray<FKspInteriorModel> Models;
	TArray<FKspInteriorSeat> Seats;
	TArray<FKspInteriorButton> Buttons;
	TArray<FGroup> Groups;
	TArray<TUniquePtr<FKerbal>> Kerbals;
	TArray<USceneComponent*> Roots;
	TMap<FString, TUniquePtr<FModelFile>> Files;
	TMap<FString, UMaterialInterface*> Materials;
	TMap<FString, TObjectPtr<UTextureRenderTarget2D>> Portraits;
	TMap<FString, TSharedPtr<FSlateBrush>> PortraitBrushes;
	TSet<FString> Drawn;
	/** The interiors and who sits where, as built. */
	FString Built, Seated;
	FSlateBrush Picture;
	/** iva.json: the eyes were sent to core. */
	bool bSettingsSent = false;
	bool bInside = false;
	int32 NumMeshComponents = 0;
	int32 NextPortrait = 0;
	double PortraitClock = 0.0;
	FKspInteriorCost Cost;
	TSet<FString> Missing;
};
