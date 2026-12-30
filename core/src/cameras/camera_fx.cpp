// WP-47b: CameraFXModules (CameraFXCollection, Wobble, Fade, FlightCameraFX) and the camera part of AerodynamicsFX.
#include "ksp/cameras/camera_fx.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/cameras/camera_prefabs.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/perlin.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::cameras {

using events::GameEvents;

// MinMaxFloat.cs:11
float MinMaxFloat::GetLerp(float t) const { return Mathf::Lerp(min, max, t); }
// MinMaxFloat.cs:16
float MinMaxFloat::GetInverseLerp(float v) const { return Mathf::InverseLerp(min, max, v); }

// ---- Wobble ----------------------------------------------------------------------------------------------------------------------
namespace {

// Mathf.PerlinNoise(t, seed * n % float.MaxValue): the remainder is the product itself unless it is +-MaxValue (0)
float Noise(float t, float seed, float n) {
    float s = f32store(fx(seed) * fx(n));
    if (s == std::numeric_limits<float>::max() || s == -std::numeric_limits<float>::max()) s = 0.0f;
    return PerlinNoise(t, s);
}

bool Has(WobbleModes modes, WobbleModes bit) { return (static_cast<int>(modes) & static_cast<int>(bit)) != 0; }
bool Visible(Views views, Views mask) { return (static_cast<int>(views) & static_cast<int>(mask)) != 0; }

}  // namespace

// Wobble.cs:37
Vector3f Wobble::UpdateLocalPosition(const Vector3f&, const Vector3f& currPos, float m, Views viewMask) {
    if (!Has(modes, WobbleModes::Linear) || !Visible(views, viewMask) || amplitude == 0.0f || frequency == 0.0f || m == 0.0f) return currPos;
    t = f32store(fx(t) + fx(Time::deltaTime) * fx(frequency));
    const auto axis = [&](WobbleModes bit, float n) {
        if (!Has(modes, bit)) return 0.0f;
        return f32store((fx(Noise(t, seed, n)) * 2.0f - 1.0f) * fx(amplitude) * fx(m) * fx(linFactor));
    };
    const float x = axis(WobbleModes::X, 1.0f);
    const float y = axis(WobbleModes::Y, 2.0f);
    const float z = axis(WobbleModes::Z, 3.0f);
    return currPos + Vector3f(x, y, z);
}

// Wobble.cs:47
Quaternionf Wobble::UpdateLocalRotation(const Quaternionf&, const Quaternionf& currRot, float m, Views viewMask) {
    if (!Has(modes, WobbleModes::Rot) || !Visible(views, viewMask) || amplitude == 0.0f || frequency == 0.0f || m == 0.0f) return currRot;
    t = f32store(fx(t) + fx(Time::deltaTime) * fx(frequency));
    const auto axis = [&](WobbleModes bit, float n) {
        if (!Has(modes, bit)) return 0.0f;
        return f32store((fx(Noise(t, seed, n)) * 2.0f - 1.0f) * fx(amplitude) * 10.0f * fx(m) * fx(rotFactor));
    };
    const float pitch = axis(WobbleModes::Pitch, 1.0f);
    const float yaw = axis(WobbleModes::Yaw, 2.0f);
    const float roll = axis(WobbleModes::Roll, 3.0f);
    return CameraNativeOps::Euler(Vector3f(pitch, yaw, roll)) * currRot;
}

// ---- Fade ------------------------------------------------------------------------------------------------------------------------
Fade::Fade(std::unique_ptr<CameraFXModule> fxModule, float duration_, float falloff_)
    : CameraFXModule(fxModule->id, fxModule->views),
      duration(Mathf::Max(duration_, 0.01f)),
      falloff(falloff_),
      fxMod_(std::move(fxModule)) {
    T0 = CameraFXCollection::Now();
    T = T0;
}

// CameraFXModules/Fade.cs:36
void Fade::OnFXAdded(CameraFXCollection& host) {
    T0 = CameraFXCollection::Now();
    T = T0;
    host_ = &host;
}

// CameraFXModules/Fade.cs:48
Vector3f Fade::UpdateLocalPosition(const Vector3f& defaultPos, const Vector3f& currPos, float m, Views viewMask) {
    UpdateFade(CameraFXCollection::Now());
    return fxMod_->UpdateLocalPosition(defaultPos, currPos, f32store(fx(m) * fx(fxScale)), viewMask);
}

