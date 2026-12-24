// C ABI v2, "light" domain (include/kspcore/kspcore_light.h, WP-UE-11e): gathers the game state DynamicAmbientLight.cs and Sun.cs
// read and hands it to ksp::host::ComputeAmbient / ComputeSunLight. Every entry point catches all C++ exceptions.
#include <cstring>
#include <stdexcept>

#include "capi_internal.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/scene_light.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_light.h"

namespace {

using kspcore_capi::Guard;
using kspcore_capi::SetError;

std::array<float, 3> Floats(const ksp::Vector3d& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

}  // namespace

extern "C" {

int kspcore_scene_light_get(kspcore_sim* sim, const kspcore_light_config* config, kspcore_scene_light* out) {
    return Guard("kspcore_scene_light_get", 0, [&]() -> int {
        using ksp::FlightGlobals;
        if (sim == nullptr || !sim->host) {
            SetError("kspcore_scene_light_get", sim == nullptr ? "sim is NULL" : "no game");
            return 0;
        }
        if (config == nullptr || out == nullptr) throw std::invalid_argument("config or out is NULL");
        if (config->struct_size < sizeof(kspcore_light_config)) throw std::invalid_argument("config->struct_size is too small");
        const uint32_t callerSize = out->struct_size;
        if (callerSize < sizeof(uint32_t)) throw std::invalid_argument("out->struct_size is not set");

        ksp::host::GameHost& host = *sim->host;
        const kspcore_snapshot_view& snap = host.Snapshot();
        const int scene = host.CurrentScene();
        const bool known = scene >= 0 && scene < KSPCORE_LIGHT_SCENES;
        const bool flight = scene == KSPCORE_SCENE_FLIGHT;
        const bool map = flight && snap.camera.map_valid != 0;
        const bool ready = flight && FlightGlobals::ready && FlightGlobals::ActiveVessel != nullptr;
        const ksp::CelestialBody* body = flight ? FlightGlobals::currentMainBody : nullptr;

        ksp::host::AmbientInputs a;
        for (int i = 0; i < 3; ++i) {
            a.vacuumAmbient[i] = config->vacuum_ambient[i];
            a.sceneAmbient[i] = known && (config->scene_ambient_mask & (1u << scene)) != 0 ? config->scene_ambient[scene][i] : 0.0f;
        }
        a.disableDynamicAmbient = config->disable_dynamic_ambient != 0;
        a.flightGlobalsReady = ready && body != nullptr;
        a.mapEnabled = map;
        a.editorScene = scene == KSPCORE_SCENE_EDITOR;
        if (a.flightGlobalsReady) {
            a.atmosphericAmbient = {body->atmosphericAmbientColor.r, body->atmosphericAmbientColor.g, body->atmosphericAmbientColor.b};
            a.staticPressurekPa = FlightGlobals::ship_stP();
            a.seaLevelPressurekPa = body->GetPressure(0.0);
        }
        a.boostFactor = ksp::GameSettings::AMBIENTLIGHT_BOOSTFACTOR;
        a.boostFactorMapOnly = ksp::GameSettings::AMBIENTLIGHT_BOOSTFACTOR_MAPONLY;
        a.boostFactorEditorOnly = ksp::GameSettings::AMBIENTLIGHT_BOOSTFACTOR_EDITONLY;
        const ksp::host::AmbientResult ambient = ksp::host::ComputeAmbient(a);

        ksp::host::SunInputs s;
        s.intensity = config->sun_intensity;
        s.fadeStart = config->sun_fade_start;
        s.fadeEnd = config->sun_fade_end;
        ksp::CelestialBody* sun = ksp::Planetarium::fetch != nullptr ? ksp::Planetarium::fetch->Sun : nullptr;
        ksp::CelestialBody* main = FlightGlobals::currentMainBody;
        if (flight && snap.camera.valid != 0 && main != nullptr && sun != nullptr && main != sun) {
            const ksp::Vector3d camera =
                main->position + ksp::Vector3d(snap.camera.position[0], snap.camera.position[1], snap.camera.position[2]);
            s.hasMainBody = true;
            s.bodyRadius = main->Radius;
            s.targetAltitude = FlightGlobals::getAltitudeAtPos(camera, main);
            s.upAxis = Floats(FlightGlobals::getUpAxis(camera));
            s.sunForward = Floats((camera - sun->position).normalized());
        }
        const ksp::host::SunResult light = ksp::host::ComputeSunLight(s);

        kspcore_scene_light r{};
        r.source = static_cast<int32_t>(ambient.source);
        for (int i = 0; i < 3; ++i) {
            r.ambient[i] = ambient.ambient[i];
            r.sun_colour[i] = config->sun_colour[i];
        }
        r.pressure_fraction = ambient.pressureFraction;
        r.sun_intensity = light.intensity;
        r.sun_scaled_intensity = config->sun_intensity;
        r.sun_local_time = light.localTime;
        r.sun_fade = light.fade;
        r.sun_shadow_strength = config->sun_shadow_strength;
        // the struct_size rule: the fields that fit in the caller's struct
        const size_t n = callerSize < sizeof r ? callerSize : sizeof r;
        std::memcpy(out, &r, n);
        out->struct_size = static_cast<uint32_t>(n);
        return 1;
    });
}

}  // extern "C"
