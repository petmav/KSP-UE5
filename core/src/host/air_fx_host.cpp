// WP-UE-65: see air_fx_host.hpp.
#include "air_fx_host.hpp"

#include <cstring>

#include "ksp/cameras/camera_fx.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/engines/engine_interfaces.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/part_forces.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/vessel/vessel.hpp"
#include "part_transforms.hpp"

namespace ksp::host {
namespace {

void Store(const Vector3f& v, float (&out)[3]) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

}  // namespace

AirFxHost::AirFxHost(PartTransforms& transforms, Env env) : transforms_(transforms), env_(std::move(env)) {
    aeroView_.struct_size = sizeof(kspcore_fx_aero);
    groundView_.struct_size = sizeof(kspcore_fx_ground);
}

void AirFxHost::Update() {
    for (auto& [key, h] : modules_) h.seen = false;
    for (size_t i = 0; i < FlightGlobals::Vessels.size(); ++i) {
        Vessel* v = FlightGlobals::Vessels[i];
        if (v == nullptr || !v->loaded || v->state == Vessel::State::DEAD || v->mainBody() == nullptr) continue;
        for (Part* p : v->parts) {
            if (p == nullptr || !p->fields.started) continue;
            for (size_t k = 0; k < p->Modules().Count(); ++k) {
                PartModule& m = *p->Modules().GetModule(k);
                if (m.ClassName() != "ModuleSurfaceFX") continue;
                Hosted& h = modules_[{p->fields.flightID, static_cast<uint32_t>(k)}];
                h.seen = true;
                if (!GameSettings::SURFACE_FX) continue;  // ModuleSurfaceFX.cs:94
                fx_air::SurfaceInput in;
                in.fxMax = m.Get<float>("fxMax");
                in.maxDistance = m.Get<float>("maxDistance");
                in.falloff = m.Get<float>("falloff");
                const int engine = m.Get<int>("thrustProviderModuleIndex");
                if (engine >= 0 && engine < static_cast<int>(p->Modules().Count()))
                    if (auto* t = dynamic_cast<IThrustProvider*>(p->Modules().GetModule(static_cast<size_t>(engine)))) {
                        in.hasEngine = true;
                        in.currentThrust = t->GetCurrentThrust();
                        in.maxThrust = t->GetMaxThrust();
                    }
                const std::string name = m.Get<std::string>("thrustTransformName");
                PartTransform trf = p->partTransform;
                if (!name.empty()) {
                    PartTransform local;
                    bool readable = false;
                    if (!transforms_.Find(*p, name, local, readable)) continue;  // no model: nothing to aim the ray with
                    trf = physics::ChildTransform(p->partTransform, local);
                }
                in.position = trf.position;
                in.forward = trf.forward();
                in.ocean = v->mainBody()->ocean;
                in.upAxis = v->upAxis;
                in.bodyPosition = v->mainBody()->position;
                in.bodyRadius = v->mainBody()->Radius;
                in.airSurfaceRay = env_.airSurfaceRay;
                surface_.Update(h.state, in);
            }
        }
    }
    // a part that is gone: ModuleSurfaceFX.OnDestroy
    for (auto it = modules_.begin(); it != modules_.end();) {
        if (it->second.seen) {
            ++it;
        } else {
            surface_.Destroy(it->second.state);
            it = modules_.erase(it);
        }
    }
}

void AirFxHost::LateUpdate(const cameras::AerodynamicsFXCamera& aero, bool mapEnabled, double realtime) {
    fx_air::AeroFxInput in;
    in.FxScalar = aero.FxScalar;
    in.state = aero.state;
    in.velocity = aero.velocity;
    in.detailLevel = GameSettings::AERO_FX_QUALITY;
    in.mapEnabled = mapEnabled;
    in.thermalColorsDebug = PhysicsGlobals::ThermalColorsDebug();
    in.ambienceVolume = GameSettings::AMBIENCE_VOLUME;
    fx_air::UpdateAeroFx(in, aero_);

    const Vessel* active = FlightGlobals::ActiveVessel;
    const Vector3d up = active != nullptr ? active->upAxis : Vector3d(0.0, 1.0, 0.0);
    surface_.LateUpdate(realtime, up, [](const fx_air::SurfaceModule&) {
        // leadSource.part.vessel.mainBody.atmosphere: the loaded vessels stand about the same body
        const Vessel* v = FlightGlobals::ActiveVessel;
        return v != nullptr && v->mainBody() != nullptr && v->mainBody()->atmosphere;
    });
}

void AirFxHost::Collect(const cameras::AerodynamicsFXCamera& aero, const Vector3d& centre) {
    const auto relative = [&centre](const Vector3f& v, double (&out)[3]) {
        const Vector3d r = Vector3d(v) - centre;
        out[0] = r.x;
        out[1] = r.y;
        out[2] = r.z;
    };
    kspcore_fx_aero& a = aeroView_;
    a.flags = (aero_.flames ? KSPCORE_FX_AERO_FLAMES : 0u) | (aero_.light ? KSPCORE_FX_AERO_LIGHT : 0u) |
              (aero_.noise ? KSPCORE_FX_AERO_NOISE : 0u);
    a.fx_scalar = aero.FxScalar;
    a.state = aero.state;
    a.shader_lod = aero_.shaderLOD;
    Store(aero_.effectDirection, a.direction);
    std::memcpy(a.color, aero_.color, sizeof a.color);
    a.length = aero_.length;
    a.edge_fade = aero_.edgeFade;
    a.falloff1 = aero_.falloff1;
    a.falloff2 = aero_.falloff2;
    a.falloff3 = aero_.falloff3;
    a.intensity = aero_.shaderIntensity;
    a.wobble = aero_.wobble;
    a.obliqueness = fx_air::kFxCameraObliqueness;
    a.texture_speed = fx_air::kFxCameraTextureSpeed;
    a.texture_scale = fx_air::kFxCameraTextureScale;
    std::memcpy(a.light_color, aero_.lightColor, sizeof a.light_color);
    a.light_intensity = aero_.lightIntensity;
    a.volume = aero_.volume;
    a.pitch = aero_.pitch;

    surfaces_.clear();
    for (const auto& f : surface_.Instances()) {
        kspcore_fx_surface s{};
        s.struct_size = sizeof s;
        s.id = f->id;
        s.kind = f->kind == fx_air::SurfaceType::Water ? KSPCORE_FX_SURFACE_WATER : KSPCORE_FX_SURFACE_TERRAIN;
        s.flags = (f->playing ? KSPCORE_FX_SURFACE_PLAYING : 0u) | (f->emitting ? KSPCORE_FX_SURFACE_EMITTING : 0u) |
                  (f->atmosphere ? KSPCORE_FX_SURFACE_ATMOSPHERE : 0u);
        s.fx_scale = f->fxScale;
        s.start_alpha = f->startAlpha;
        relative(f->position, s.position);
        Store(f->forward, s.forward);
        Store(f->up, s.up);
        Store(f->Vsrf, s.push);
        surfaces_.push_back(s);
    }
    pads_.clear();
    for (const auto& p : surface_.Pads()) {
        kspcore_fx_pad s{};
        s.struct_size = sizeof s;
        s.receiver = static_cast<int32_t>(p.receiver);
        s.flags = (p.playing ? KSPCORE_FX_SURFACE_PLAYING : 0u) | (p.emitting ? KSPCORE_FX_SURFACE_EMITTING : 0u);
        s.fx_scale = p.shownScale;
        s.start_alpha = p.startAlpha;
        Vector3f position;
        Quaternionf rotation = Quaternionf::identity();
        if (!env_.padPose || !env_.padPose(p.receiver, position, rotation)) continue;
        relative(position, s.position);
        s.rotation[0] = rotation.x;
        s.rotation[1] = rotation.y;
        s.rotation[2] = rotation.z;
        s.rotation[3] = rotation.w;
        pads_.push_back(s);
    }
    groundView_.surfaces = surfaces_.data();
    groundView_.surface_count = static_cast<uint32_t>(surfaces_.size());
    groundView_.pads = pads_.data();
    groundView_.pad_count = static_cast<uint32_t>(pads_.size());
}

}  // namespace ksp::host