// CameraFXModules/Fade.cs:54
Quaternionf Fade::UpdateLocalRotation(const Quaternionf& defaultRot, const Quaternionf& currRot, float m, Views viewMask) {
    UpdateFade(CameraFXCollection::Now());
    return fxMod_->UpdateLocalRotation(defaultRot, currRot, f32store(fx(m) * fx(fxScale)), viewMask);
}

// CameraFXModules/Fade.cs:60
void Fade::UpdateFade(float t) {
    T = t;
    const float x = Mathf::Clamp01(f32store((fx(T) - fx(T0)) / fx(duration)));
    fxScale = Mathf::Pow(f32store(1.0f - fx(x)), falloff);
    if (fxScale == 0.0f && !willRemove && host_ != nullptr) {
        willRemove = true;  // RemoveSelf runs to its yield at once
        host_->RemoveAtEndOfFrame(this);
    }
}

// ---- CameraFXCollection ----------------------------------------------------------------------------------------------------------
CameraFXModule* CameraFXCollection::operator[](int index) const { return fxModules_.at(static_cast<size_t>(index)); }

// CameraFXCollection.cs:38
Vector3f CameraFXCollection::GetLocalPositionFX(const Vector3f& p0, float multiplier, Views viewMask) {
    Vector3f p = p0;
    for (CameraFXModule* m : fxModules_)
        if (m->IsActive()) p = m->UpdateLocalPosition(p0, p, multiplier, viewMask);
    return p;
}

// CameraFXCollection.cs:52
Quaternionf CameraFXCollection::GetLocalRotationFX(const Quaternionf& r0, float multiplier, Views viewMask) {
    Quaternionf r = r0;
    for (CameraFXModule* m : fxModules_)
        if (m->IsActive()) r = m->UpdateLocalRotation(r0, r, multiplier, viewMask);
    return r;
}

// CameraFXCollection.cs:66
void CameraFXCollection::AddFX(CameraFXModule* fx) {
    fxModules_.push_back(fx);
    fx->OnFXAdded(*this);
}

void CameraFXCollection::AddOwnedFX(std::unique_ptr<CameraFXModule> fx) {
    CameraFXModule* p = fx.get();
    owned_.push_back(std::move(fx));
    AddFX(p);
}

// CameraFXCollection.cs:80
void CameraFXCollection::RemoveFX(CameraFXModule* fx) {
    const auto it = std::find(fxModules_.begin(), fxModules_.end(), fx);
    if (it != fxModules_.end()) fxModules_.erase(it);
    if (fx == nullptr) return;
    fx->OnFXRemoved(*this);
    pending_.erase(std::remove(pending_.begin(), pending_.end(), fx), pending_.end());
    owned_.erase(std::remove_if(owned_.begin(), owned_.end(), [fx](const std::unique_ptr<CameraFXModule>& o) { return o.get() == fx; }),
                 owned_.end());
}

// CameraFXCollection.cs:87
void CameraFXCollection::Clear() {
    for (CameraFXModule* m : fxModules_) m->OnFXRemoved(*this);
    fxModules_.clear();
    pending_.clear();
    owned_.clear();
}

void CameraFXCollection::EndOfFrame() {
    const std::vector<CameraFXModule*> due = pending_;
    pending_.clear();
    for (CameraFXModule* m : due) RemoveFX(m);
}

// ---- FlightCameraFX --------------------------------------------------------------------------------------------------------------
float EngineVibrations::GetVibration(EngineType t) const {
    switch (t) {
        case EngineType::SolidBooster: return SolidBooster;
        case EngineType::LiquidFuel: return LiquidFuel;
        case EngineType::Piston: return Piston;
        case EngineType::Turbine: return Turbine;
        case EngineType::ScramJet: return ScramJet;
        case EngineType::Electric: return Electric;
        case EngineType::Nuclear: return Nuclear;
        case EngineType::MonoProp: return MonoProp;
        default: return Generic;
    }
}

struct FlightCameraFX::Handlers {
    FlightCameraFX* fx;
    Vessel* ActiveVessel() const { return fx->env.activeVesselPtr ? fx->env.activeVesselPtr() : FlightGlobals::ActiveVessel; }
    void Event(EventReport* e) { fx->OnVesselEvent(e); }
    // FlightCameraFX.cs:251 OnVesselSitChange
    void SitChange(GameEvents::HostedFromToAction<Vessel*, Vessel_Situations> v) {
        const auto from = static_cast<Vessel::Situations>(static_cast<int>(v.from));
        const auto to = static_cast<Vessel::Situations>(static_cast<int>(v.to));
        if (v.host != nullptr && v.host == ActiveVessel() && to != from && from == Vessel::Situations::FLYING &&
            to == Vessel::Situations::SPLASHED)
            fx->Splashdown(v.host->verticalSpeed);
    }
    void Explode(GameEvents::ExplosionReaction r) { fx->Explosion(r.distance, r.magnitude); }
};

