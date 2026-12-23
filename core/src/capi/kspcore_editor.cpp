// WP-41a: the C ABI of the editor scene (include/kspcore/kspcore_editor.h) over ksp::host::GameHost.
#include "kspcore/kspcore_editor.h"

#include <cstring>
#include <stdexcept>

#include "capi_internal.hpp"

using kspcore_capi::Guard;
using kspcore_capi::SetError;

namespace {

ksp::host::GameHost* Host(kspcore_sim* sim, const char* where) {
    if (sim != nullptr && sim->host) return sim->host.get();
    SetError(where, sim == nullptr ? "sim is NULL" : "the sim has no game yet (kspcore_game_new / kspcore_game_load)");
    return nullptr;
}

// f(host) -> int; the host's own failures return 0 and leave their text in Error()
template <class F>
int Call(kspcore_sim* sim, const char* where, F&& f) {
    return Guard(where, 0, [&]() -> int {
        ksp::host::GameHost* h = Host(sim, where);
        if (h == nullptr) return 0;
        const int r = f(*h);
        if (r == 0) kspcore_capi::LastError() = h->Error();
        return r;
    });
}

template <class F>
size_t List(kspcore_sim* sim, const char* where, F&& f) {
    return Guard(where, static_cast<size_t>(0), [&]() -> size_t {
        ksp::host::GameHost* h = Host(sim, where);
        if (h == nullptr) return 0;
        size_t n = 0;
        if (!f(*h, n)) {
            kspcore_capi::LastError() = h->Error();
            return 0;
        }
        return n;
    });
}

template <class T>
void CopyOut(const T& value, T* out) {  // the first out->struct_size bytes (kspcore_game.h, rule 3)
    const uint32_t n = out->struct_size != 0 && out->struct_size < sizeof(T) ? out->struct_size : static_cast<uint32_t>(sizeof(T));
    std::memcpy(out, &value, n);
    out->struct_size = n;
}
template <class T>
T CopyIn(const T* in) {
    T v{};
    const uint32_t n = in->struct_size != 0 && in->struct_size < sizeof(T) ? in->struct_size : static_cast<uint32_t>(sizeof(T));
    std::memcpy(&v, in, n);
    return v;
}
const char* Str(const char* s) { return s != nullptr ? s : ""; }

}  // namespace

extern "C" {

int kspcore_editor_open(kspcore_sim* sim, int facility, int startup, const char* craft_path) {
    return Call(sim, "kspcore_editor_open", [&](ksp::host::GameHost& h) { return h.EditorOpen(facility, startup, Str(craft_path)); });
}
int kspcore_editor_revert(kspcore_sim* sim) { return Call(sim, "kspcore_editor_revert", [](ksp::host::GameHost& h) { return h.EditorRevert(); }); }
int kspcore_editor_can_revert(kspcore_sim* sim, int* facility) {
    return Guard("kspcore_editor_can_revert", 0, [&]() -> int {
        int f = 0;
        const int r = sim != nullptr && sim->host ? sim->host->EditorCanRevert(f) : 0;
        if (facility != nullptr) *facility = f;
        return r;
    });
}
int kspcore_editor_exit(kspcore_sim* sim, int discard) {
    return Call(sim, "kspcore_editor_exit", [&](ksp::host::GameHost& h) { return h.EditorExit(discard != 0); });
}
int kspcore_editor_new_ship(kspcore_sim* sim, int discard) {
    return Call(sim, "kspcore_editor_new_ship", [&](ksp::host::GameHost& h) { return h.EditorNewShip(discard != 0); });
}
int kspcore_editor_load_craft(kspcore_sim* sim, const char* craft_path, int merge) {
    return Call(sim, "kspcore_editor_load_craft", [&](ksp::host::GameHost& h) { return h.EditorLoadCraft(Str(craft_path), merge != 0); });
}
int kspcore_editor_save(kspcore_sim* sim, int overwrite) {
    return Call(sim, "kspcore_editor_save", [&](ksp::host::GameHost& h) { return h.EditorSave(overwrite != 0); });
}
const char* kspcore_editor_saved_path(kspcore_sim* sim) {
    return Guard("kspcore_editor_saved_path", "", [&]() -> const char* { return sim != nullptr && sim->host ? sim->host->EditorSavedPath() : ""; });
}
size_t kspcore_editor_crafts(kspcore_sim* sim, int facility, const kspcore_craft_file** out) {
    return List(sim, "kspcore_editor_crafts", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorCrafts(facility, out, n); });
}

