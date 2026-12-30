// C ABI v2, "variants" domain (include/kspcore/kspcore_variants.h, WP-UE-62). Every entry point catches all C++ exceptions.
// The values are those of PartVariant (PartVariant.cs) and PartMaterialInfo (PartMaterialInfo.cs) as the config loader keeps them.
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "capi_internal.hpp"
#include "ksp/config/parse_extensions.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/parts/part.hpp"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_variants.h"

namespace {

using kspcore_capi::Guard;

struct Look {
    std::string name;
    bool isDefault = false;
    std::deque<std::string> text;  // what the structs point into
    std::vector<kspcore_variant_command> commands;
    std::vector<kspcore_variant_object> objects;
    const char* Keep(const std::string& s) { return text.emplace_back(s).c_str(); }
};

// PartMaterialInfo.cs:119 Load: the value's names for the shader properties
std::string PropertyOf(const std::string& key) {
    if (key == "backColor") return "_BackColor";
    if (key == "backTextureURL") return "_BackTex";
    if (key == "color") return "_Color";
    if (key == "mainTextureURL") return "_MainTex";
    return key;
}

// PartMaterialInfo.cs:119 Load and the command's constructor (PartMaterialInfo.cs:31): colour, else number, else texture url
void AddTextureNode(Look& look, const ksp::ConfigNode& node) {
    std::string material, shader;
    std::vector<std::pair<std::string, std::string>> values;
    for (const auto& v : node.values()) {
        if (v.name == "shader") shader = v.value;
        else if (v.name == "materialName") material = v.value;
        else values.emplace_back(PropertyOf(v.name), v.value);
    }
    const char* m = look.Keep(material);
    const char* s = look.Keep(shader);
    for (const auto& [property, value] : values) {
        kspcore_variant_command c{};
        c.struct_size = sizeof(c);
        c.material = m;
        c.shader = s;
        c.property = look.Keep(property);
        c.url = "";
        ksp::Color color;
        float number = 0.0f;
        if (!value.empty() && value[0] == '#' && ksp::ColorUtility::TryParseHtmlString(value, color)) {
            c.kind = KSPCORE_VARIANT_COLOR;
            c.value[0] = color.r, c.value[1] = color.g, c.value[2] = color.b, c.value[3] = color.a;
        } else if (ksp::dotnet::TryParseSingle(value, number)) {
            c.kind = KSPCORE_VARIANT_FLOAT;
            c.value[0] = number;
        } else {
            c.kind = KSPCORE_VARIANT_TEXTURE;
            c.url = look.Keep(value);
        }
        look.commands.push_back(c);
    }
    if (values.empty() && !shader.empty()) {
        kspcore_variant_command c{};
        c.struct_size = sizeof(c);
        c.kind = KSPCORE_VARIANT_SHADER;
        c.material = m;
        c.shader = s;
        c.property = "";
        c.url = "";
        look.commands.push_back(c);
    }
}

ksp::ModulePartVariants* VariantsOf(ksp::Part& part) {
    for (size_t i = 0; i < part.Modules().Count(); ++i)
        if (auto* v = dynamic_cast<ksp::ModulePartVariants*>(part.Modules().GetModule(i))) return v->variantListNull ? nullptr : v;
    return nullptr;
}

// the looks of a part type, built from its prefab at the first call
const std::deque<Look>* LooksOf(uint32_t modelId) {
    static std::map<uint32_t, std::deque<Look>>& looks = *new std::map<uint32_t, std::deque<Look>>;  // the pointers live as long as the process
    const auto found = looks.find(modelId);
    if (found != looks.end()) return &found->second;
    ksp::Part* prefab = ksp::host::GameProcess::Prefab(modelId);
    ksp::ModulePartVariants* module = prefab != nullptr ? VariantsOf(*prefab) : nullptr;
    if (module == nullptr) return nullptr;
    std::deque<Look>& out = looks[modelId];
    for (size_t i = 0; i < module->variantList.size(); ++i) {
        const ksp::PartVariant& v = *module->variantList[i];
        Look& look = out.emplace_back();
        look.name = v.name;
        look.isDefault = static_cast<int>(i) == module->GetCurrentVariantIndex();
        for (const auto& node : v.textures) AddTextureNode(look, *node);
        for (const ksp::PartGameObjectInfo& g : v.infoGameObjects) {
            kspcore_variant_object o{};
            o.struct_size = sizeof(o);
            o.shown = g.Status() ? 1 : 0;
            o.name = look.Keep(g.Name());
            look.objects.push_back(o);
        }
    }
    return &out;
}

}  // namespace

size_t kspcore_game_variant_parts(const uint32_t** model_ids) {
    return Guard("kspcore_game_variant_parts", static_cast<size_t>(0), [&]() -> size_t {
        static std::vector<uint32_t>& ids = *new std::vector<uint32_t>;
        if (ids.empty()) {
            for (const std::string& name : ksp::host::GameProcess::PartNames()) {
                const uint32_t id = ksp::host::GameProcess::ModelId(name);
                ksp::Part* prefab = ksp::host::GameProcess::Prefab(id);
                if (prefab != nullptr && VariantsOf(*prefab) != nullptr) ids.push_back(id);
            }
        }
        if (model_ids != nullptr) *model_ids = ids.empty() ? nullptr : ids.data();
        return ids.size();
    });
}

int kspcore_game_part_variant_count(uint32_t model_id) {
    return Guard("kspcore_game_part_variant_count", 0, [&]() -> int {
        const std::deque<Look>* looks = LooksOf(model_id);
        return looks == nullptr ? 0 : static_cast<int>(looks->size());
    });
}

int kspcore_game_part_variant_look(uint32_t model_id, int variant, kspcore_part_variant_look* out) {
    return Guard("kspcore_game_part_variant_look", 0, [&]() -> int {
        const std::deque<Look>* looks = LooksOf(model_id);
        if (out == nullptr || looks == nullptr || variant < 0 || variant >= static_cast<int>(looks->size())) return 0;
        const Look& look = (*looks)[static_cast<size_t>(variant)];
        kspcore_part_variant_look v{};
        v.struct_size = sizeof(v);
        v.is_default = look.isDefault ? 1 : 0;
        v.name = look.name.c_str();
        v.command_count = static_cast<uint32_t>(look.commands.size());
        v.object_count = static_cast<uint32_t>(look.objects.size());
        v.commands = look.commands.empty() ? nullptr : look.commands.data();
        v.objects = look.objects.empty() ? nullptr : look.objects.data();
        const uint32_t size = out->struct_size < sizeof(v) ? out->struct_size : static_cast<uint32_t>(sizeof(v));
        std::memcpy(out, &v, size);
        out->struct_size = size;
        return 1;
    });
}

size_t kspcore_part_variants_shown(kspcore_sim* sim, const kspcore_part_variant_shown** out) {
    return Guard("kspcore_part_variants_shown", static_cast<size_t>(0), [&]() -> size_t {
        if (out != nullptr) *out = nullptr;
        if (sim == nullptr || !sim->host) {
            kspcore_capi::SetError("kspcore_part_variants_shown", sim == nullptr ? "sim is NULL" : "no game (kspcore_game_new / kspcore_game_load first)");
            return 0;
        }
        return sim->host->PartVariantsShown(out);
    });
}