FlightCameraFX::FlightCameraFX()
    : fxGforce(kFxGforce), fxGroundRoll(kFxGroundRoll), fxEngineVibration(kFxEngineVibration), fxAtmoFlight(kFxAtmoFlight),
      fxCollision(kFxCollision), fxSplashdown(kFxSplashdown), fxExplosion(kFxExplosion), fxOverHeat(kFxOverHeat),
      fxJointBreak(kFxJointBreak), fxSeparate(kFxSeparate), rangeGroundRollSpeed(kRangeGroundRollSpeed),
      rangeGForceMagnitude(kRangeGForceMagnitude), rangeExplosionDistance(kRangeExplosionDistance),
      rangeSplashdownSpeed(kRangeSplashdownSpeed), rangeCollisionRspd(kRangeCollisionRspd),
      rangeEngineVibrationThrust(kRangeEngineVibrationThrust), rangeAtmosFlightIAS(kRangeAtmosFlightIAS),
      engineVibrations(kEngineVibrations), handlers_(std::make_unique<Handlers>(Handlers{this})) {}

// as the OnDestroy of FlightCameraFX (FlightCameraFX.cs:145)
FlightCameraFX::~FlightCameraFX() {
    if (host_ == nullptr) return;
    if (CameraFX::Instance != nullptr && &CameraFX::Instance->FX == host_) {
        host_->RemoveFX(GForce.get());
        host_->RemoveFX(GroundRoll.get());
        host_->RemoveFX(AtmoFlight.get());
        host_->RemoveFX(EngineVibration.get());
    }
    Listen(false);
}

float FlightCameraFX::RandomValue() { return env.randomValue ? env.randomValue() : ownRandom_.value(); }

// FlightCameraFX.cs:117
void FlightCameraFX::Start() {
    if (CameraFX::Instance == nullptr) return;
    host_ = &CameraFX::Instance->FX;
    const Views views = Views::FlightExternal | Views::FlightInternal;
    const auto seed = [this] { return f32store(fx(static_cast<float>(instanceID)) * fx(RandomValue())); };
    GForce = std::make_unique<Wobble>("GForce", 0.0f, 5.0f, WobbleModes::All, views, seed(), fxGforce.rotFactor, fxGforce.linFactor);
    host_->AddFX(GForce.get());
    GroundRoll = std::make_unique<Wobble>("GroundRoll", 0.0f, 2.0f, WobbleModes::Y | WobbleModes::Pitch | WobbleModes::Roll, views, seed(),
                                          fxGroundRoll.rotFactor, fxGroundRoll.linFactor);
    host_->AddFX(GroundRoll.get());
    AtmoFlight = std::make_unique<Wobble>("AtmoFlight", 0.0f, 0.0f, WobbleModes::X | WobbleModes::Y | WobbleModes::Roll, views, seed(),
                                          fxAtmoFlight.rotFactor, fxAtmoFlight.linFactor);
    host_->AddFX(AtmoFlight.get());
    EngineVibration = std::make_unique<Wobble>("EngineVibration", 0.1f, 15.0f, WobbleModes::All, views, seed(), fxEngineVibration.rotFactor,
                                               fxEngineVibration.linFactor);
    host_->AddFX(EngineVibration.get());
    Listen(true);
}

void FlightCameraFX::Listen(bool on) {
    if (on == listening_) return;
    listening_ = on;
    Handlers* h = handlers_.get();
    const auto each = [&](auto& ev) {
        if (on)
            ev.Add(h, &Handlers::Event);
        else
            ev.Remove(h, &Handlers::Event);
    };
    each(GameEvents::onCollision);
    each(GameEvents::onCrash);
    each(GameEvents::onCrashSplashdown);
    each(GameEvents::onJointBreak);
    each(GameEvents::onStageSeparation);
    each(GameEvents::onOverheat);
    each(GameEvents::onOverPressure);
    each(GameEvents::onOverG);
    each(GameEvents::onUndock);
    if (on) {
        GameEvents::onVesselSituationChange.Add(h, &Handlers::SitChange);
        GameEvents::onPartExplode.Add(h, &Handlers::Explode);
    } else {
        GameEvents::onVesselSituationChange.Remove(h, &Handlers::SitChange);
        GameEvents::onPartExplode.Remove(h, &Handlers::Explode);
    }
}

