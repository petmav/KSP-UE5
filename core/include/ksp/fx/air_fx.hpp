// WP-UE-65: what the air and the ground show around a ship. The state of AerodynamicsFX.LateUpdate (the values it writes into FXCamera,
// the glow light and the airspeed noise), ModuleSurfaceFX, SurfaceFX and LaunchPadFX. Nothing here draws, and nothing here is read by
// the physics. Prefab values: air_fx_prefabs.hpp.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "ksp/fx/air_fx_prefabs.hpp"
#include "ksp/unity/vector.hpp"
#include "ksp/math/vector3d.hpp"

namespace ksp::fx_air {

// ---- AerodynamicsFX -----------------------------------------------------------------------------------------------------------
struct AeroFxInput {
    float FxScalar = 0.0f;
    float state = 0.0f;                  // 0 vapour (Condensation) .. 1 reentry heat
    Vector3f velocity{0.0f, 1.0f, 0.0f};  // AerodynamicsFX.velocity, normalised
    int detailLevel = 3;                 // AERO_FX_QUALITY
    bool mapEnabled = false;
    bool thermalColorsDebug = false;
    float ambienceVolume = 0.5f;         // GameSettings.AMBIENCE_VOLUME
};

struct AeroFxState {
    bool flames = false, light = false, noise = false;  // fxCamera / fxLight / airspeedNoise enabled
    Vector3f effectDirection{};                         // FXCamera.effectDirection: the way the air streams past the ship
    float color[4] = {};
    float length = 0.0f, edgeFade = 0.0f, falloff1 = 0.0f, falloff2 = 0.0f, falloff3 = 0.0f, intensity = 0.0f, wobble = 0.0f;
    int shaderLOD = 0;               // 0: the 20-pass shader (19 copies), 1: 10-pass (9), 2: 5-pass (4)
    float shaderIntensity = 0.0f;    // _FXColor.a = intensity * (shaderLOD + 1) (FXCamera.OnPreRender)
    float lightColor[4] = {};
    float lightIntensity = 0.0f;
    float volume = 0.0f, pitch = 0.0f;
};

// the body of AerodynamicsFX.LateUpdate below its FxScalar lines; fields of a part that is off keep the values they had
void UpdateAeroFx(const AeroFxInput& in, AeroFxState& out);

// ---- ModuleSurfaceFX ----------------------------------------------------------------------------------------------------------
enum class SurfaceType { None, Terrain, Water, Launchpad };

struct SurfaceRayHit {
    Vector3f point{}, normal{};
    float distance = 0.0f;
    bool launchpadFxTag = false;   // CompareTag("LaunchpadFX")
    bool wheelPistonTag = false;   // CompareTag("Wheel_Piston_Collider")
    int64_t padReceiver = -1;      // the LaunchPadFX on the collider's GameObject
};

// what ModuleSurfaceFX.Update reads of its part
struct SurfaceInput {
    float fxMax = 1.0f, maxDistance = 50.0f, falloff = 2.0f;
    bool hasEngine = false;
    float currentThrust = 0.0f, maxThrust = 0.0f;
    Vector3f position{}, forward{0.0f, 0.0f, 1.0f};  // trf
    bool ocean = false;
    Vector3d upAxis{0.0, 1.0, 0.0};
    Vector3d bodyPosition{};
    double bodyRadius = 0.0;
    // Physics.Raycast(origin, direction, maxDistance, "Local Scenery" | layer 30)
    std::function<bool(const Vector3f&, const Vector3f&, float, SurfaceRayHit&)> airSurfaceRay;
};

class SurfaceFxSystem;
struct SurfaceFxInstance;

// The fields of one ModuleSurfaceFX between frames
struct SurfaceModule {
    SurfaceType hit = SurfaceType::None;
    float fxScale = 1.0f, distance = 0.0f, scaledDistance = 0.0f, ScaledFX = 0.0f;
    Vector3f rDir{}, Vsrf{}, point{}, normal{};
    SurfaceRayHit lastHit{};
    SurfaceFxInstance* srfFX = nullptr;
    int64_t padFX = -1;
};

// ---- SurfaceFX, LaunchPadFX -------------------------------------------------------------------------------------------------------
struct SurfaceFxInstance {
    uint32_t id = 0;
    SurfaceType kind = SurfaceType::Terrain;  // Terrain = the SurfaceFX prefab, Water = WaterFX
    std::vector<SurfaceModule*> sources;
    SurfaceModule* leadSource = nullptr;
    float fxScale = 0.5f;
    Vector3f position{}, Vsrf{}, upAxis{0.0f, 1.0f, 0.0f};
    Vector3f forward{0.0f, 0.0f, 1.0f}, up{0.0f, 1.0f, 0.0f};  // trf.rotation = LookRotation(Vsrf, upAxis)
    double lastUpdate = 0.0;
    bool atmosphere = false;
    bool started = false;
    bool playing = false, emitting = false;  // the particle systems (cloud only with an atmosphere)
    float startAlpha = 0.0f;                 // lerp(0, 0.5, fxScale)
};

class SurfaceFxSystem {
public:
    // ModuleSurfaceFX.Update and UpdateSrfFX
    void Update(SurfaceModule& m, const SurfaceInput& in);
    // ModuleSurfaceFX.OnDestroy
    void Destroy(SurfaceModule& m);
    // SurfaceFX.Start / LateUpdate of every instance and LaunchPadFX.LateUpdate. `atmosphere(m)` is the leadSource's body's
    void LateUpdate(double realtimeSinceStartup, const Vector3d& activeUpAxis, const std::function<bool(const SurfaceModule&)>& atmosphere);
    void Clear();

    const std::vector<std::unique_ptr<SurfaceFxInstance>>& Instances() const { return fxs_; }
    struct Pad {
        int64_t receiver = -1;
        float maxFX = 5.0f, totalFX = 0.0f, fxScale = 0.0f;  // totalFX and fxScale are zeroed by its LateUpdate
        float shownScale = 0.0f;                             // fxScale of the last LateUpdate: what the pad's smoke showed
        float startAlpha = 0.0f;
        bool playing = false, emitting = false;
    };
    const std::vector<Pad>& Pads() const { return pads_; }

private:
    SurfaceFxInstance* GetSurfaceFX(SurfaceModule& m, SurfaceFxInstance* sFX, SurfaceType prefab, const Vector3f& wPos);
    SurfaceFxInstance* FindNearestFX(const SurfaceModule& src, const Vector3f& wPos);
    static void AddSource(SurfaceFxInstance& fx, SurfaceModule& src);
    static void RemoveSource(SurfaceFxInstance& fx, SurfaceModule& src);
    Pad& PadOf(int64_t receiver);

    std::vector<std::unique_ptr<SurfaceFxInstance>> fxs_;
    std::vector<Pad> pads_;
    uint32_t nextId_ = 1;
};

}  // namespace ksp::fx_air
