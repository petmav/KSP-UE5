// WP-47b: the camera shake. CameraFX (CameraFX.cs), CameraFXModules/* and the camera part of AerodynamicsFX (AerodynamicsFX.cs).
//
// The flight camera (FlightCamera.cs:783) and the IVA camera (InternalCamera.cs:93) run their pose through CameraFX.Instance.FX; who
// feeds it: FlightCameraFX (g force, ground roll, atmospheric flight, engines; collisions, splashdown, explosions, overheating, joint
// breaks, staging) and AerodynamicsFX (the Mach effect's wobble). The shake only changes camera poses: nothing here is read by the
// simulation, and the seeds come from a generator of its own unless the caller says otherwise (FlightCameraFXEnvironment::randomValue).
//
// Deviations. Wobble seeds are GetInstanceID() (times Random.value) in KSP: an instance id is whatever Unity gave the object, so the
// values are host choices (`instanceID` fields). Mathf.PerlinNoise is native and UNVERIFIED (ksp/unity/perlin.hpp). The thrust
// providers are collected every frame instead of being cached until onVesselWasModified (a cached pointer to a destroyed module would
// dangle here). Views.FlightMap and the KSC / editor views have no user in KSP's code.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "ksp/engines/engine_interfaces.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/unity/vector.hpp"
#include "ksp/vessel/vessel_types.hpp"

namespace ksp {
class EventReport;
class Part;
class Vessel;
}  // namespace ksp

namespace ksp::cameras {

// CameraFXModules/Views.cs
enum class Views : int { None = 0, FlightExternal = 1, FlightInternal = 2, FlightMap = 4, KSC = 8, TrackingStation = 0x10, Editors = 0x20, All = -1 };
// CameraFXModules/WobbleModes.cs
enum class WobbleModes : int { None = 0, X = 1, Y = 2, Z = 4, Linear = 7, Pitch = 8, Yaw = 0x10, Roll = 0x20, Rot = 0x38, All = -1 };
inline Views operator|(Views a, Views b) { return static_cast<Views>(static_cast<int>(a) | static_cast<int>(b)); }
inline WobbleModes operator|(WobbleModes a, WobbleModes b) { return static_cast<WobbleModes>(static_cast<int>(a) | static_cast<int>(b)); }

// MinMaxFloat.cs
struct MinMaxFloat {
    float min = 0.0f, max = 0.0f;
    float GetLerp(float t) const;
    float GetInverseLerp(float v) const;
};
// CameraFXModules/WobbleFXParams.cs, FXModuleParams.cs
struct WobbleFXParams {
    MinMaxFloat amplitude, frequency;
    float slope = 0.0f, rotFactor = 0.0f, linFactor = 0.0f;
};
// CameraFXModules/FadeWobbleFXParams.cs
struct FadeWobbleFXParams {
    float duration = 0.0f, falloff = 0.0f;
    WobbleFXParams wobblePars;
};

class CameraFXCollection;

// CameraFXModules/CameraFXModule.cs
class CameraFXModule {
public:
    const char* id;
    Views views;
    float linFactor;
    float rotFactor;
    CameraFXModule(const char* id_, Views views_, float rotFactor_ = 1.0f, float linFactor_ = 1.0f)
        : id(id_), views(views_), linFactor(linFactor_), rotFactor(rotFactor_) {}
    virtual ~CameraFXModule() = default;
    virtual void OnFXAdded(CameraFXCollection& host) = 0;
    virtual void OnFXRemoved(CameraFXCollection& host) = 0;
    virtual Vector3f UpdateLocalPosition(const Vector3f& defaultPos, const Vector3f& currPos, float m, Views viewMask) = 0;
    virtual Quaternionf UpdateLocalRotation(const Quaternionf& defaultRot, const Quaternionf& currRot, float m, Views viewMask) = 0;
    virtual bool IsActive() { return true; }
};

// CameraFXModules/Wobble.cs
class Wobble : public CameraFXModule {
public:
    float amplitude;
    float frequency;
    WobbleModes modes;
    float seed;
    float t = 0.0f;
    Wobble(const char* id_, float amplitude_, float frequency_, WobbleModes modes_, Views views_, float seed_, float rotFactor_ = 1.0f,
           float linFactor_ = 1.0f)
        : CameraFXModule(id_, views_, rotFactor_, linFactor_), amplitude(amplitude_), frequency(frequency_), modes(modes_), seed(seed_) {}
    void OnFXAdded(CameraFXCollection&) override {}
    void OnFXRemoved(CameraFXCollection&) override {}
    Vector3f UpdateLocalPosition(const Vector3f& defaultPos, const Vector3f& currPos, float m, Views viewMask) override;
    Quaternionf UpdateLocalRotation(const Quaternionf& defaultRot, const Quaternionf& currRot, float m, Views viewMask) override;
};

// CameraFXModules/Fade.cs: scales a module's strength to zero over `duration` real seconds and removes itself
class Fade : public CameraFXModule {
public:
    float duration;
    float falloff;
    float fxScale = 1.0f;
    float T0 = 0.0f;
    float T = 0.0f;
    bool willRemove = false;
    Fade(std::unique_ptr<CameraFXModule> fxModule, float duration_, float falloff_ = 1.0f);
    void OnFXAdded(CameraFXCollection& host) override;
    void OnFXRemoved(CameraFXCollection&) override { host_ = nullptr; }
    Vector3f UpdateLocalPosition(const Vector3f& defaultPos, const Vector3f& currPos, float m, Views viewMask) override;
    Quaternionf UpdateLocalRotation(const Quaternionf& defaultRot, const Quaternionf& currRot, float m, Views viewMask) override;
    CameraFXModule& Inner() { return *fxMod_; }

private:
    std::unique_ptr<CameraFXModule> fxMod_;
    CameraFXCollection* host_ = nullptr;
    void UpdateFade(float t);
};

// CameraFXModules/CameraFXCollection.cs. Modules added with AddFX stay the caller's; those added with AddOwnedFX (the fades) are deleted
// when they are removed.
class CameraFXCollection {
public:
    // Time.realtimeSinceStartup (float); unset = 0. Set by the host or the test.
    static inline std::function<float()> realtimeSinceStartup;
    static float Now() { return realtimeSinceStartup ? realtimeSinceStartup() : 0.0f; }

