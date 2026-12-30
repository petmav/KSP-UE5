#pragma once

#include "CoreMinimal.h"
#include "KspSceneLightBridge.h"
#include "UObject/Object.h"

#include "KspSceneLight.generated.h"

class APostProcessVolume;
class UDirectionalLightComponent;
class UMaterialParameterCollection;

/**
 * The light of the scene as in KSP (WP-UE-11e, 11f). Core computes what DynamicAmbientLight.cs and Sun.cs set (kspcore_light.h) from the
 * values the game's scene files hold (ue5/Tools/extract_scene_light.py, <extraction>/scene_light.json); this puts them on the
 * materials (MPC_Ksp), which make the game's gamma-space sum albedo * (ambient + light * N.L) themselves (KspUe5Editor/KspMaterialLight.h),
 * and switches the engine's tone curve and exposure off (an unbound post-process volume), so that a scene colour of 1 is white.
 * Without scene_light.json, or with ksp.Light 0, the scene has the shell's older light: a white sun of 10 lux, ambient 0.1, the tone curve.
 */
UCLASS()
class KSPSHELL_API UKspSceneLight : public UObject
{
	GENERATED_BODY()

public:
	void Init(UWorld* World, const FString& AssetRoot);
	/** This frame's light; unset without the extracted values or without a game. */
	TOptional<FKspSceneLight> Update(class FKspSim& Sim);
	/** The light of a scene without a flight (GameScenes), as its scene file has it, under a sun that is up: the space center. */
	TOptional<FKspSceneLight> UpdateScene(int32 Scene);
	/** Puts a light on the materials (MPC_Ksp); the updates do it. */
	void Apply(const FKspSceneLight& Light);
	/** Puts the sunlight of a light on the engine's directional light. Returns what it gives a white surface facing it, linear (KspMaterialLight.h: K). */
	static float SetSun(UDirectionalLightComponent& Sun, const FKspSceneLight& Light);
	void Clear();
	/** The illuminance (lux) that makes a white surface show the game's light value 1 in this world: pi under the game's light, else 10. */
	static float UnitLux(UWorld* World);

	bool HasValues() const { return bHasValues; }
	const FKspLightConfig& Config() const { return Values; }
	const TOptional<FKspSceneLight>& Last() const { return LastLight; }

	/** The game's values are numbers on the screen: what the linear scene colour has to be for one to appear. */
	static float ToLinear(float Screen);
	static FLinearColor ToLinear(const FVector3f& Screen);

private:
	bool Load(const FString& File);
	bool IsOn() const;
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
