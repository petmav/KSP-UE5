// WP-UE-65: hosts the flight's aerodynamic effect state and the engines' ground effect (ksp/fx/air_fx.hpp) and builds the views of
// kspcore_fx_air.h. Reads the game only: no state of the physics is written.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ksp/fx/air_fx.hpp"
#include "ksp/unity/quaternion.hpp"
#include "kspcore/kspcore_fx_air.h"

namespace ksp {
class Part;
namespace cameras {
class AerodynamicsFXCamera;
}
}  // namespace ksp

namespace ksp::host {

class PartTransforms;

class AirFxHost {
public:
    struct Env {
        std::function<bool(const Vector3f&, const Vector3f&, float, fx_air::SurfaceRayHit&)> airSurfaceRay;
        // the world pose of a PadFXReceiver by its GameObject (scenery object `src`); false = not in this scene
        std::function<bool(int64_t, Vector3f&, Quaternionf&)> padPose;
    };
    AirFxHost(PartTransforms& transforms, Env env);

    void Update();  // ModuleSurfaceFX.Update of the loaded parts
    void LateUpdate(const cameras::AerodynamicsFXCamera& aero, bool mapEnabled, double realtime);

    // builds the views; `centre` is the dominant body's position (the snapshot's positions are relative to it)
    void Collect(const cameras::AerodynamicsFXCamera& aero, const Vector3d& centre);

    const kspcore_fx_aero& Aero() const { return aeroView_; }
    const kspcore_fx_ground& Ground() const { return groundView_; }

private:
    struct Hosted {
        fx_air::SurfaceModule state;
        bool seen = false;
    };
    PartTransforms& transforms_;
    Env env_;
    fx_air::AeroFxState aero_;
    fx_air::SurfaceFxSystem surface_;
    std::map<std::pair<uint32_t, uint32_t>, Hosted> modules_;  // (flightID, module index)
    kspcore_fx_aero aeroView_{};
    std::vector<kspcore_fx_surface> surfaces_;
    std::vector<kspcore_fx_pad> pads_;
    kspcore_fx_ground groundView_{};
};

}  // namespace ksp::host