    int Count() const { return static_cast<int>(fxModules_.size()); }
    CameraFXModule* operator[](int index) const;
    Vector3f GetLocalPositionFX(const Vector3f& p0, float multiplier, Views viewMask);
    Quaternionf GetLocalRotationFX(const Quaternionf& r0, float multiplier, Views viewMask);
    void AddFX(CameraFXModule* fx);
    void AddOwnedFX(std::unique_ptr<CameraFXModule> fx);
    void RemoveFX(CameraFXModule* fx);
    void Clear();
    // the fades' RemoveSelf coroutine (yield return new WaitForEndOfFrame()): call once per frame after the cameras
    void EndOfFrame();
    void RemoveAtEndOfFrame(CameraFXModule* fx) { pending_.push_back(fx); }

private:
    std::vector<CameraFXModule*> fxModules_;
    std::vector<std::unique_ptr<CameraFXModule>> owned_;
    std::vector<CameraFXModule*> pending_;
};

// CameraFX.cs
class CameraFX {
public:
    static inline CameraFX* Instance = nullptr;
    CameraFXCollection FX;
    void Awake() {
        if (Instance == nullptr) Instance = this;
    }
    ~CameraFX() {
        FX.Clear();
        if (Instance == this) Instance = nullptr;
    }
};

// FlightCameraFX.EngineVibrations (FlightCameraFX.cs)
struct EngineVibrations {
    float Generic, SolidBooster, LiquidFuel, Piston, Turbine, ScramJet, Electric, Nuclear, MonoProp;
    float GetVibration(EngineType t) const;
};

// what FlightCameraFX.LateUpdate reads of the active vessel
struct CameraShakeVessel {
    bool dead = false;                 // Vessel.state == Vessel.State.DEAD
    double geeForce = 0.0;
    float gThresh = 0.0f, presThresh = 0.0f;
    bool landedOrSplashed = false;
    double horizontalSrfSpeed = 0.0;
    bool flying = false;               // Vessel.situation == Vessel.Situations.FLYING
    double indicatedAirSpeed = 0.0;
    struct Thruster {
        float thrust = 0.0f;           // IThrustProvider.GetCurrentThrust()
        EngineType type = EngineType::Generic;
    };
    std::vector<Thruster> thrusters;   // in the order of Vessel.FindPartModulesImplementing<IThrustProvider>()
};

struct FlightCameraFXEnvironment {
    // unset members read core's FlightGlobals.ActiveVessel
    std::function<bool(CameraShakeVessel&)> activeVessel;  // false = no vessel
    std::function<Vessel*()> activeVesselPtr;              // for the event filters
    std::function<bool()> mapEnabled;                      // MapView.MapIsEnabled; unset = false
    std::function<float()> randomValue;                    // UnityEngine.Random.value; unset = a generator of this object (seed 0)
};

// CameraFXModules/FlightCameraFX.cs
class FlightCameraFX {
public:
    FlightCameraFXEnvironment env;
    int instanceID = 1;  // GetInstanceID(): a host choice

