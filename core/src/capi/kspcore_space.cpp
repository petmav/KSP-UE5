// C ABI v2, "space" domain (include/kspcore/kspcore_space.h, WP-38e)
#include <cmath>

#include "capi_internal.hpp"
#include "../host/career_host.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/modules/comet_vessel.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_space.h"

using kspcore_capi::Guard;

extern "C" int kspcore_space_comets(const kspcore_sim* sim, kspcore_comet_state* out, int capacity) {
    return Guard("kspcore_space_comets", 0, [&] {
        using namespace ksp;
        if (sim == nullptr || !HighLogic::LoadedSceneHasPlanetarium() || Planetarium::fetch == nullptr || Planetarium::fetch->Sun == nullptr) return 0;
        int count = 0;
        for (Vessel* v : FlightGlobals::Vessels) {
            if (v == nullptr || v->comet == nullptr || v->orbitDriver == nullptr) continue;
            if (out != nullptr && count < capacity) {
                CometVessel& c = *v->comet;
                kspcore_comet_state s{};
                s.struct_size = sizeof s;
                s.vessel_id = static_cast<int32_t>(v->persistentId);
                s.known = v->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::StateVectors) ? 1 : 0;
                s.radius = c.Get<float>("radius");
                if (c.vfxRatioSet()) {
                    s.vfx_ratio = c.vfxRatio();
                    s.coma_width = c.Get<float>("comaWidth");
                    s.tail_width = c.Get<float>("tailWidth");
                    s.tail_length = c.Get<float>("tailLength");
                    s.ion_tail_width = c.Get<float>("ionTailWidth");
                }
                // CometVFXController.cs:308-316
                const Vector3d d = v->GetWorldPos3D() - Planetarium::fetch->Sun->position;
                const double length = ksp::dotnet::Math::Sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                const Vector3d direction = length > 0.0 ? d / length : Vector3d(0.0, 0.0, 0.0);
                const Vector3d up = Vector3d::Cross(direction, v->orbitDriver->orbit->GetFrameVel().xzy());
                s.tail_direction[0] = direction.x, s.tail_direction[1] = direction.y, s.tail_direction[2] = direction.z;
                s.tail_up[0] = up.x, s.tail_up[1] = up.y, s.tail_up[2] = up.z;
                out[count] = s;
            }
            ++count;
        }
        return count;
    });
}

extern "C" int kspcore_space_message_count(const kspcore_sim* sim) {
    return Guard("kspcore_space_message_count", 0, [&] {
        return sim == nullptr || !sim->host ? 0 : static_cast<int>(sim->host->Career().Messages().size());
    });
}

extern "C" int kspcore_space_message_get(const kspcore_sim* sim, int index, kspcore_space_message* out) {
    return Guard("kspcore_space_message_get", 0, [&] {
        if (sim == nullptr || !sim->host || out == nullptr || index < 0) return 0;
        const auto& messages = sim->host->Career().Messages();
        if (index >= static_cast<int>(messages.size())) return 0;
        const ksp::host::CareerMessage& m = messages[static_cast<size_t>(index)];
        out->struct_size = sizeof *out;
        out->serial = m.serial;
        out->title = m.title.c_str();
        out->text = m.text.c_str();
        return 1;
    });
}
