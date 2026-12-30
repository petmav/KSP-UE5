// WP-UE-65: AerodynamicsFX (the drawn part), ModuleSurfaceFX, SurfaceFX, LaunchPadFX. Float arithmetic follows the Mono rule.
#include "ksp/fx/air_fx.hpp"

#include <algorithm>

#include "ksp/dotnet/mono_float.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::fx_air {
namespace {

// GetLerp is Mathf.Lerp of the pair (MinMaxFloat.cs, line 11).
float GetLerp(const float (&m)[2], float t) { return Mathf::Lerp(m[0], m[1], t); }

// Color.Lerp: t clamped, a + (b - a) * t per component
void ColorLerp(const float (&a)[4], const float (&b)[4], float t, float (&out)[4]) {
    t = Mathf::Clamp01(t);
    for (int i = 0; i < 4; ++i) out[i] = f32store(fx(a[i]) + (fx(b[i]) - fx(a[i])) * fx(t));
}

// Mathf.Lerp of the two states' MinMaxFloat
float Blend(const float (&c)[2], const float (&r)[2], float scalar, float state) {
    return Mathf::Lerp(GetLerp(c, scalar), GetLerp(r, scalar), state);
}

void BlendColor(float scalar, float state, float (&out)[4]) {
    float a[4], b[4];
    ColorLerp(kCondensation.colorMin, kCondensation.colorMax, scalar, a);  // MinMaxColor.cs:11
    ColorLerp(kReentryHeat.colorMin, kReentryHeat.colorMax, scalar, b);
    ColorLerp(a, b, state, out);
}

bool IsZero(const Vector3f& v) { return v.sqrMagnitude() < 9.9999994E-11f; }  // Vector3 ==

}  // namespace

// AerodynamicsFX.cs:134 LateUpdate, from `if ((bool)fxCamera)` on
void UpdateAeroFx(const AeroFxInput& in, AeroFxState& out) {
    const AeroStatePrefab& c = kCondensation;
    const AeroStatePrefab& r = kReentryHeat;
    const float s = in.FxScalar, state = in.state;
    const bool on = s > 0.0f && !in.mapEnabled;
    out.flames = on && in.detailLevel > 0 && !in.thermalColorsDebug;
    out.light = on;
    out.noise = on;
    if (out.flames) {
        // FXCamera.ReplacementShaders has three entries
        out.shaderLOD = Mathf::Min(3 - in.detailLevel, 3 - 1);
        out.effectDirection = Vector3f(-in.velocity.x, -in.velocity.y, -in.velocity.z);
        BlendColor(s, state, out.color);
        out.color[3] = 1.0f;
        out.length = Blend(c.length, r.length, s, state);
        out.edgeFade = Blend(c.edgeFade, r.edgeFade, s, state);
        out.falloff1 = Blend(c.falloff1, r.falloff1, s, state);
        out.falloff2 = Blend(c.falloff2, r.falloff2, s, state);
        out.falloff3 = Blend(c.falloff3, r.falloff3, s, state);
        out.intensity = Blend(c.intensity, r.intensity, s, state);
        out.wobble = Blend(c.wobble, r.wobble, s, state);
        // FXCamera.OnPreRender clamps shaderLOD to the array, then _FXColor.a
        const int lod = Mathf::Clamp(out.shaderLOD, 0, 2);
        out.shaderLOD = lod;
        out.shaderIntensity = f32store(fx(out.intensity) * static_cast<float>(lod + 1));
    }
    if (out.light) {
        BlendColor(s, state, out.lightColor);
        out.lightIntensity = Blend(c.lightPower, r.lightPower, s, state);
    }
    if (out.noise) {
        out.volume = Blend(c.airspeedNoiseVolume, r.airspeedNoiseVolume, s, state);
        out.volume = f32store(fx(out.volume) * fx(in.ambienceVolume));
        out.pitch = Blend(c.airspeedNoisePitch, r.airspeedNoisePitch, s, state);
    }
}

// SurfaceFX.cs:67
SurfaceFxInstance* SurfaceFxSystem::FindNearestFX(const SurfaceModule& src, const Vector3f& wPos) {
    SurfaceFxInstance* result = nullptr;
    const float mergeThreshold = 5.0f;
    for (size_t i = fxs_.size(); i-- > 0;) {
        SurfaceFxInstance& f = *fxs_[i];
        if (f.leadSource != &src && (f.position - wPos).sqrMagnitude() < mergeThreshold) result = &f;
    }
    return result;
}

// SurfaceFX.cs:106
void SurfaceFxSystem::AddSource(SurfaceFxInstance& fx, SurfaceModule& src) {
    if (fx.sources.empty()) fx.leadSource = &src;
    if (std::find(fx.sources.begin(), fx.sources.end(), &src) == fx.sources.end()) fx.sources.push_back(&src);
}

