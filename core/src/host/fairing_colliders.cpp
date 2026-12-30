// WP-FIX-19: see ksp/host/fairing_colliders.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/host/fairing_colliders.hpp"

#include <algorithm>
#include <utility>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/modules/module_part_variants.hpp"

#include "ksp/modules/fairing_panel.hpp"
#include "ksp/modules/module_procedural_fairing.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/physical_object.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

using physics::ColliderProxy;
using physics::ShapeKind;
using ProceduralFairings::FairingPanel;
using ProceduralFairings::FairingXSection;
using ProceduralFairings::MeshArc;

namespace {

// The hull of `points` (model space) as a collider whose frame stands at `pivot`; nothing for a flat one
void Add(std::vector<ColliderProxy>& out, const std::vector<Vector3f>& points, const Vector3f& pivot, float scale) {
    auto hull = std::make_shared<std::vector<Vector3f>>();
    hull->reserve(points.size());
    for (const Vector3f& p : points) hull->push_back((p - pivot) * scale);
    ColliderProxy c;
    c.mass = physics::HullMass(*hull);
    if (c.mass == nullptr || !(c.mass->volume > 0.0)) return;
    c.kind = ShapeKind::ConvexHull;
    c.center = pivot * scale;
    c.hull = std::move(hull);
    out.push_back(std::move(c));
}

float ScaleOf(const Part& part) { return static_cast<float>(part.fields.rescaleFactor); }

}  // namespace

// FairingPanel.cs:711 GeneratePanelColliders with ColliderChunk.cs:23 (its points; the mesh colliders are convex)
std::vector<ColliderProxy> PanelPieces(const ModuleProceduralFairing& fairing, const FairingPanel& panel, float scale) {
    std::vector<ColliderProxy> out;
    std::vector<Vector3f> points;
    for (size_t a = 1; a < panel.ArcCount(); ++a) {
        const MeshArc &bottom = panel.Arc(a - 1), &top = panel.Arc(a);
        if (top.xSection->isCap) {  // :740 GenerateConvexMesh: the panel's own mesh, about its pivot
            points.clear();
            for (const Vector3f& v : panel.mesh.vertices) points.push_back(v + panel.pivotOffset);
            Add(out, points, panel.pivotOffset, scale);
            continue;
        }
        const int perArc = fairing.nSides() / Mathf::RoundToInt(fairing.nArcs());
        for (int i = 0; i < fairing.nCollidersPerArc; ++i) {
            const int last = perArc - 1, sides = perArc / fairing.nCollidersPerArc, from = sides * i;
            int to = std::min(from + sides, last);
            if (last - (sides - 1) < to) to = last;
            if (to <= from || static_cast<size_t>(to) >= std::min({bottom.outer.size(), top.outer.size(), bottom.inner.size(), top.inner.size()})) continue;
            points.clear();
            for (int k = from; k <= to; ++k) {
                points.push_back(bottom.outer[static_cast<size_t>(k)]->vert);
                points.push_back(top.outer[static_cast<size_t>(k)]->vert);
            }
            for (const int k : {from, to}) {
                points.push_back(top.inner[static_cast<size_t>(k)]->vert);
                points.push_back(bottom.inner[static_cast<size_t>(k)]->vert);
            }
            Add(out, points, panel.pivotOffset, scale);
        }
    }
    return out;
}

// ColliderSection.cs:8 CreateSection, :72 CreateCapSection with 12 sides (ModuleProceduralFairing.cs:1395); about the model's y axis, without the pivot
std::vector<ColliderProxy> ClosedSections(const ModuleProceduralFairing& fairing, float scale) {
    constexpr int kSides = 12;
    std::vector<ColliderProxy> out;
    for (size_t s = 1; s < fairing.xSections.size(); ++s) {
        const FairingXSection &bottom = *fairing.xSections[s - 1], &top = *fairing.xSections[s];
        std::vector<Vector3f> points;
        const float step = 360.0f / static_cast<float>(top.isCap ? kSides : kSides - 1);
        for (int i = 0; i < kSides; ++i) {
            const Quaternionf q = UnityNative::AngleAxis(static_cast<float>(i) * step, Vector3f(0.0f, 1.0f, 0.0f));
            points.push_back(q * Vector3f(0.0f, 0.0f, bottom.r) + Vector3f(0.0f, bottom.h, 0.0f));
            if (!top.isCap) points.push_back(q * Vector3f(0.0f, 0.0f, top.r) + Vector3f(0.0f, top.h, 0.0f));
        }
        if (top.isCap) points.push_back(Vector3f(0.0f, top.h, 0.0f));
        Add(out, points, Vector3f(), scale);
    }
    return out;
}

