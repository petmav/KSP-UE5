// WP-48a: see ksp/host/lamps_host.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/host/lamps_host.hpp"

#include <algorithm>
#include <cstdlib>

#include "ksp/host/part_model_host.hpp"
#include "ksp/host/part_window.hpp"
#include "ksp/modules/lighting_modules.hpp"
#include "ksp/parts/part.hpp"

namespace ksp::host {

namespace {

// a part without one of the three modules has no entries, and gets no model for the sake of this list
bool HasLighting(Part& p) {
    for (size_t i = 0; i < p.Modules().Count(); ++i) {
        const PartModule& m = *p.Modules().GetModule(i);
        if (m.IsA("ModuleLight") || m.IsA("ModuleColorChanger") || m.IsA("ModuleStatusLight")) return true;
    }
    return false;
}

void Put(float (&out)[4], const Color& c) { out[0] = c.r, out[1] = c.g, out[2] = c.b, out[3] = c.a; }

}  // namespace

void ListLamps(const std::vector<LampPart>& parts, PartModelHost& models, LampLists& out) {
    out.lamps.clear();
    out.colors.clear();
    out.text.clear();
    const auto keep = [&out](const std::string& s) { return out.text.emplace_back(s).c_str(); };
    for (const LampPart& entry : parts) {
        if (entry.part == nullptr || !HasLighting(*entry.part)) continue;
        const PartModel& model = models.ModelOf(*entry.part);
        if (!model.Valid()) continue;
        for (const LampState& l : model.Visuals().lamps) {
            if (!l.controlled) continue;
            kspcore_lamp e{};
            e.struct_size = sizeof(kspcore_lamp);
            e.part_id = entry.id;
            e.node = l.node;
            e.flags = (l.on ? KSPCORE_LAMP_ON : 0u) | (l.enabled ? KSPCORE_LAMP_ENABLED : 0u);
            e.type = l.type;
            Put(e.color, l.color);
            e.intensity = l.intensity;
            e.range = l.range;
            e.spot_angle = l.spotAngle;
            e.transform_name = keep(model.Rig().At(l.node).name);
            out.lamps.push_back(e);
        }
        for (const MaterialColor& c : model.Visuals().colors) {
            kspcore_material_color e{};
            e.struct_size = sizeof(kspcore_material_color);
            e.part_id = entry.id;
            e.node = c.node;
            e.flags = c.block ? KSPCORE_MATERIAL_COLOR_BLOCK : 0u;
            Put(e.color, c.color);
            e.transform_name = keep(model.Rig().At(c.node).name);
            e.property = keep(c.property);
            out.colors.push_back(e);
        }
    }
    // WP-UE-62: the glows of the parts' animations (their material curves), for every part that has a model
    std::vector<MaterialColor> glow;
    for (const LampPart& entry : parts) {
        if (entry.part == nullptr || !entry.part->model || !entry.part->model->Valid()) continue;
        glow.clear();
        entry.part->model->AnimatedColors(glow);
        for (const MaterialColor& c : glow) {
            kspcore_material_color e{};
            e.struct_size = sizeof(kspcore_material_color);
            e.part_id = entry.id;
            e.node = c.node;
            Put(e.color, c.color);
            e.transform_name = keep(entry.part->model->Rig().At(c.node).name);
            e.property = keep(c.property);
            out.colors.push_back(e);
        }
    }
}

bool SetPartColor(Part& p, int moduleIndex, const char* rgb) {
    if (rgb == nullptr || moduleIndex < 0 || moduleIndex >= static_cast<int>(p.Modules().Count())) return false;
    PartModule& m = *p.Modules().GetModule(static_cast<size_t>(moduleIndex));
    const BaseField* f = m.Fields()["colorChanger"];
    if (dynamic_cast<ModuleLight*>(&m) == nullptr || !m.isEnabled || f == nullptr || !CanActivateField(*f, p)) return false;
    float v[3];
    const char* from = rgb;
    for (float& c : v) {
        char* end = nullptr;
        c = std::strtof(from, &end);
        if (end == from) return false;
        c = std::clamp(c, 0.0f, 1.0f);
        from = *end == ',' ? end + 1 : end;
    }
    const Color color{v[0], v[1], v[2]};  // :130 color.a = 1
    static_cast<ModuleLight&>(m).OnColorChanged(color);
    for (Part* other : p.symmetryCounterparts) {  // :135 every module's OnColorChanged; of the ported ones only ModuleLight has one
        if (other == nullptr) continue;
        for (size_t i = 0; i < other->Modules().Count(); ++i)
            if (auto* l = dynamic_cast<ModuleLight*>(other->Modules().GetModule(i))) l->OnColorChanged(color);
    }
    return true;
}

}  // namespace ksp::host