// SurfaceFX.cs:115
void SurfaceFxSystem::RemoveSource(SurfaceFxInstance& fx, SurfaceModule& src) {
    const auto it = std::find(fx.sources.begin(), fx.sources.end(), &src);
    if (it != fx.sources.end()) fx.sources.erase(it);
    if (&src == fx.leadSource) fx.leadSource = fx.sources.empty() ? nullptr : fx.sources.front();
}

// ModuleSurfaceFX.cs:206
SurfaceFxInstance* SurfaceFxSystem::GetSurfaceFX(SurfaceModule& m, SurfaceFxInstance* sFX, SurfaceType prefab, const Vector3f& wPos) {
    SurfaceFxInstance* surfaceFX = FindNearestFX(m, wPos);
    if (surfaceFX != nullptr) {
        if (sFX == nullptr) return surfaceFX;
        if (sFX->fxScale < surfaceFX->fxScale) return surfaceFX;
        return sFX;
    }
    if (sFX != nullptr && sFX->leadSource == &m && sFX->kind == prefab) return sFX;
    auto made = std::make_unique<SurfaceFxInstance>();  // Instantiate: at the prefab's position, the origin
    made->id = nextId_++;
    made->kind = prefab;
    fxs_.push_back(std::move(made));
    return fxs_.back().get();
}

SurfaceFxSystem::Pad& SurfaceFxSystem::PadOf(int64_t receiver) {
    for (Pad& p : pads_)
        if (p.receiver == receiver) return p;
    Pad p;
    p.receiver = receiver;
    for (const PadFxPrefab& prefab : kPadFx)
        if (prefab.gameObject == receiver) p.maxFX = prefab.maxFX;
    pads_.push_back(p);
    return pads_.back();
}

// ModuleSurfaceFX.cs:90 Update, :171 UpdateSrfFX (the callers test LoadedSceneIsFlight and SURFACE_FX)
void SurfaceFxSystem::Update(SurfaceModule& m, const SurfaceInput& in) {
    // IThrustProvider.GetCurrentThrust() / GetMaxThrust() * fxMax
    m.fxScale = in.hasEngine ? f32store(fx(in.currentThrust) / fx(in.maxThrust) * fx(in.fxMax)) : 0.0f;
    // FlightGlobals.cs:1471: Vector3d.Distance(position, body.position) - body.Radius
    const auto altitude = [&in](const Vector3f& p) { return (Vector3d(p) - in.bodyPosition).magnitude() - in.bodyRadius; };
    if (m.fxScale > 0.0f && (!in.ocean || altitude(in.position) > 0.0)) {
        SurfaceRayHit h;
        const bool raycastHit = in.airSurfaceRay && in.airSurfaceRay(in.position, in.forward, in.maxDistance, h);
        float num = 0.0f, altitudeAtPos = 0.0f;
        const Vector3f up = in.upAxis.ToVector3f();
        // FlightGlobals.cs:1476 GetSqrAltitude
        if (raycastHit && (Vector3d(h.point) - in.bodyPosition).sqrMagnitude() - in.bodyRadius * in.bodyRadius >= 0.0) {
            m.lastHit = h;
            if (h.launchpadFxTag) {
                m.hit = SurfaceType::Launchpad;
            } else if (h.wheelPistonTag) {
                m.hit = SurfaceType::None;
                m.Vsrf = Vector3f::zero();
                m.ScaledFX = 0.0f;
            } else {
                m.hit = SurfaceType::Terrain;
            }
            m.point = h.point;
            m.normal = h.normal;
            m.distance = h.distance;
        } else if (in.ocean && (num = Vector3f::Dot(in.forward, (-in.upAxis).ToVector3f())) > 0.0f &&
                   (altitudeAtPos = static_cast<float>(altitude(in.position))) < in.maxDistance && altitudeAtPos > 0.0f) {
            m.normal = up;
            m.distance = f32store(fx(altitudeAtPos) / fx(num));
            m.point = in.position + in.forward * m.distance;
            m.hit = SurfaceType::Water;
        } else {
            m.hit = SurfaceType::None;
        }
        m.scaledDistance = Mathf::Pow(f32store(1.0f - fx(m.distance) / fx(in.maxDistance)), in.falloff);
        m.ScaledFX = f32store(fx(m.fxScale) * fx(m.scaledDistance));
        m.rDir = m.point - in.position;
        m.Vsrf = Vector3f::ProjectOnPlane(m.rDir, m.normal).normalized() * m.fxScale;
    } else {
        m.hit = SurfaceType::None;
        m.Vsrf = Vector3f::zero();
        m.ScaledFX = 0.0f;
    }

    SurfaceFxInstance* srfFXnext = nullptr;
    switch (m.hit) {
        case SurfaceType::Terrain:
        case SurfaceType::Water:
            srfFXnext = GetSurfaceFX(m, m.srfFX, m.hit, m.point);
            m.padFX = -1;
            break;
        case SurfaceType::Launchpad:
            if (m.padFX < 0) m.padFX = m.lastHit.padReceiver;
            break;
        default:
            m.padFX = -1;
            break;
    }
    if (srfFXnext != m.srfFX) {
        if (m.srfFX != nullptr) RemoveSource(*m.srfFX, m);
        if (srfFXnext != nullptr) AddSource(*srfFXnext, m);
        m.srfFX = srfFXnext;
    }
    if (m.padFX >= 0) {
        Pad& pad = PadOf(m.padFX);  // LaunchPadFX.cs:38 AddFX
        pad.totalFX = Mathf::Clamp(f32store(fx(pad.totalFX) + fx(m.ScaledFX)), 0.0f, pad.maxFX);
        pad.fxScale = f32store(fx(pad.totalFX) / fx(pad.maxFX));
    }
}