// FlightCameraFX.cs:219
void FlightCameraFX::OnVesselEvent(EventReport* evt) {
    if (evt == nullptr || evt->origin == nullptr || evt->origin->vessel == nullptr) return;
    if (evt->origin->vessel != handlers_->ActiveVessel()) return;
    FlightEvent(evt->eventType, evt->param);
}

void FlightCameraFX::AddThump(const char* id, const FadeWobbleFXParams& p, float amplitude, float duration) {
    const float seed = f32store(fx(CameraFXCollection::Now()) * fx(RandomValue()));
    auto wobble = std::make_unique<Wobble>(id, amplitude, p.wobblePars.frequency.max, WobbleModes::All, Views::All, seed,
                                           p.wobblePars.rotFactor, p.wobblePars.linFactor);
    host_->AddOwnedFX(std::make_unique<Fade>(std::move(wobble), duration, p.falloff));
}

void FlightCameraFX::FlightEvent(FlightEvents type, float param) {
    if (host_ == nullptr) return;
    switch (type) {
        case FlightEvents::COLLISION: {
            const float num = Mathf::Clamp01(rangeCollisionRspd.GetInverseLerp(param));
            AddThump("Thump", fxCollision, f32store(fx(fxCollision.wobblePars.amplitude.max) * fx(num)),
                     f32store(fx(fxCollision.duration) * fx(num)));
            break;
        }
        case FlightEvents::OVERHEAT:
        case FlightEvents::OVERPRESSURE:
        case FlightEvents::OVERG:
            AddThump("Overheat", fxOverHeat, fxOverHeat.wobblePars.amplitude.max, fxOverHeat.duration);
            break;
        case FlightEvents::STAGESEPARATION:
        case FlightEvents::UNDOCK:
            AddThump("StageThump", fxSeparate, fxSeparate.wobblePars.amplitude.max, fxSeparate.duration);
            break;
        case FlightEvents::JOINTBREAK:
            AddThump("JointBreakThump", fxJointBreak, fxJointBreak.wobblePars.amplitude.max, fxJointBreak.duration);
            break;
        default: break;
    }
}

void FlightCameraFX::Splashdown(double verticalSpeed) {
    if (host_ == nullptr) return;
    const float num = Mathf::Clamp01(rangeSplashdownSpeed.GetInverseLerp(static_cast<float>(std::fabs(verticalSpeed))));
    AddThump("Splashdown", fxSplashdown, f32store(fx(fxSplashdown.wobblePars.amplitude.max) * fx(num)), fxSplashdown.duration);
}

// FlightCameraFX.cs:261 OnExplosion
void FlightCameraFX::Explosion(float distance, float magnitude) {
    if (host_ == nullptr || !(distance < rangeExplosionDistance.max)) return;
    const float num = Mathf::Clamp01(rangeExplosionDistance.GetInverseLerp(distance));
    AddThump("Explosion", fxExplosion, f32store(fx(fxExplosion.wobblePars.amplitude.max) * fx(magnitude) * fx(num)), fxExplosion.duration);
}

namespace {

bool ReadShakeVessel(CameraShakeVessel& out) {
    Vessel* v = FlightGlobals::ActiveVessel;
    if (v == nullptr) return false;
    out.dead = v->state == Vessel::State::DEAD;
    out.geeForce = v->geeForce;
    out.gThresh = v->gThresh;
    out.presThresh = v->presThresh;
    out.landedOrSplashed = v->LandedOrSplashed();
    out.horizontalSrfSpeed = v->horizontalSrfSpeed;
    out.flying = v->situation == Vessel::Situations::FLYING;
    out.indicatedAirSpeed = v->indicatedAirSpeed;
    out.thrusters.clear();
    for (PartModule* m : v->FindPartModulesImplementing([](PartModule& pm) { return dynamic_cast<IThrustProvider*>(&pm) != nullptr; })) {
        auto* t = dynamic_cast<IThrustProvider*>(m);
        out.thrusters.push_back({t->GetCurrentThrust(), t->GetEngineType()});
    }
    return true;
}

}  // namespace

