// WP-34a: the interiors in the game host and the C ABI's records (interior_host.hpp).
#include "interior_host.hpp"

#include <cstdio>

#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_frame.h"

namespace ksp::host {

namespace {

void Vec(float* o, const Vector3f& v) {
    o[0] = v.x;
    o[1] = v.y;
    o[2] = v.z;
}
void Quat(float* o, const Quaternionf& q) {
    o[0] = q.x;
    o[1] = q.y;
    o[2] = q.z;
    o[3] = q.w;
}
template <class T>
T Make() {
    T t{};
    t.struct_size = sizeof(T);
    return t;
}

}  // namespace

InteriorHost::InteriorHost(const GameDatabase& db) {
    system.library.Compile(db);
    CameraManager::env.setCameraIVA = [this] { return system.SetCameraIVA(); };
    CameraManager::env.nextCameraIVA = [this] { system.NextCameraIVA(); };
    CameraManager::env.leaveInterior = [this] { system.LeaveInterior(); };
}

InteriorHost::~InteriorHost() {
    CameraManager::env.setCameraIVA = nullptr;
    CameraManager::env.nextCameraIVA = nullptr;
    CameraManager::env.leaveInterior = nullptr;
}

std::vector<interior::InternalModel*> InteriorHost::Listed() const {
    std::vector<interior::InternalModel*> out;
    if (const Vessel* v = FlightGlobals::ActiveVessel)
        for (Part* p : v->parts)
            if (interior::InternalModel* m = interior::InteriorSystem::ModelOf(*p)) out.push_back(m);
    return out;
}

void InteriorHost::Update(float unscaledDeltaTime) {
    realTime_ += unscaledDeltaTime;
    system.Update(static_cast<float>(realTime_));
}

bool InteriorHost::Command(const kspcore_command& c) {
    if (c.kind < KSPCORE_CMD_IVA_OPEN || c.kind > 249) return false;
    CameraManager* cm = CameraManager::Instance;
    switch (c.kind) {
        case KSPCORE_CMD_IVA_OPEN: system.Request(); break;
        case KSPCORE_CMD_IVA_CLOSE: system.Close(); break;
        case KSPCORE_CMD_IVA_CAMERA: {
            if (cm == nullptr) break;
            if (c.text == nullptr) {
                if (!system.InInterior() || cm->currentCameraMode == CameraManager::CameraMode::Internal) system.SetCameraIVA();
                break;
            }
            if (!system.requested()) system.Request();
            Vessel* v = FlightGlobals::ActiveVessel;
            if (v == nullptr) break;
            for (const auto& k : v->GetVesselCrew())
                if (k && k->name().value_or(std::string()) == c.text) {
                    system.SetCameraIVA(k, true);
                    break;
                }
            break;
        }
        case KSPCORE_CMD_IVA_NEXT:
            if (cm != nullptr && cm->currentCameraMode == CameraManager::CameraMode::IVA) system.NextCameraIVA();
            break;
        case KSPCORE_CMD_IVA_EXIT:
            if (cm != nullptr && system.InInterior()) cm->SetCameraFlight();
            break;
        case KSPCORE_CMD_IVA_BUTTON: {
            const std::vector<interior::InternalModel*> models = Listed();
            const int model = c.i0 / 1000, index = c.i0 % 1000;
            if (c.i0 < 0 || model >= static_cast<int>(models.size()) || index >= static_cast<int>(models[static_cast<size_t>(model)]->buttons.size()))
                break;
            interior::InternalButton& b = *models[static_cast<size_t>(model)]->buttons[static_cast<size_t>(index)];
            // the colliders take the mouse only while an interior camera looks at them
            if (!system.InInterior()) break;
            if (c.i1 == KSPCORE_IVA_BUTTON_DOWN) b.MouseDown(realTime_);
            if (c.i1 == KSPCORE_IVA_BUTTON_UP) b.MouseUp(realTime_);
            if (c.i1 == KSPCORE_IVA_BUTTON_DRAG) b.MouseDrag(static_cast<float>(c.d0), static_cast<float>(c.d1));
            break;
        }
        case KSPCORE_CMD_IVA_EYE: {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (c.text == nullptr || std::sscanf(c.text, "%f,%f,%f", &x, &y, &z) != 3) break;
            if (c.i0 == 1) {
                system.eyeInitialPosFemale = Vector3f(x, y, z);
            } else {
                system.eyeInitialPos = Vector3f(x, y, z);
                system.eyeInitialPosFemale.reset();
            }
            break;
        }
        case KSPCORE_CMD_IVA_CAMERA_LIMITS: {
            float v[8];
            if (c.text != nullptr && std::sscanf(c.text, "%f,%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8) {
                interior::InternalCamera& k = system.camera;
                k.minZoom = v[0];
                k.baseZoom = v[1];
                k.maxZoom = v[2];
                k.modZoom = v[3];
                k.minPitch = v[4];
                k.maxPitch = v[5];
                k.maxRot = v[6];
                k.initialZoom = v[7];
            }
            break;
        }
        case KSPCORE_CMD_IVA_CAMERA_FOV:
            if (c.d0 > 0.0) system.camera.SetFOV(static_cast<float>(c.d0));
            break;
        default: log::Warning("[KspHost.Interior] unknown command " + std::to_string(c.kind)); break;
    }
    return true;
}

void InteriorHost::State(kspcore_interior_state& out) {
    stateText_.clear();
    out = Make<kspcore_interior_state>();
    const CameraManager* cm = CameraManager::Instance;
    out.requested = system.requested() ? 1 : 0;
    out.camera_mode = cm != nullptr ? static_cast<int32_t>(cm->currentCameraMode) : 0;
    const Part* part = system.activePart();
    out.active_part_id = part != nullptr ? part->fields.flightID : 0u;
    const auto kerbal = system.activeKerbal();
    const bool iva = cm != nullptr && cm->currentCameraMode == CameraManager::CameraMode::IVA && kerbal != nullptr;
    out.kerbal = Keep(stateText_, iva ? kerbal->name().value_or(std::string()) : std::string());
    out.kerbal_index = iva ? system.activeKerbalIndex() : -1;
    interior::Pose pose;
    out.camera_valid = system.CameraPose(pose) ? 1 : 0;
    if (out.camera_valid != 0) {
        Vec(out.camera_position, pose.position);
        Quat(out.camera_rotation, pose.rotation);
        out.camera_fov = system.camera.currentFoV;
        out.near_clip = 0.1f;
    }
}

const std::vector<kspcore_interior_model>& InteriorHost::Models() {
    models_.clear();
    modelText_.clear();
    for (interior::InternalModel* m : Listed()) {
        auto o = Make<kspcore_interior_model>();
        o.part_id = m->part->fields.flightID;
        o.name = Keep(modelText_, m->internalName);
        Vec(o.position, m->root.position);
        Quat(o.rotation, m->root.rotation);
        Vec(o.scale, m->root.scale);
        const interior::Node* holder = nullptr;
        for (const auto& c : m->root.children)
            if (c->name == "model" && holder == nullptr) holder = c.get();
        Vec(o.model_position, holder != nullptr ? holder->position : Vector3f());
        Vec(o.model_scale, holder != nullptr ? holder->scale : Vector3f(1.0f, 1.0f, 1.0f));
        o.visible = m->visible ? 1 : 0;
        o.has_model_data = m->hasModelData ? 1 : 0;
        models_.push_back(o);
    }
    return models_;
}

const std::vector<kspcore_interior_mesh>& InteriorHost::Meshes() {
    meshes_.clear();
    meshText_.clear();
    const std::vector<interior::InternalModel*> list = Listed();
    for (size_t i = 0; i < list.size(); ++i) {
        const auto add = [&](int prop, const std::vector<interior::ModelEntry>& entries) {
            for (const interior::ModelEntry& e : entries) {
                auto o = Make<kspcore_interior_mesh>();
                o.model = static_cast<int32_t>(i);
                o.prop = prop;
                o.url = Keep(meshText_, e.url);
                o.parent = Keep(meshText_, e.parent);
                Vec(o.position, e.position);
                Quat(o.rotation, e.rotation);
                Vec(o.scale, e.scale);
                std::string swaps;
                for (const std::string& t : e.textures) swaps += (swaps.empty() ? "" : ";") + t;
                o.textures = Keep(meshText_, swaps);
                meshes_.push_back(o);
            }
        };
        add(-1, list[i]->entries);
        for (const auto& p : list[i]->props)
            if (p->hasModel) add(p->propID, p->entries);
    }
    return meshes_;
}

const std::vector<kspcore_interior_prop>& InteriorHost::Props() {
    props_.clear();
    propText_.clear();
    const std::vector<interior::InternalModel*> list = Listed();
    for (size_t i = 0; i < list.size(); ++i)
        for (const auto& p : list[i]->props) {
            auto o = Make<kspcore_interior_prop>();
            o.model = static_cast<int32_t>(i);
            o.prop = p->propID;
            o.name = Keep(propText_, p->propName);
            o.has_model = p->hasModel ? 1 : 0;
            Vec(o.position, p->node->position);
            Quat(o.rotation, p->node->rotation);
            Vec(o.scale, p->node->scale);
            o.has_model_data = p->hasModelData ? 1 : 0;
            props_.push_back(o);
        }
    return props_;
}

const std::vector<kspcore_interior_seat>& InteriorHost::Seats() {
    seats_.clear();
    seatText_.clear();
    const std::vector<interior::InternalModel*> list = Listed();
    for (size_t i = 0; i < list.size(); ++i)
        for (size_t k = 0; k < list[i]->seats.size(); ++k) {
            const interior::InternalSeat& s = *list[i]->seats[k];
            auto o = Make<kspcore_interior_seat>();
            o.model = static_cast<int32_t>(i);
            o.seat = static_cast<int32_t>(k);
            o.prop = s.prop->propID;
            o.transform = Keep(seatText_, s.seatTransformName);
            o.display_name = Keep(seatText_, s.displayName);
            o.portrait_camera = Keep(seatText_, s.portraitCameraName);
            o.crew = Keep(seatText_, s.crew ? s.crew->name().value_or(std::string()) : std::string());
            o.spawned = s.spawned ? 1 : 0;
            o.allow_helmet = s.allowCrewHelmet ? 1 : 0;
            Vec(o.kerbal_offset, s.kerbalOffset);
            Vec(o.kerbal_scale, s.kerbalScale);
            Vec(o.kerbal_eye_offset, s.kerbalEyeOffset);
            Vec(o.portrait_offset, s.portraitOffset);
            if (s.crew) {
                o.female = s.crew->gender() == ProtoCrewMember::Gender::Female ? 1 : 0;
                o.veteran = s.crew->veteran ? 1 : 0;
                o.suit = static_cast<int32_t>(s.crew->suit());
            }
            seats_.push_back(o);
        }
    return seats_;
}

const std::vector<kspcore_interior_output>& InteriorHost::Outputs() {
    outputs_.clear();
    outputText_.clear();
    const std::vector<interior::InternalModel*> list = Listed();
    for (size_t i = 0; i < list.size(); ++i)
        for (const auto& p : list[i]->props)
            for (const auto& m : p->modules)
                for (const interior::Output& s : m->outputs) {
                    auto o = Make<kspcore_interior_output>();
                    o.model = static_cast<int32_t>(i);
                    o.prop = p->propID;
                    o.kind = static_cast<int32_t>(s.kind);
                    o.target = Keep(outputText_, s.target);
                    o.base = Keep(outputText_, s.base);
                    for (int c = 0; c < 4; ++c) o.v[c] = s.v[c];
                    o.value = s.value;
                    o.active = s.active ? 1 : 0;
                    o.text = Keep(outputText_, s.text);
                    o.font = Keep(outputText_, s.font);
                    o.align = Keep(outputText_, s.align);
                    o.wrapping = s.wrapping ? 1 : 0;
                    outputs_.push_back(o);
                }
    return outputs_;
}

const std::vector<kspcore_interior_button>& InteriorHost::Buttons() {
    buttons_.clear();
    buttonText_.clear();
    const std::vector<interior::InternalModel*> list = Listed();
    for (size_t i = 0; i < list.size(); ++i)
        for (size_t k = 0; k < list[i]->buttons.size(); ++k) {
            const interior::InternalButton& b = *list[i]->buttons[k];
            auto o = Make<kspcore_interior_button>();
            o.id = static_cast<int32_t>(i * 1000 + k);
            o.model = static_cast<int32_t>(i);
            o.prop = b.owner != nullptr ? b.owner->prop->propID : -1;
            o.target = Keep(buttonText_, b.node->name);
            o.taps = (b.onTap || b.onDown) ? 1 : 0;
            o.double_taps = b.onDoubleTap ? 1 : 0;
            o.drags = b.onDrag ? 1 : 0;
            o.has_box = b.node->hasBox ? 1 : 0;
            Vec(o.box_center, b.node->boxCenter);
            Vec(o.box_size, b.node->boxSize);
            buttons_.push_back(o);
        }
    return buttons_;
}

}  // namespace ksp::host