namespace {
// What ApplyVariantToPanel sets on a side panel's material beside the textures (ModuleProceduralFairing.cs:591, PartVariant.cs:408
// UpdateMaterialFromExtraInfo): a number is set as such; any other value is a texture where its url has the panel material's name, "Flight"
// left out ("FairingsMat"). A "(Mapped)" shader without its _SpecMap goes back to the default one.
void ReadVariantMaterial(const PartVariant& variant, FairingTextures& t) {
    for (const auto& info : variant.extraInfo) {
        if (info.Value().empty()) continue;
        float number = 0.0f;
        if (dotnet::TryParseSingle(info.Value(), number)) {
            t.parameters += info.Name() + "=" + info.Value() + ";";
        } else if (info.Name() == "_SpecMap" && info.Value().find("FairingsMat") != std::string::npos) {
            t.specularMap = info.Value();
        }
    }
    t.shader = variant.GetExtraInfoValue("shaderName");
    if (t.shader.find("(Mapped)") != std::string::npos && t.specularMap.empty()) t.shader.clear();
}
}  // namespace

FairingTextures TexturesOf(Part& part, const ModuleProceduralFairing& fairing) {
    FairingTextures t;
    t.texture[0] = fairing.Get<std::string>("TextureURL");
    t.normalMap[0] = fairing.Get<std::string>("TextureNormalURL");
    t.texture[1] = fairing.Get<std::string>("CapTextureURL");
    t.normalMap[1] = fairing.Get<std::string>("CapTextureNormalURL");
    if (auto* v = dynamic_cast<ModulePartVariants*>(part.FindModuleOfClass("ModulePartVariants")); v != nullptr && !v->variantList.empty()) {
        const PartVariant* variant = v->SelectedVariant();
        const std::string url = variant != nullptr ? variant->GetExtraInfoValue("FairingsTextureURL") : std::string();
        if (!url.empty()) {
            t.texture[0] = url;
            t.normalMap[0] = variant->GetExtraInfoValue("FairingsNormalURL");
        }
        if (variant != nullptr) ReadVariantMaterial(*variant, t);
    }
    return t;
}

const std::vector<FairingColliders::Flying>& FairingColliders::Bodies() {
    // a physicalObject destroys itself (warp, distance): it is then gone from FlightGlobals.physicalObjects
    std::erase_if(flying_, [](const Flying& f) {
        const auto& all = FlightGlobals::physicalObjects;
        return std::find(all.begin(), all.end(), f.body) == all.end() || f.body->rb != f.id;
    });
    return flying_;
}

FairingColliders::FairingColliders(physics::PhysicsBubble& bubble) : bubble_(bubble) {
    ModuleProceduralFairing::hooks.jettisonPanels = [this](ModuleProceduralFairing& m, const std::vector<std::shared_ptr<FairingPanel>>& panels, float force) { Jettison(m, panels, force); };
}

FairingColliders::~FairingColliders() { ModuleProceduralFairing::hooks.jettisonPanels = nullptr; }

ModuleProceduralFairing* FairingColliders::Of(const Part& part) {
    return dynamic_cast<ModuleProceduralFairing*>(const_cast<Part&>(part).FindModuleOfClass("ModuleProceduralFairing"));
}

void FairingColliders::Append(const Part& part, std::vector<ColliderProxy>& out) {
    ModuleProceduralFairing* m = Of(part);
    if (m == nullptr || m->Panels.empty()) return;
    Known& k = known_[m];
    if (k.panels != m->Panels.size() || k.first.lock() != m->Panels.front()) {
        k.first = m->Panels.front();
        k.panels = m->Panels.size();
        k.pieces.clear();
        for (const std::shared_ptr<FairingPanel>& p : m->Panels)
            for (ColliderProxy& c : PanelPieces(*m, *p, ScaleOf(part))) k.pieces.push_back(std::move(c));
    }
    Vector3f& tensor = const_cast<Part&>(part).inertiaTensor;
    if (tensor.x == 0.0f && tensor.y == 0.0f && tensor.z == 0.0f) {
        std::vector<ColliderProxy> all = out;
        const bool solid = m->Get<uint32_t>("interstageCraftID") == 0 && m->Get<bool>("isCapped");  // ModuleProceduralFairing.cs:1389
        const std::vector<ColliderProxy> closed = solid ? ClosedSections(*m, ScaleOf(part)) : k.pieces;
        all.insert(all.end(), closed.begin(), closed.end());
        tensor = physics::ProxyInertiaPerUnitMass(all);
    }
    out.insert(out.end(), k.pieces.begin(), k.pieces.end());
}