// FlightCameraFX.cs:175
void FlightCameraFX::LateUpdate() {
    if (host_ == nullptr) return;
    CameraShakeVessel v;
    if (!(env.activeVessel ? env.activeVessel(v) : ReadShakeVessel(v))) return;  // !FlightGlobals.ready
    const bool map = env.mapEnabled && env.mapEnabled();
    if (map || v.dead) {
        GForce->amplitude = 0.0f;
        GroundRoll->amplitude = 0.0f;
        AtmoFlight->amplitude = 0.0f;
        EngineVibration->amplitude = 0.0f;
        return;
    }
    const float g = Mathf::Pow(rangeGForceMagnitude.GetInverseLerp(static_cast<float>(v.geeForce)), fxGforce.slope);
    const float gForceScalar = Mathf::Clamp01(f32store(fx(g) + fx(v.gThresh)));
    GForce->amplitude = fxGforce.amplitude.GetLerp(gForceScalar);
    GForce->frequency = fxGforce.frequency.GetLerp(gForceScalar);
    const float groundRollScalar =
        v.landedOrSplashed
            ? Mathf::Pow(rangeGroundRollSpeed.GetInverseLerp(static_cast<float>(v.horizontalSrfSpeed)), fxGroundRoll.slope)
            : 0.0f;
    GroundRoll->amplitude = fxGroundRoll.amplitude.GetLerp(groundRollScalar);
    GroundRoll->frequency = fxGroundRoll.frequency.GetLerp(groundRollScalar);
    const float atmo = v.flying ? Mathf::Pow(rangeAtmosFlightIAS.GetInverseLerp(static_cast<float>(v.indicatedAirSpeed)), fxAtmoFlight.slope)
                                : f32store(0.0f + fx(v.presThresh));
    const float atmoFlightScalar = Mathf::Clamp01(atmo);
    AtmoFlight->amplitude = fxAtmoFlight.amplitude.GetLerp(atmoFlightScalar);
    AtmoFlight->frequency = fxAtmoFlight.frequency.GetLerp(atmoFlightScalar);
    if (v.thrusters.empty()) {
        EngineVibration->amplitude = 0.0f;
        return;
    }
    float totalThrust = 0.0f;
    for (size_t i = v.thrusters.size(); i-- > 0;)
        totalThrust = f32store(fx(totalThrust) + fx(v.thrusters[i].thrust) * fx(engineVibrations.GetVibration(v.thrusters[i].type)));
    const float thrustScalar = Mathf::Pow(rangeEngineVibrationThrust.GetInverseLerp(totalThrust), fxEngineVibration.slope);
    EngineVibration->amplitude = fxEngineVibration.amplitude.GetLerp(thrustScalar);
    EngineVibration->frequency = fxEngineVibration.frequency.GetLerp(thrustScalar);
}

// ---- AerodynamicsFX (the camera's part) ------------------------------------------------------------------------------------------
namespace {

constexpr double kP0 = 8000000.0;  // AerodynamicsFX.cs: p0

bool ReadAeroVessel(AeroCameraVessel& out) {
    const Vessel* v = FlightGlobals::ActiveVessel;
    if (v == nullptr) return false;
    out.ready = true;
    out.dead = v->state == Vessel::State::DEAD;
    out.atmDensity = v->atmDensity;
    out.packed = v->packed;
    out.speed = v->speed;
    out.mach = v->mach;
    out.velocity = v->srf_velocity.ToVector3f();
    out.up = v->vesselTransform.up();
    return true;
}

}  // namespace

AerodynamicsFXCamera::AerodynamicsFXCamera() : cameraFXmach(kCameraFXmach), cameraFXreentry(kCameraFXreentry) {}

// as the OnDestroy of AerodynamicsFX (AerodynamicsFX.cs:64)
AerodynamicsFXCamera::~AerodynamicsFXCamera() {
    if (CameraFX::Instance != nullptr && machCameraFX) CameraFX::Instance->FX.RemoveFX(machCameraFX.get());
}

// AerodynamicsFX.cs:55
void AerodynamicsFXCamera::Awake() {
    const Views views = Views::FlightExternal | Views::FlightInternal;
    machCameraFX = std::make_unique<Wobble>("MachFX", 0.0f, 30.0f, WobbleModes::All, views, static_cast<float>(instanceID),
                                            cameraFXmach.rotFactor, cameraFXmach.linFactor);
    reentryCameraFX = std::make_unique<Wobble>("ReentryFX", 0.0f, 30.0f, WobbleModes::All, views, static_cast<float>(instanceID),
                                               cameraFXreentry.rotFactor, cameraFXreentry.linFactor);
}

