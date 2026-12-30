// C ABI v2, "space" domain (include/kspcore/kspcore_space.h, WP-38e)
#include <cmath>

#include "capi_internal.hpp"
#include "../host/career_host.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/space_object_colliders.hpp"
#include "ksp/modules/space_object_prefabs.hpp"
#include "ksp/parts/part.hpp"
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

namespace {

// the generated body of the loaded part with the snapshot id
const ksp::SpaceObjectBody* BodyOf(uint32_t partId) {
    using namespace ksp;
    if (!HighLogic::LoadedSceneIsFlight) return nullptr;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr || !v->loaded) continue;
        for (Part* p : v->parts)
            if (p != nullptr && p->fields.flightID == partId) return host::SpaceObjectBodyOf(*p);
    }
    return nullptr;
}

static_assert(sizeof(ksp::Vector3f) == 3 * sizeof(float) && sizeof(ksp::Vector2f) == 2 * sizeof(float) && sizeof(int) == sizeof(int32_t),
              "mesh arrays are handed out as they are");
const float* Floats(const std::vector<ksp::Vector3f>& v) { return v.empty() ? nullptr : &v.front().x; }

}  // namespace

extern "C" int kspcore_space_object_mesh_get(kspcore_sim* sim, uint32_t part_id, kspcore_space_object_mesh* out) {
    return Guard("kspcore_space_object_mesh_get", 0, [&] {
        using namespace ksp;
        const SpaceObjectBody* b = sim != nullptr && out != nullptr ? BodyOf(part_id) : nullptr;
        if (b == nullptr) return 0;
        const SpaceObjectMaterial* m = FindSpaceObjectMaterial(b->material);
        kspcore_space_object_mesh o{};
        o.struct_size = sizeof o;
        o.comet = b->comet ? 1 : 0;
        o.seed = b->seed;
        o.secondary = b->secondary ? 1 : 0;
        o.radius = b->radius;
        o.volume = b->volume;
        o.highest_point = b->highestPoint;
        for (int i = 0; i < 4; ++i) o.emissive[i] = b->emissive[i];
        o.vertex_count = static_cast<uint32_t>(b->visual.vertices.size());
        o.triangle_count = static_cast<uint32_t>(b->visual.triangles.size() / 3);
        o.positions = Floats(b->visual.vertices);
        o.normals = Floats(b->visual.normals);
        o.uv = b->visual.uv.empty() ? nullptr : &b->visual.uv.front().x;
        o.indices = b->visual.triangles.data();
        o.material = b->material.c_str();
        o.shader = m != nullptr ? m->shader.c_str() : "";
        o.texture_count = m != nullptr ? static_cast<uint32_t>(m->textures.size()) : 0;
        o.value_count = m != nullptr ? static_cast<uint32_t>(m->floats.size() + m->colors.size()) : 0;
        o.collider_count = static_cast<uint32_t>(b->solids.size());
        *out = o;
        return 1;
    });
}

extern "C" int kspcore_space_object_collider_get(kspcore_sim* sim, uint32_t part_id, uint32_t index, kspcore_space_object_collider* out) {
    return Guard("kspcore_space_object_collider_get", 0, [&] {
        const ksp::SpaceObjectBody* b = sim != nullptr && out != nullptr ? BodyOf(part_id) : nullptr;
        if (b == nullptr || index >= b->solids.size()) return 0;
        const ksp::SpaceObjectSolid& s = b->solids[index];
        kspcore_space_object_collider o{};
        o.struct_size = sizeof o;
        o.vertex_count = static_cast<uint32_t>(s.vertices.size());
        o.triangle_count = static_cast<uint32_t>(s.triangles.size() / 3);
        o.positions = Floats(s.vertices);
        o.normals = Floats(s.normals);
        o.indices = s.triangles.data();
        *out = o;
        return 1;
    });
}

extern "C" int kspcore_space_object_texture_get(kspcore_sim* sim, uint32_t part_id, uint32_t index, kspcore_space_object_texture* out) {
    return Guard("kspcore_space_object_texture_get", 0, [&] {
        const ksp::SpaceObjectBody* b = sim != nullptr && out != nullptr ? BodyOf(part_id) : nullptr;
        const ksp::SpaceObjectMaterial* m = b != nullptr ? ksp::FindSpaceObjectMaterial(b->material) : nullptr;
        if (m == nullptr || index >= m->textures.size()) return 0;
        const ksp::SpaceObjectMaterial::Texture& t = m->textures[index];
        kspcore_space_object_texture o{};
        o.struct_size = sizeof o;
        o.property = t.property.c_str();
        o.texture = t.name.c_str();
        for (int i = 0; i < 2; ++i) o.scale[i] = t.scale[i], o.offset[i] = t.offset[i];
        *out = o;
        return 1;
    });
}

extern "C" int kspcore_space_object_value_get(kspcore_sim* sim, uint32_t part_id, uint32_t index, kspcore_space_object_value* out) {
    return Guard("kspcore_space_object_value_get", 0, [&] {
        const ksp::SpaceObjectBody* b = sim != nullptr && out != nullptr ? BodyOf(part_id) : nullptr;
        const ksp::SpaceObjectMaterial* m = b != nullptr ? ksp::FindSpaceObjectMaterial(b->material) : nullptr;
        if (m == nullptr || index >= m->floats.size() + m->colors.size()) return 0;
        const bool color = index >= m->floats.size();
        const ksp::SpaceObjectMaterial::Number& n = color ? m->colors[index - m->floats.size()] : m->floats[index];
        kspcore_space_object_value o{};
        o.struct_size = sizeof o;
        o.is_color = color ? 1 : 0;
        o.name = n.name.c_str();
        for (int i = 0; i < 4; ++i) o.value[i] = n.value[i];
        *out = o;
        return 1;
    });
}
