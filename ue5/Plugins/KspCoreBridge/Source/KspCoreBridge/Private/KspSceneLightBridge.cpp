#include "KspSceneLightBridge.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_light.h"

bool FKspLightBridge::SceneLight(FKspSim& Sim, const FKspLightConfig& Config, FKspSceneLight& Out)
{
	if (!Sim.Handle)
	{
		return false;
	}
	kspcore_light_config C = {};
	C.struct_size = sizeof C;
	C.disable_dynamic_ambient = Config.bDisableDynamicAmbient ? 1 : 0;
	C.scene_ambient_mask = Config.SceneMask;
	C.sun_intensity = Config.SunIntensity;
	C.sun_fade_start = Config.SunFadeStart;
	C.sun_fade_end = Config.SunFadeEnd;
	C.sun_shadow_strength = Config.ShadowStrength;
	for (int32 I = 0; I < 3; ++I)
	{
		C.vacuum_ambient[I] = Config.VacuumAmbient[I];
		C.sun_colour[I] = Config.SunColour[I];
		for (int32 Scene = 0; Scene < FKspLightConfig::Scenes; ++Scene)
		{
			C.scene_ambient[Scene][I] = Config.SceneAmbient[Scene][I];
		}
	}
	kspcore_scene_light L = {};
	L.struct_size = sizeof L;
	{
		FKspFpGuard Guard;
		if (kspcore_scene_light_get(Sim.Handle, &C, &L) != 1)
		{
			return false;
		}
	}
	Out.Source = L.source;
	Out.Ambient = FVector3f(L.ambient[0], L.ambient[1], L.ambient[2]);
	Out.PressureFraction = L.pressure_fraction;
	Out.SunColour = FVector3f(L.sun_colour[0], L.sun_colour[1], L.sun_colour[2]);
	Out.SunIntensity = L.sun_intensity;
	Out.SunScaledIntensity = L.sun_scaled_intensity;
	Out.SunFade = L.sun_fade;
	Out.ShadowStrength = L.sun_shadow_strength;
	return true;
}
