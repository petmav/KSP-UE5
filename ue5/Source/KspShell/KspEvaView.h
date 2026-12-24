#pragma once

#include "CoreMinimal.h"
#include "KspEva.h"
#include "KspEvaAssets.h"
#include "KspEvaPose.h"
#include "UObject/Object.h"

#include "KspEvaView.generated.h"

class AActor;
class FKspSim;
class UKspPartAssets;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class USpotLightComponent;
class UStaticMeshComponent;
class UWorld;
struct FKspEffectsFrame;
struct FKspPartState;

/** One kerbal outside a ship, as it is drawn. */
struct FKspEvaFigure
{
	int32 VesselId = 0;
	uint32 PartId = 0;
	/** Null: the extraction has no such model, nothing is drawn. */
	const FKspEvaModel* Model = nullptr;
	/** The part's actor; the components below belong to it. */
	TWeakObjectPtr<AActor> Actor;
	/** Its model has been asked for. */
	bool bBuilt = false;
	/** One per FKspEvaModel::Pieces, and one per Skins. */
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Pieces;
	TArray<TWeakObjectPtr<UProceduralMeshComponent>> Skins;
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Visors;
	TWeakObjectPtr<USpotLightComponent> Lamp;

	FKspEvaState State;
	FKspEvaLook Look;
	TArray<FKspEvaClip> Clips;
	TArray<FKspEvaJets> Jets;
	FKspEvaDress Dress;
	/** KspEvaShow bits. */
	uint32 Shown = 0;
	bool bFlag = false;
	std::vector<KspEva::FPlay> Plays;
	KspEva::FPose Pose;

	/** The parachute's state (KspEvaChute) and how long it has lasted. */
	int32 ChuteState = -1;
	double ChuteSeconds = 0.0;
	float VisorOffset = -1.0f;
	FLinearColor TemperatureColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), RimColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	float RimFalloff = 0.0f;
	/** Clips that core plays and the extraction does not know. */
	TSet<FString> UnknownClips;
};

struct FKspEvaCost
{
	/** Kerbals and skinned vertices of the last frame. */
	int32 Figures = 0, Vertices = 0;
	/** Milliseconds on the game thread: reading core's state, the animation, the skinning (on all cores), handing over to the components. */
	double ReadMs = 0.0, PoseMs = 0.0, SkinMs = 0.0, ApplyMs = 0.0;
	double TotalMs() const { return ReadMs + PoseMs + SkinMs + ApplyMs; }
};

/**
 * Draws the kerbals that are outside their ship (WP-UE-32): core says where a kerbal is, which clips play with which weight and time, and what
 * it wears and carries (kspcore_eva.h); the model, the clips and the pictures are the game's (UKspEvaAssets).
 *
 * The suit, the face and the neck ring hang on 12 to 38 bones: they are skinned on the processor and handed to a UProceduralMeshComponent.
 * Everything else moves with one object and is a static mesh. Reasons: Unreal's skeletal mesh is made for imported assets (at run time its
 * render data would have to be put together by hand, and its animation nodes do not blend as Unity's legacy Animation does, so the pose would
 * be computed here all the same); skinning in a shader would need a vertex factory of its own; and 3 to 4 thousand vertices are cheap
 * (FKspEvaCost). This way the parts' own masters apply, and the drawn vertices can be checked without a graphics card.
 *
 * The components belong to the part's own actor (UKspSimSubsystem places and hides it), so they go with the part and with the scene.
 */
UCLASS()
class KSPSHELL_API UKspEvaView : public UObject
{
	GENERATED_BODY()

public:
	/** After the part actors were placed. Actors: part id -> actor. */
	void Update(const FKspSim& Sim, TFunctionRef<AActor*(uint32 PartId)> Actors, UKspPartAssets& Assets, double Dt, bool bPaused, float SunFactor);
	/** The nozzles and the lamps' glow, for the effects' frame. */
	void AddEffects(FKspEffectsFrame& Frame) const;
	/** Destroys the components (scene change, end of the sim). */
	void Reset();

	/** The kerbals of the last frame by vessel id. */
	const TMap<int32, TUniquePtr<FKspEvaFigure>>& GetFigures() const { return Figures; }
	const FKspEvaFigure* Find(int32 VesselId) const
	{
		const TUniquePtr<FKspEvaFigure>* Found = Figures.Find(VesselId);
		return Found ? Found->Get() : nullptr;
	}
	const FKspEvaCost& GetCost() const { return Cost; }
	UKspEvaAssets& GetAssets();
	/** The extraction's folder instead of ue5/GameAssets/eva (tests). Set before the first update. */
	FString AssetFolder;

	/** Where an object of a kerbal's model is, relative to its part (UE axes, cm). */
	static FTransform NodeTransform(const KspEva::FPose& Pose, int32 Node);
	/** The part is a kerbal (kerbalEVA, kerbalEVAfemale ...). */
	static bool IsKerbalPart(const FString& ModelName);

	/** One kerbal without a flight, for tests and the cost measurement: made on Actor as State and Look say. Draw poses it. */
	FKspEvaFigure& Show(int32 VesselId, AActor& Actor, UKspPartAssets& Assets, const FKspEvaState& State, const FKspEvaLook& Look, const TArray<FKspEvaClip>& Clips);
	/** Poses and skins every kerbal and hands the result to its components: the second half of Update. */
	void Draw(double Dt, float SunFactor);

private:
	void Build(FKspEvaFigure& Figure, UKspPartAssets& Assets);
	void Release(FKspEvaFigure& Figure);
	/** The textures by suit and flag. */
	void Dress(FKspEvaFigure& Figure, UKspPartAssets& Assets);
	/** What is shown, and the clips that play. */
	void Prepare(FKspEvaFigure& Figure, double Dt);
	void Apply(FKspEvaFigure& Figure, float SunFactor);
	void SetColours(FKspEvaFigure& Figure, const FKspPartState& Part);

	/** What is skinned on the worker threads: one mesh of one kerbal. */
	struct FSkinJob
	{
		const FKspEvaSkin* Skin = nullptr;
		FKspEvaFigure* Figure = nullptr;
		UProceduralMeshComponent* Component = nullptr;
		std::vector<KspEva::FAffine> Palette;
		TArray<FVector3f> Positions, Normals, Tangents;
	};
	TArray<FSkinJob> Jobs;

	TMap<int32, TUniquePtr<FKspEvaFigure>> Figures;
	FKspEvaCost Cost;

	UPROPERTY(Transient)
	TObjectPtr<UKspEvaAssets> OwnAssets;
};