// The panels become bodies: JettisonPanels (ModuleProceduralFairing.cs:1765)
void FairingColliders::Jettison(ModuleProceduralFairing& m, const std::vector<std::shared_ptr<FairingPanel>>& panels, float ejectionForce) {
    known_.erase(&m);
    Part* part = dynamic_cast<Part*>(m.part);
    if (part == nullptr || part->vessel == nullptr || part->vessel->packed) return;
    Vessel& vessel = *part->vessel;
    physics::VesselPhysics* vp = bubble_.Host().Find(vessel);
    if (vp == nullptr || vp->PartIndex(*part) < 0) return;
    const physics::PartPhysicsState at = vp->PartState(*part);
    const Vector3f axis = m.axis();
    const float scale = ScaleOf(*part), unitAreaMass = m.Get<float>("UnitAreaMass");
    // the cross product is KSP's, its order and its two frames too (vessel.angularVelocity is in the reference transform's axes)
    const Vector3f arm = (bubble_.WorldFromPhysics(at.centerOfMass) - Vector3d(vessel.CurrentCoM())).ToVector3f();
    const Vector3d velocity = at.velocity + Vector3d(Vector3f::Cross(arm, vessel.angularVelocity));

    std::vector<std::vector<const FairingPanel*>> bodies;
    const bool clamshell = m.Get<bool>("useClamshell");
    std::vector<Vector3f> outward;  // clamshell: the panels one above the other fly off as one
    for (size_t i = panels.size(); i-- > 0;) {
        const FairingPanel* p = panels[i].get();
        if (clamshell) {
            const Vector3f direction = Vector3f::ProjectOnPlane(p->pivotOffset * scale - axis, axis).normalized();
            size_t k = 0;
            while (k < outward.size() && Vector3f::Dot(outward[k], direction) <= 0.99f) ++k;
            if (k < outward.size()) {
                bodies[k].push_back(p);
                continue;
            }
            outward.push_back(direction);
        }
        bodies.push_back({p});
    }

    for (const std::vector<const FairingPanel*>& group : bodies) {
        std::vector<ColliderProxy> pieces;
        double mass = 0.0, volume = 0.0;
        Vector3d push, com;  // part space: the mean of the pivots, where KSP pushes; the centre of mass
        for (const FairingPanel* p : group) {
            const double part_mass = static_cast<double>(p->GetArea() * unitAreaMass);
            mass += part_mass;
            push += Vector3d(p->pivotOffset * scale) * part_mass;
            for (ColliderProxy& c : PanelPieces(m, *p, scale)) pieces.push_back(std::move(c));
        }
        if (!(mass > 0.0) || pieces.empty()) continue;
        push = push * (1.0 / mass);
        for (const ColliderProxy& c : pieces) {
            volume += c.mass->volume;
            com += (Vector3d(c.center) + c.mass->centroid) * c.mass->volume;
        }
        com = clamshell ? push : com * (1.0 / volume);  // :1836 sets it; a single panel's is PhysX's, of the colliders

        physics::CompoundBodyDesc d;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) d.inertia[r][c] = 0.0;
        for (size_t i = 0; i < pieces.size(); ++i) {
            const ColliderProxy& c = pieces[i];
            physics::CompoundChild child;
            child.shape = physics::ShapeOf(c);
            child.position = (Vector3d(c.center) - com).ToVector3f();
            child.colliderIndex = static_cast<uint32_t>(i);
            d.children.push_back(std::move(child));
            const double w = mass * c.mass->volume / volume;
            const Vector3d r = Vector3d(c.center) + c.mass->centroid - com;
            const double v[3] = {r.x, r.y, r.z};
            for (int a = 0; a < 3; ++a)
                for (int b = 0; b < 3; ++b) d.inertia[a][b] += w * (c.mass->inertia[a][b] + (a == b ? r.sqrMagnitude() : 0.0) - v[a] * v[b]);
        }
        d.position = at.position + at.rotation * com;
        d.rotation = at.rotation;
        d.mass = mass;
        d.maxAngularVelocity = PhysicsGlobals::MaxAngularVelocity();
        d.linearDamping = vp->Drag(*part);  // :1773-1774 the part's Rigidbody at this moment
        d.angularDamping = vp->AngularDrag(*part);
        d.linearVelocity = velocity;
        d.angularVelocity = at.angularVelocity;
        // a clamshell's force is per unit of mass (:1837). It acts in the next step (ForceMode.Force): until then the panel has the part's velocity, and the
        // air's drag of the same tick is that of the part's velocity
        const Vector3d force = Vector3d(Vector3f::ProjectOnPlane(push.ToVector3f(), axis).normalized()) * (static_cast<double>(ejectionForce) * (clamshell ? mass : 1.0));
        if (physicalObject* o = bubble_.CreatePhysicalObject(d)) {
            o->AddForceAtPosition(at.rotation * force, at.position + at.rotation * push);
            ++jettisoned_;
            Flying f;
            f.body = o;
            f.id = o->rb;
            for (const FairingPanel* p : group)
                for (const std::shared_ptr<FairingPanel>& shared : panels)
                    if (shared.get() == p) f.panels.push_back(shared);
            f.centerOfMass = com.ToVector3f();
            f.scale = scale;
            f.textures = TexturesOf(*part, m);
            flying_.push_back(std::move(f));
        }
    }
    bubble_.Host().RequestRebind(vessel);  // the same parts with fewer colliders
}

}  // namespace ksp::host