int kspcore_editor_set_camera(kspcore_sim* sim, const double position[3], const float rotation[4], float vertical_fov, float near_clip) {
    return Call(sim, "kspcore_editor_set_camera", [&](ksp::host::GameHost& h) {
        if (position == nullptr || rotation == nullptr) throw std::invalid_argument("position / rotation is NULL");
        return h.EditorSetCamera(position, rotation, vertical_fov, near_clip);
    });
}
int kspcore_editor_set_scene_values(kspcore_sim* sim, const kspcore_editor_scene_values* values) {
    return Call(sim, "kspcore_editor_set_scene_values", [&](ksp::host::GameHost& h) {
        if (values == nullptr) throw std::invalid_argument("values is NULL");
        return h.EditorSetSceneValues(CopyIn(values));
    });
}
int kspcore_editor_get(kspcore_sim* sim, kspcore_editor_view* out) {
    return Guard("kspcore_editor_get", 0, [&]() -> int {
        if (out == nullptr) throw std::invalid_argument("out is NULL");
        kspcore_editor_view none{};
        none.struct_size = sizeof(none);
        const kspcore_editor_view* v = sim != nullptr && sim->host ? sim->host->EditorView() : nullptr;
        CopyOut(v != nullptr ? *v : none, out);
        return v != nullptr ? 1 : 0;
    });
}

size_t kspcore_editor_categories(kspcore_sim* sim, int group, const kspcore_editor_category** out) {
    return List(sim, "kspcore_editor_categories", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorCategories(group, out, n); });
}
size_t kspcore_editor_parts(kspcore_sim* sim, const kspcore_editor_part_query* query, const kspcore_editor_part_info** out,
                            const kspcore_editor_part_resource_info** resources) {
    return List(sim, "kspcore_editor_parts", [&](ksp::host::GameHost& h, size_t& n) {
        if (query == nullptr) throw std::invalid_argument("query is NULL");
        return h.EditorParts(CopyIn(query), out, resources, n);
    });
}

size_t kspcore_editor_crew(kspcore_sim* sim, const kspcore_editor_seat** out) {
    return List(sim, "kspcore_editor_crew", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorCrew(out, n); });
}
size_t kspcore_editor_crew_available(kspcore_sim* sim, const kspcore_editor_kerbal** out) {
    return List(sim, "kspcore_editor_crew_available", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorCrewAvailable(out, n); });
}
int kspcore_editor_crew_assign(kspcore_sim* sim, uint32_t part_id, int seat, const char* kerbal) {
    return Call(sim, "kspcore_editor_crew_assign", [&](ksp::host::GameHost& h) { return h.EditorCrewAssign(part_id, seat, Str(kerbal)); });
}
int kspcore_editor_crew_action(kspcore_sim* sim, int action) {
    return Call(sim, "kspcore_editor_crew_action", [&](ksp::host::GameHost& h) { return h.EditorCrewAction(action); });
}

size_t kspcore_editor_report(kspcore_sim* sim, const kspcore_editor_concern** out) {
    return List(sim, "kspcore_editor_report", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorReport(out, n); });
}