// AerodynamicsFX.cs:75
void AerodynamicsFXCamera::Start() {
    // OnSettingsUpdate (AerodynamicsFX.cs:100)
    densityCutoffMultiplier = std::ceil(1.0 / PhysicsGlobals::AeroFXDensityFadeStart());
    if (CameraFX::Instance != nullptr && machCameraFX) CameraFX::Instance->FX.AddFX(machCameraFX.get());
}

// AerodynamicsFX.cs:102
void AerodynamicsFXCamera::Update() {
    AeroCameraVessel v;
    const bool has = activeVessel ? activeVessel(v) : ReadAeroVessel(v);
    vessel_ = v;
    if (has && v.ready && !v.dead && v.atmDensity > 0.0 && !v.packed) {
        airDensity = v.atmDensity;
        densityFactor = v.atmDensity;
        const double fadeStart = PhysicsGlobals::AeroFXDensityFadeStart();
        if (densityFactor < fadeStart) densityFactor = UtilMath::Lerp(0.0, densityFactor, densityFactor * densityCutoffMultiplier);
        densityFactor = dotnet::Math::Pow(densityFactor, PhysicsGlobals::AeroFXDensityExponent1()) * PhysicsGlobals::AeroFXDensityScalar1() +
                        dotnet::Math::Pow(densityFactor, PhysicsGlobals::AeroFXDensityExponent2()) * PhysicsGlobals::AeroFXDensityScalar2();
        velocity = v.velocity;  // AerodynamicsFX.cs:111-115
        if (velocity.sqrMagnitude() < 9.9999994E-11f) velocity = v.up;
        airSpeed = v.speed;
        machNumber = static_cast<float>(v.mach);
        state = Mathf::InverseLerp(PhysicsGlobals::AeroFXStartThermalFX(), PhysicsGlobals::AeroFXFullThermalFX(), machNumber);
    } else {
        densityFactor = 0.0;
        airSpeed = 0.0;
        state = 0.0f;
        machNumber = 0.0f;
    }
}

// AerodynamicsFX.cs:134
void AerodynamicsFXCamera::LateUpdate() {
    if (densityFactor * airSpeed > 0.0) {
        velocity = velocity.normalized();
        heatFlux = 0.5 * densityFactor * dotnet::Math::Pow(airSpeed, PhysicsGlobals::AeroFXVelocityExponent());
        FxScalar = static_cast<float>(dotnet::Math::Min(1.0, (heatFlux - kP0) / (5.0 * kP0)));
        state = Mathf::Clamp01(state);
        if (state < 1.0f) {
            const float num = static_cast<float>(airDensity);
            const float start = PhysicsGlobals::AeroFXMachFXFadeStart(), end = PhysicsGlobals::AeroFXMachFXFadeEnd();
            if (num < start) {
                float a = 0.0f;
                if (num > end) a = f32store((fx(end) - fx(num)) / (fx(end) - fx(start)));
                FxScalar = f32store(fx(FxScalar) * fx(Mathf::Lerp(a, 1.0f, state)));
            }
        }
    } else {
        FxScalar = 0.0f;
    }
    const bool map = mapEnabled && mapEnabled();
    const bool active = FxScalar > 0.0f && !map && !vessel_.dead;
    if (machCameraFX) {
        if (active) {
            // the Mach wobble's amplitude takes the re-entry slope (AerodynamicsFX.cs, KSP's own)
            machCameraFX->amplitude = Mathf::Lerp(cameraFXmach.amplitude.min, cameraFXmach.amplitude.max,
                                                  Mathf::Pow(f32store(fx(FxScalar) * fx(state)), cameraFXreentry.slope));
            machCameraFX->frequency = Mathf::Lerp(cameraFXmach.frequency.min, cameraFXmach.frequency.max,
                                                  Mathf::Pow(f32store(fx(FxScalar) * fx(state)), cameraFXmach.slope));
        } else {
            machCameraFX->amplitude = 0.0f;
        }
    }
    if (reentryCameraFX) {
        if (active) {
            const float x = f32store(fx(FxScalar) * fx(f32store(1.0f - fx(state))));
            reentryCameraFX->amplitude = Mathf::Lerp(cameraFXreentry.amplitude.min, cameraFXreentry.amplitude.max,
                                                     Mathf::Pow(x, cameraFXreentry.slope));
            reentryCameraFX->frequency = Mathf::Lerp(cameraFXreentry.frequency.min, cameraFXreentry.frequency.max,
                                                     Mathf::Pow(x, cameraFXreentry.slope));
        } else {
            reentryCameraFX->amplitude = 0.0f;
        }
    }
}

}  // namespace ksp::cameras
