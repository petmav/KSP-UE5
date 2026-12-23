#pragma once

#include "CoreMinimal.h"
#include "KspSceneLightBridge.h"
#include "UObject/Object.h"

#include "KspSceneLight.generated.h"

class APostProcessVolume;
class UDirectionalLightComponent;
class UMaterialParameterCollection;

/**
 * The light of the scene as in KSP (WP-UE-11e). Core computes what DynamicAmbientLight.cs and Sun.cs set (kspcore_light.h) from the
 * values the game's scene files hold (ue5/Tools/extract_scene_light.py, <extraction>/scene_light.json); this puts them on the
 * materials (MPC_Ksp) and on the screen. The game renders in gamma space, albedo * (ambient + light * N.L) on the screen: the unbound
 * post-process volume switches the engine's tone curve off and M_KspGammaLight redoes that sum for every lit surface.
 * Without scene_light.json, or with ksp.Light 0 (the default: this light is not finished, ue5/STATUS.md), nothing is changed.
 * The part masters (WP-UE-10d) make the game's sum themselves and take only the values; M_KspGammaLight leaves them out.
 */
UCLASS()
class KSPSHELL_API UKspSceneLight : public UObject
{
	GENERATED_BODY()

public:
	void Init(UWorld* World, const FString& AssetRoot);
	/** This frame's light; unset without the extracted values or without a game. Up is the dominant body's, world axes. */
	TOptional<FKspSceneLight> Update(class FKspSim& Sim, const FVector& Up);
	/** Puts a light on the materials (MPC_Ksp); Update does it with core's. */
	void Apply(const FKspSceneLight& Light, const FVector& Up);
	/** Puts the sunlight of a light on the engine's directional light. Returns what a white surface facing it gets on top of the ambient, linear. */
	static float SetSun(UDirectionalLightComponent& Sun, const FKspSceneLight& Light);
	void Clear();

	bool HasValues() const { return bHasValues; }
	const FKspLightConfig& Config() const { return Values; }
	const TOptional<FKspSceneLight>& Last() const { return LastLight; }

	/** The game's values are numbers on the screen: what the linear scene colour has to be for one to appear. */
	static float ToLinear(float Screen);
	static FLinearColor ToLinear(const FVector3f& Screen);

private:
	bool Load(const FString& File);
	/** The materials' own light again: MPC_Ksp's Ambient and the switch in AmbientGamma.w. */
	void SwitchOff();

	FKspLightConfig Values;
	bool bHasValues = false;
	TOptional<FKspSceneLight> LastLight;

	UPROPERTY(Transient)
	TObjectPtr<UWorld> OwnWorld;

	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> Screen;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> Shared;
};