// OnDestroy of ModuleSurfaceFX (line 230 of the file).
void SurfaceFxSystem::Destroy(SurfaceModule& m) {
    if (m.srfFX != nullptr) RemoveSource(*m.srfFX, m);
    m.srfFX = nullptr;
}

// SurfaceFX.cs:146 LateUpdate, LaunchPadFX.cs:44 LateUpdate
void SurfaceFxSystem::LateUpdate(double now, const Vector3d& activeUpAxis,
                                 const std::function<bool(const SurfaceModule&)>& atmosphere) {
    for (size_t i = 0; i < fxs_.size();) {
        SurfaceFxInstance& f = *fxs_[i];
        if (!f.started) {  // SurfaceFX.cs:128 Start
            f.upAxis = activeUpAxis.ToVector3f();
            f.Vsrf = Vector3f::zero();
            f.started = true;
        }
        const bool water = f.kind == SurfaceType::Water;
        const float pushScale = water ? kWaterFXPushScale : kSurfaceFXPushScale;
        const float linger = water ? kWaterFXLinger : kSurfaceFXLinger;
        f.fxScale = 0.0f;
        for (size_t k = f.sources.size(); k-- > 0;) {
            f.lastUpdate = now;
            f.fxScale = Mathf::Clamp01(f32store(fx(f.fxScale) + fx(f.sources[k]->ScaledFX)));
        }
        if (!f.sources.empty()) {
            f.atmosphere = atmosphere(*f.leadSource);
            Vector3f barycenter;
            if (f.sources.size() > 1) {
                // SurfaceFX.cs:261 GetWeightedAvgVector
                const auto average = [&f](Vector3f SurfaceModule::*v) {
                    Vector3f sum = Vector3f::zero();
                    float weight = 0.0f;
                    for (size_t k = f.sources.size(); k-- > 0;) {
                        const float w = f.sources[k]->ScaledFX;
                        sum = sum + f.sources[k]->*v * w;
                        weight = f32store(fx(weight) + fx(w));
                    }
                    return weight != 0.0f ? sum / weight : sum;
                };
                barycenter = average(&SurfaceModule::point);
                f.upAxis = average(&SurfaceModule::normal);
                f.Vsrf = average(&SurfaceModule::Vsrf) * pushScale;
            } else {
                barycenter = f.leadSource->point;
                f.upAxis = f.leadSource->normal;
                f.Vsrf = f.leadSource->Vsrf;
            }
            f.position = barycenter;
            // Quaternion.LookRotation(Vsrf, upAxis): a zero forward keeps the identity's
            if (!IsZero(f.Vsrf)) {
                f.forward = f.Vsrf.normalized();
                f.up = f.upAxis;
            } else {
                f.forward = Vector3f::forward();
                f.up = Vector3f::up();
            }
        }
        if (now > f.lastUpdate + linger) {  // Terminate
            for (SurfaceModule* m : f.sources) m->srfFX = nullptr;
            fxs_.erase(fxs_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        if (f.fxScale > 0.0f) {
            f.playing = true;
            f.emitting = true;
            f.startAlpha = Mathf::Lerp(0.0f, 0.5f, f.fxScale);
        } else {
            f.emitting = false;
        }
        ++i;
    }
    for (Pad& p : pads_) {
        p.shownScale = p.fxScale;
        if (p.fxScale > 0.0f) {
            p.playing = true;
            p.emitting = true;
            p.startAlpha = Mathf::Lerp(0.0f, 0.5f, p.fxScale);
        }
        if (p.fxScale == 0.0f) p.emitting = false;
        p.totalFX = 0.0f;
        p.fxScale = 0.0f;
    }
}

void SurfaceFxSystem::Clear() {
    fxs_.clear();
    pads_.clear();
}

}  // namespace ksp::fx_air
