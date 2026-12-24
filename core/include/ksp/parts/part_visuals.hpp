// WP-48a: what the light and colour modules write into a part's Unity objects: its Light components and the colours of its materials.
// The values live with the part's model (ksp::PartModel::Visuals). Engine agnostic.
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "ksp/unity/color.hpp"

namespace ksp {

// One Light component of the part's model. A component holds the .mu values until a module writes them.
struct LampState {
    int node = -1;  // rig node of the GameObject
    int type = 0;   // UnityEngine.LightType
    bool enabled = true;
    float intensity = 0.0f, range = 0.0f, spotAngle = 30.0f;
    Color color;
    bool controlled = false;  // a module took it (only those are reported to the shell)
    bool on = false;          // the module's own switch: ModuleLight.isOn, ModuleStatusLight.IsOn
};

// A colour written to one renderer: `block` false = Renderer.material (the instance material), true = Renderer.SetPropertyBlock (which
// wins over the material's value)
struct MaterialColor {
    int node = -1;
    bool block = false;
    std::string property;
    Color color;
};

struct PartVisuals {
    std::deque<LampState> lamps;  // a deque: a module keeps pointers into it
    std::vector<MaterialColor> colors;

    void SetColor(int node, bool block, const std::string& property, const Color& color) {
        for (MaterialColor& c : colors)
            if (c.node == node && c.block == block && c.property == property) {
                c.color = color;
                return;
            }
        colors.push_back({node, block, property, color});
    }
    const MaterialColor* Find(int node, const std::string& property) const {
        const MaterialColor* found = nullptr;
        for (const MaterialColor& c : colors)
            if (c.node == node && c.property == property && (found == nullptr || c.block)) found = &c;
        return found;
    }
};

}  // namespace ksp
