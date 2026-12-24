// WP-UE-11e: the light of the scene as the game computes it: DynamicAmbientLight.Update (DynamicAmbientLight.cs:66) for the ambient
// colour and Sun.LateUpdate (Sun.cs:136) for the sunlight. Pure functions of the values named below; the colours and numbers the
// game's scene files hold come from the caller (ue5/Tools/extract_scene_light.py), core has no copy of them.
#pragma once

#include <array>

namespace ksp::host {

using LightColor = std::array<float, 3>;  // Unity's Color without alpha, gamma space (as the game's shaders use it)

struct AmbientInputs {
    LightColor vacuumAmbient{};           // DynamicAmbientLight.vacuumAmbientColor
    LightColor sceneAmbient{};            // RenderSettings.ambientLight as the loaded scene's file has it
    LightColor atmosphericAmbient{};      // CelestialBody.atmosphericAmbientColor of the current main body
    bool disableDynamicAmbient = false;   // DynamicAmbientLight.disableDynamicAmbient
    bool flightGlobalsReady = false;      // FlightGlobals.ready
    bool mapEnabled = false;              // MapView.MapIsEnabled
    bool editorScene = false;             // HighLogic.LoadedSceneIsEditor
    double staticPressurekPa = 0.0;       // FlightGlobals.ship_stP
    double seaLevelPressurekPa = 0.0;     // currentMainBody.GetPressure(0)
    float boostFactor = 0.0f;             // GameSettings.AMBIENTLIGHT_BOOSTFACTOR
    float boostFactorMapOnly = 0.0f;      // GameSettings.AMBIENTLIGHT_BOOSTFACTOR_MAPONLY
    float boostFactorEditorOnly = 0.0f;   // GameSettings.AMBIENTLIGHT_BOOSTFACTOR_EDITONLY
};

enum class AmbientSource { Scene = 0, Dynamic = 1, Map = 2 };

struct AmbientResult {
    LightColor ambient{};
    float pressureFraction = 0.0f;  // normalizedAtmosphericPressure
    float boostFactor = 0.0f;
    AmbientSource source = AmbientSource::Scene;
};

AmbientResult ComputeAmbient(const AmbientInputs& in);

struct SunInputs {
    float intensity = 0.0f;  // the Sun's Light.intensity as its prefab has it (the scaled-space light copies it, Sun.cs:110)
    float fadeStart = 0.0f;  // Sun.fadeStart
    float fadeEnd = 0.0f;    // Sun.fadeEnd
    bool hasMainBody = false;  // FlightGlobals.currentMainBody is set and is not the Sun
    double bodyRadius = 0.0;
    double targetAltitude = 0.0;          // altitude of the camera (Sun.target), may be negative
    std::array<float, 3> upAxis{};        // FlightGlobals.getUpAxis(position)
    std::array<float, 3> sunForward{};    // the Sun transform's forward: from the sun towards the camera
};

struct SunResult {
    float intensity = 0.0f;  // the local-space light, after the horizon fade
    float localTime = 1.0f;  // Sun.localTime
    float fade = 1.0f;       // the InverseLerp factor
};

SunResult ComputeSunLight(const SunInputs& in);

}  // namespace ksp::host
