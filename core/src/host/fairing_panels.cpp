// WP-UE-48: see ksp/host/fairing_panels.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/host/fairing_panels.hpp"

#include "ksp/modules/fairing_panel.hpp"
#include "ksp/modules/module_procedural_fairing.hpp"
#include "ksp/parts/part.hpp"

namespace ksp::host {

using ProceduralFairings::FairingPanel;

void FairingPanelLists::Begin() {
    list_.clear();
    for (auto& s : shapes_) s.second.listed = false;
}

FairingPanelLists::Shape& FairingPanelLists::Of(const std::shared_ptr<FairingPanel>& panel, float scale, const FairingTextures& textures) {
    Shape& s = shapes_[panel.get()];
    // the mesh is built once (FairingPanel.cs:274 BuildMesh); a rebuilt fairing makes new panel objects, a new variant new textures
    if (s.panel.lock() != panel || s.scale != scale || s.texture != textures.texture[panel->isCap ? 1 : 0] ||
        (!panel->isCap && (s.shader != textures.shader || s.parameters != textures.parameters)) || s.indices.size() != panel->mesh.triangles.size() ||
        s.positions.size() != 3 * panel->mesh.vertices.size()) {
        s = Shape{};
        s.panel = panel;
        s.id = ++nextId_;
        s.scale = scale;
        const ProceduralFairings::PanelMesh& m = panel->mesh;
        for (const Vector3f& v : m.vertices) s.positions.insert(s.positions.end(), {v.x * scale, v.y * scale, v.z * scale});
        for (const Vector3f& v : m.normals) s.normals.insert(s.normals.end(), {v.x, v.y, v.z});
        for (const Vector2f& v : m.uv) s.uvs.insert(s.uvs.end(), {v.x, v.y});
        s.indices.assign(m.triangles.begin(), m.triangles.end());
        s.texture = textures.texture[panel->isCap ? 1 : 0];
        s.normalMap = textures.normalMap[panel->isCap ? 1 : 0];
        if (!panel->isCap) {
            s.shader = textures.shader;
            s.specularMap = textures.specularMap;
            s.parameters = textures.parameters;
        }
    }
    s.listed = true;
    return s;
}

void FairingPanelLists::Add(const Shape& s, uint32_t partId, uint32_t flags, const Vector3d& position, const Quaternionf& rotation) {
    kspcore_fairing_panel e{};
    e.struct_size = sizeof(kspcore_fairing_panel);
    e.id = s.id;
    e.part_id = partId;
    e.flags = flags;
    e.position[0] = position.x;
    e.position[1] = position.y;
    e.position[2] = position.z;
    e.rotation[0] = rotation.x;
    e.rotation[1] = rotation.y;
    e.rotation[2] = rotation.z;
    e.rotation[3] = rotation.w;
    e.vertex_count = static_cast<uint32_t>(s.positions.size() / 3);
    e.index_count = static_cast<uint32_t>(s.indices.size());
    // a shape's vectors do not move when the map grows
    e.positions = s.positions.data();
    e.normals = s.normals.size() == s.positions.size() ? s.normals.data() : nullptr;
    e.uvs = s.uvs.size() / 2 == e.vertex_count ? s.uvs.data() : nullptr;
    e.indices = s.indices.data();
    e.texture = s.texture.c_str();
    e.normal_map = s.normalMap.c_str();
    e.shader = s.shader.c_str();
    e.specular_map = s.specularMap.c_str();
    e.parameters = s.parameters.c_str();
    list_.push_back(e);
}

void FairingPanelLists::AddPart(Part& part, uint32_t partId) {
    ModuleProceduralFairing* m = FairingColliders::Of(part);
    if (m == nullptr || m->Panels.empty()) return;
    const float scale = static_cast<float>(part.fields.rescaleFactor);
    const FairingTextures textures = TexturesOf(part, *m);
    for (const std::shared_ptr<FairingPanel>& p : m->Panels) {
        if (p->mesh.triangles.empty()) continue;
        const Vector3f at = p->pivotOffset * scale;
        Add(Of(p, scale, textures), partId, p->isCap ? KSPCORE_FAIRING_CAP : 0u, Vector3d(at), Quaternionf::identity());
    }
}

void FairingPanelLists::AddBody(const FairingColliders::Flying& body, const Vector3d& position, const Quaternionf& rotation) {
    for (const std::shared_ptr<FairingPanel>& p : body.panels) {
        if (p->mesh.triangles.empty()) continue;
        const Vector3f offset = p->pivotOffset * body.scale - body.centerOfMass;
        Add(Of(p, body.scale, body.textures), 0u, KSPCORE_FAIRING_FLYING | (p->isCap ? KSPCORE_FAIRING_CAP : 0u), position + Vector3d(rotation * offset), rotation);
    }
}

const std::vector<kspcore_fairing_panel>& FairingPanelLists::End() {
    for (auto it = shapes_.begin(); it != shapes_.end();)
        it = it->second.listed ? std::next(it) : shapes_.erase(it);
    return list_;
}

}  // namespace ksp::host