    // serialized values (camera_prefabs.inc); the constructor sets them
    WobbleFXParams fxGforce, fxGroundRoll, fxEngineVibration, fxAtmoFlight;
    FadeWobbleFXParams fxCollision, fxSplashdown, fxExplosion, fxOverHeat, fxJointBreak, fxSeparate;
    MinMaxFloat rangeGroundRollSpeed, rangeGForceMagnitude, rangeExplosionDistance, rangeSplashdownSpeed, rangeCollisionRspd,
        rangeEngineVibrationThrust, rangeAtmosFlightIAS;
    EngineVibrations engineVibrations;

    std::unique_ptr<Wobble> GForce, GroundRoll, AtmoFlight, EngineVibration;

    FlightCameraFX();
    ~FlightCameraFX();  // OnDestroy
    FlightCameraFX(const FlightCameraFX&) = delete;
    FlightCameraFX& operator=(const FlightCameraFX&) = delete;

    void Start();  // FlightGlobals.ready: the wobbles into CameraFX.Instance, the event listeners
    void LateUpdate();

    // the event handlers after their "is it the active vessel" test
    void FlightEvent(FlightEvents type, float param);
    void Splashdown(double verticalSpeed);
    void Explosion(float distance, float magnitude);

private:
    CameraFXCollection* host_ = nullptr;
    UnityRandom ownRandom_{0};
    bool listening_ = false;
    float RandomValue();
    void AddThump(const char* id, const FadeWobbleFXParams& p, float amplitude, float duration);
    void OnVesselEvent(EventReport* evt);
    void Listen(bool on);
    struct Handlers;
    std::unique_ptr<Handlers> handlers_;
};

// what AerodynamicsFX.Update reads of the active vessel
struct AeroCameraVessel {
    bool ready = true;            // FlightGlobals.ready
    bool dead = false;
    double atmDensity = 0.0;
    bool packed = false;
    double speed = 0.0;
    double mach = 0.0;
    Vector3f velocity{};          // srf_velocity (WP-UE-65: the flames' direction)
    Vector3f up{0.0f, 1.0f, 0.0f};  // vessel.transform.up, used when the velocity is zero
};

// AerodynamicsFX.cs: the flux scalar of the aerodynamic effects, as far as the camera wobbles need it
class AerodynamicsFXCamera {
public:
    std::function<bool(AeroCameraVessel&)> activeVessel;  // unset = core's FlightGlobals.ActiveVessel
    std::function<bool()> mapEnabled;                     // unset = false
    int instanceID = 1;

    WobbleFXParams cameraFXmach, cameraFXreentry;
    double densityFactor = 0.0, airSpeed = 0.0, airDensity = 0.0, densityCutoffMultiplier = 667.0, heatFlux = 0.0;
    float machNumber = 0.0f, state = 0.0f, FxScalar = 0.0f;
    Vector3f velocity{0.0f, 1.0f, 0.0f};  // normalised by LateUpdate while there is air speed
    std::unique_ptr<Wobble> machCameraFX, reentryCameraFX;

    AerodynamicsFXCamera();
    ~AerodynamicsFXCamera();
    AerodynamicsFXCamera(const AerodynamicsFXCamera&) = delete;
    AerodynamicsFXCamera& operator=(const AerodynamicsFXCamera&) = delete;

    void Awake();
    void Start();  // only the Mach wobble joins the collection: KSP never adds the re-entry one
    void Update();
    void LateUpdate();

private:
    AeroCameraVessel vessel_{};
};

}  // namespace ksp::cameras
