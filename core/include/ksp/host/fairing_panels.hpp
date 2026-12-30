// WP-UE-48: the list of kspcore_fairing.h.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "ksp/host/fairing_colliders.hpp"
#include "kspcore/kspcore_fairing.h"

namespace ksp::host {

class FairingPanelLists {
public:
    void Begin();
    // the panels a loaded or editor part wears
    void AddPart(Part& part, uint32_t partId);
    // the panels of one jettisoned body; `position` (kspcore's frame) and `rotation` are the body's
    void AddBody(const FairingColliders::Flying& body, const Vector3d& position, const Quaternionf& rotation);
    // forgets the meshes of panels that no longer exist and returns the list
    const std::vector<kspcore_fairing_panel>& End();

private:
    struct Shape {
        std::weak_ptr<ProceduralFairings::FairingPanel> panel;
        uint32_t id = 0;
        float scale = 1.0f;
        std::vector<float> positions, normals, uvs;
        std::vector<int32_t> indices;
        std::string texture, normalMap, shader, specularMap, parameters;
        bool listed = false;
    };
    Shape& Of(const std::shared_ptr<ProceduralFairings::FairingPanel>& panel, float scale, const FairingTextures& textures);
    void Add(const Shape& shape, uint32_t partId, uint32_t flags, const Vector3d& position, const Quaternionf& rotation);

    std::unordered_map<const ProceduralFairings::FairingPanel*, Shape> shapes_;
    std::vector<kspcore_fairing_panel> list_;
    uint32_t nextId_ = 0;
};

}  // namespace ksp::host
