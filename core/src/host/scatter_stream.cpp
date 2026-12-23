// WP-UE-11d: include/ksp/host/scatter_stream.hpp
#include "ksp/host/scatter_stream.hpp"

#include <utility>

#include "ksp/terrain/pq.hpp"
#include "ksp/terrain/pqs.hpp"
#include "ksp/terrain/pqs_mods.hpp"

namespace ksp::host {

namespace {

// null: the body has no PQSLandControl, or the setting was off when its sphere started (OnSetup leaves scatterCount at 0, PQSLandControl.cs:705)
const PQSLandControl* ScatterOf(const PQS* sphere) {
    if (sphere == nullptr || sphere->landControl == nullptr) return nullptr;
    const auto* land = dynamic_cast<const PQSLandControl*>(sphere->landControl);
    return land != nullptr && land->scatterCount > 0 ? land : nullptr;
}

}  // namespace

void ScatterStream::Drop() {
    for (const auto& [key, p] : placed_)
        if (p.shown) dropped_.push_back({p.id, bodyId_, p.kind});
    placed_.clear();
    sphere_ = nullptr;
    bodyId_ = -1;
}

size_t ScatterStream::Shown() const {
    size_t n = 0;
    for (const auto& [key, p] : placed_) n += p.shown ? 1 : 0;
    return n;
}

void ScatterStream::SetKinds(const PQS* sphere, int bodyId) {
    sphere_ = sphere;
    bodyId_ = bodyId;
    kinds_.clear();
    names_.clear();
    const PQSLandControl* land = ScatterOf(sphere);
    if (land == nullptr) return;
    names_.reserve(land->scatters.size() * 3);  // the kinds point into it
    for (size_t k = 0; k < land->scatters.size(); ++k) {
        const PQSLandControl::LandClassScatter& s = land->scatters[k];
        kspcore_scatter_kind o{};
        o.struct_size = sizeof o;
        o.kind = static_cast<int32_t>(k);
        o.name = names_.emplace_back(s.scatterName).c_str();
        o.material_name = names_.emplace_back(s.materialName).c_str();
        o.mesh_name = names_.emplace_back(s.hasBaseMesh ? s.baseMeshName : std::string()).c_str();
        o.max_scatter = s.maxScatter;
        o.vertical_offset = s.verticalOffset;
        o.min_scale = s.minScale;
        o.max_scale = s.maxScale;
        o.max_speed = s.maxSpeed;
        kinds_.push_back(o);
    }
}

void ScatterStream::Update(const PQS* sphere, int bodyId) {
    if (sphere != sphere_ || bodyId != bodyId_) {
        Drop();
        SetKinds(sphere, bodyId);
    }
    ++frame_;
    added_.clear();
    firstInstance_.clear();
    instances_.clear();
    removed_ = std::exchange(dropped_, {});
    view_ = kspcore_scatter_view{};
    view_.struct_size = sizeof view_;
    view_.body_id = bodyId;
    if (const PQSLandControl* land = ScatterOf(sphere)) {
        view_.present = 1;
        for (size_t k = 0; k < land->scatters.size(); ++k) {
            const PQSLandControl::LandClassScatter& s = land->scatters[k];
            kinds_[k].cast_shadows = s.castShadows ? 1 : 0;
            kinds_[k].receive_shadows = s.recieveShadows ? 1 : 0;
            for (const PQSLandControl::LandClassScatterQuad* q : s.cacheAssigned) {
                // sic: SphereInactive leaves destroyed objects in cacheAssigned (PQSLandControl.cs:277)
                if (q->destroyed || q->quad == nullptr || !q->isBuilt) continue;
                Placed& p = placed_[(static_cast<uint64_t>(k) << 48) | q->meshSerial];
                p.seen = frame_;
                p.kind = static_cast<int>(k);
                if (p.id == 0) p.id = nextId_++;
                if (q->objActive == p.shown) continue;
                p.shown = q->objActive;
                if (!p.shown) {
                    removed_.push_back({p.id, bodyId, p.kind});
                    continue;
                }
                kspcore_scatter_quad o{};
                o.id = p.id;
                o.body_id = bodyId;
                o.kind = p.kind;
                o.quad_id = q->quad->id;
                // transform.localPosition is a Vector3: the double positionPlanet narrowed, as the ground quad's own (PQ::meshOrigin)
                const Vector3f at = q->localPosition.ToVector3f();
                o.origin[0] = static_cast<double>(at.x);
                o.origin[1] = static_cast<double>(at.y);
                o.origin[2] = static_cast<double>(at.z);
                o.instance_count = static_cast<uint32_t>(q->instances.size());
                firstInstance_.push_back(instances_.size());
                for (const auto& i : q->instances)
                    instances_.push_back({{i.position.x, i.position.y, i.position.z}, {i.rotation.x, i.rotation.y, i.rotation.z, i.rotation.w}, i.scale});
                added_.push_back(o);
            }
        }
        for (auto it = placed_.begin(); it != placed_.end();) {
            if (it->second.seen == frame_) {
                ++it;
                continue;
            }
            if (it->second.shown) removed_.push_back({it->second.id, bodyId, it->second.kind});
            it = placed_.erase(it);
        }
    }
    for (size_t i = 0; i < added_.size(); ++i) added_[i].instances = instances_.data() + firstInstance_[i];
    view_.kinds = kinds_.empty() ? nullptr : kinds_.data();
    view_.kind_count = static_cast<uint32_t>(kinds_.size());
    view_.quads_added = added_.empty() ? nullptr : added_.data();
    view_.quads_added_count = static_cast<uint32_t>(added_.size());
    view_.quads_removed = removed_.empty() ? nullptr : removed_.data();
    view_.quads_removed_count = static_cast<uint32_t>(removed_.size());
}

}  // namespace ksp::host
