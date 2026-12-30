#pragma once

#include "Components/PointLightComponent.h"
#include "KspSceneLight.h"

/** The game's own lights that are not the sun: Unity point and spot lights as Unreal ones (the effects' lights, WP-UE-16d; a kerbal's lamp, WP-UE-32). */
namespace KspGameLight
{
	/**
	 * The game adds a point light's display values to those of the sun; Unreal adds light. One setting cannot give both a lit surface and a
	 * dark one the game's picture, so it follows the sunlight (mean error in display values for the blue flames' light, 0.54, along its range):
	 *   in the sun (surface at 0.7):  exponent 8 and I: 0.026    exponent 17.6 and I ^ 2.2: 0.087
	 *   in the dark (surface at 0):   exponent 8 and I: 0.177    exponent 17.6 and I ^ 2.2: 0.044
	 * 8 is the falloff exponent closest to Unity's attenuation (1 / (1 + 25 (d/r)^2), zero at the range), 17.6 = 8 * 2.2.
	 */
	inline constexpr float Falloff = 8.0f;
	inline constexpr float DisplayGamma = 2.2f;

	/** The engine's intensity in a scene whose light value 1 is UnitLux (UKspSceneLight::UnitLux). */
	inline float Intensity(float Unity, float SunFactor, float UnitLux)
	{
		return FMath::Lerp(FMath::Pow(Unity, DisplayGamma), Unity, SunFactor) * UnitLux;
	}

	/** Unity: its intensity. SunFactor: 0 night .. 1 day (UKspSkyView::SunFactor). The light has no inverse square falloff. */
	inline void SetIntensity(UPointLightComponent& Light, float Unity, float SunFactor)
	{
		Light.SetLightFalloffExponent(FMath::Lerp(Falloff * DisplayGamma, Falloff, SunFactor));
		Light.SetIntensity(Intensity(Unity, SunFactor, UKspSceneLight::UnitLux(Light.GetWorld())));
	}
}
