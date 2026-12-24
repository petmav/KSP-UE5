#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/** kspcore_light_config (kspcore_light.h): the light values of the game's scene files. Colours are the game's gamma-space numbers. */
struct FKspLightConfig
{
	static constexpr int32 Scenes = 9;
	FVector3f VacuumAmbient = FVector3f::ZeroVector;
	bool bDisableDynamicAmbient = false;
	/** RenderSettings ambient of GameScenes 0..8; a bit of SceneMask says which are present. */
	FVector3f SceneAmbient[Scenes];
	uint32 SceneMask = 0;
	float SunIntensity = 0.0f;
	FVector3f SunColour = FVector3f::ZeroVector;
	float SunFadeStart = 0.0f;
	float SunFadeEnd = 0.0f;
	float ShadowStrength = 0.0f;
};

/** kspcore_scene_light: what DynamicAmbientLight.cs and Sun.cs would set this frame, gamma space. */
struct FKspSceneLight
{
	int32 Source = 0;
	FVector3f Ambient = FVector3f::ZeroVector;
	float PressureFraction = 0.0f;
	FVector3f SunColour = FVector3f::ZeroVector;
	float SunIntensity = 0.0f;
	float SunScaledIntensity = 0.0f;
	float SunFade = 0.0f;
	float ShadowStrength = 0.0f;
};

struct KSPCOREBRIDGE_API FKspLightBridge
{
	/** False without a game (FKspSim::LastError). Reading does not change the simulation. */
	static bool SceneLight(FKspSim& Sim, const FKspLightConfig& Config, FKspSceneLight& Out);
};