int kspcore_editor_launch(kspcore_sim* sim, const char* site) {
    return Call(sim, "kspcore_editor_launch", [&](ksp::host::GameHost& h) { return h.EditorLaunch(Str(site)); });
}
int kspcore_editor_check_get(kspcore_sim* sim, kspcore_editor_check* out) {
    return Guard("kspcore_editor_check_get", 0, [&]() -> int {
        if (out == nullptr) throw std::invalid_argument("out is NULL");
        kspcore_editor_check v{};
        v.struct_size = sizeof(v);
        const bool waits = sim != nullptr && sim->host && sim->host->EditorCheckGet(v);
        CopyOut(v, out);
        return waits ? 1 : 0;
    });
}
int kspcore_editor_check_answer(kspcore_sim* sim, int proceed) {
    return Call(sim, "kspcore_editor_check_answer", [&](ksp::host::GameHost& h) { return h.EditorCheckAnswer(proceed != 0); });
}

// ---- WP-40d
size_t kspcore_editor_action_groups(kspcore_sim* sim, const kspcore_editor_action_group** out) {
    return List(sim, "kspcore_editor_action_groups", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorActionGroups(out, n); });
}
size_t kspcore_editor_group_actions(kspcore_sim* sim, int set, const kspcore_editor_action_item** out) {
    return List(sim, "kspcore_editor_group_actions", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorGroupActions(set, out, n); });
}
size_t kspcore_editor_part_actions(kspcore_sim* sim, const kspcore_editor_action_item** out) {
    return List(sim, "kspcore_editor_part_actions", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorPartActions(out, n); });
}
size_t kspcore_editor_actions_of_part(kspcore_sim* sim, uint32_t part_id, const kspcore_editor_action_item** out) {
    return List(sim, "kspcore_editor_actions_of_part", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorActionsOfPart(part_id, out, n); });
}
size_t kspcore_editor_part_variants(kspcore_sim* sim, uint32_t part_id, const kspcore_editor_variant** out) {
    return List(sim, "kspcore_editor_part_variants", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorPartVariants(part_id, out, n); });
}
size_t kspcore_editor_part_options(kspcore_sim* sim, uint32_t part_id, const kspcore_editor_part_option** out) {
    return List(sim, "kspcore_editor_part_options", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorPartOptions(part_id, out, n); });
}
size_t kspcore_editor_subassemblies(kspcore_sim* sim, const kspcore_craft_file** out) {
    return List(sim, "kspcore_editor_subassemblies", [&](ksp::host::GameHost& h, size_t& n) { return h.EditorSubassemblies(out, n); });
}
int kspcore_editor_action_panel_get(kspcore_sim* sim, kspcore_editor_action_panel* out) {
    return Call(sim, "kspcore_editor_action_panel_get", [&](ksp::host::GameHost& h) {
        if (out == nullptr) throw std::invalid_argument("out is NULL");
        kspcore_editor_action_panel panel{};
        if (!h.EditorActionPanel(panel)) return false;
        CopyOut(panel, out);
        return true;
    });
}
int kspcore_editor_subassembly_save(kspcore_sim* sim, const char* name, const char* description, int overwrite) {
    return Call(sim, "kspcore_editor_subassembly_save", [&](ksp::host::GameHost& h) {
        if (name == nullptr) throw std::invalid_argument("name is NULL");
        return h.EditorSubassemblySave(name, description != nullptr ? description : "", overwrite != 0);
    });
}
int kspcore_editor_subassembly_load(kspcore_sim* sim, const char* path) {
    return Call(sim, "kspcore_editor_subassembly_load", [&](ksp::host::GameHost& h) {
        if (path == nullptr) throw std::invalid_argument("path is NULL");
        return h.EditorSubassemblyLoad(path);
    });
}
int kspcore_editor_subassembly_delete(kspcore_sim* sim, const char* path) {
    return Call(sim, "kspcore_editor_subassembly_delete", [&](ksp::host::GameHost& h) {
        if (path == nullptr) throw std::invalid_argument("path is NULL");
        return h.EditorSubassemblyDelete(path);
    });
}

}  // extern "C"
