// WP-FIX-27: see ksp/host/fireworks.hpp.
#include "ksp/host/fireworks.hpp"

#include <algorithm>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/krakensbane.hpp"
#include "ksp/physics/physical_object.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace {
// the CapsuleCollider of the prefab "FireworkShell" (sharedassets0.assets, pathID 27764, sha256 of the file
// a202a2d90cbfe1baf840d5f1437f856c116bca3fe5d0c64c4ee7e5f5188ce168; core/tools/wpfix27/shell_prefab.py): radius 0.1, height 0.25 along y,
// centre (0, -0.025, 0)
constexpr float kShellRadius = 0.1f;
constexpr float kShellHalfCylinder = 0.025f;
constexpr float kShellCentreY = -0.025f;
}  // namespace

Fireworks::Fireworks(physics::PhysicsBubble& bubble) : bubble_(bubble) {
    FireworkEnvironment::launchShell = [this](PartModule& m, const FireworkShellLaunch& l) { Launch(m, l); };
}

Fireworks::~Fireworks() { FireworkEnvironment::launchShell = nullptr; }

void Fireworks::Launch(PartModule& module, const FireworkShellLaunch& l) {
    Part* part = dynamic_cast<Part*>(module.part);
    if (part == nullptr || part->vessel == nullptr) return;
    physics::VesselPhysics* vp = bubble_.Host().Find(*part->vessel);
    Part* owner = part;
    while (owner != nullptr && !owner->hasRigidbody) owner = owner->parent;  // base.part.Rigidbody
    if (vp == nullptr || owner == nullptr || vp->PartIndex(*owner) < 0) return;
    const physics::PartPhysicsState at = vp->PartState(*owner);
    // the cannon's place, carried from the scene's frame into the physics frame by its offset from the part (the two frames are parallel)
    const Vector3d offset = Vector3d(l.position) - Vector3d(owner->partTransform.position);

    physics::CompoundBodyDesc d;
    physics::CompoundChild child;
    child.shape = physics::ShapeDesc::Capsule(kShellHalfCylinder, kShellRadius);
    child.position = Vector3f(0.0f, kShellCentreY, 0.0f);
    d.children.push_back(child);
    d.position = at.position + offset;
    d.rotation = at.rotation;  // gameObject.transform.rotation = base.transform.rotation
    d.angularVelocity = at.angularVelocity;
    d.mass = static_cast<double>(l.rbMass);
    // PhysX takes the tensor from the collider; a solid cylinder of the capsule's size stands in (nothing turns a shell)
    const double m = d.mass, r2 = static_cast<double>(kShellRadius) * kShellRadius, h2 = 0.25 * 0.25;
    d.inertia[0][0] = d.inertia[2][2] = m * (r2 / 4.0 + h2 / 12.0);
    d.inertia[1][1] = m * r2 / 2.0;
    d.linearDamping = l.rbDrag;  // rb.drag = shellDrag
    d.maxAngularVelocity = PhysicsGlobals::MaxAngularVelocity();
    physicalObject* o = bubble_.CreatePhysicalObject(d);
    if (o == nullptr) return;
    o->maxDistance = l.maxDistance;
    o->origDrag = l.origDrag;
    // both AddForce calls act in the next step (ForceMode.Force)
    o->AddForce(Vector3d(l.force));
    if (l.vesselVelocityForce) o->AddForce(Vector3d(*l.vesselVelocityForce));
    // base.part.AddForce: the recoil on the launcher (Part.AddForce also frees an anchored vessel, Part.cs:8663)
    part->vessel->ResetRBAnchor();
    vp->AddForce(*part, Vector3d(l.recoil));

    Shell s;
    s.id = nextId_++;
    s.partId = part->fields.flightID;
    s.body = o;
    s.bodyId = o->rb;
    s.launch = l;
    Read(s);
    shells_.push_back(std::move(s));
}

// a physicalObject destroys itself (time warp, distance): it is then gone from FlightGlobals.physicalObjects
bool Fireworks::Alive(const Shell& s) const {
    const auto& all = FlightGlobals::physicalObjects;
    return std::find(all.begin(), all.end(), s.body) != all.end() && s.body->rb == s.bodyId && s.body->HasRigidbody();
}

void Fireworks::Read(Shell& s) const {
    s.position = bubble_.PhysicalObjectPosition(*s.body);
    s.velocity = s.body->world->GetLinearVelocity(s.body->rb) + Vector3d(Krakensbane::GetFrameVelocity());
}

// KSP/FX/Fireworks/FireworkFX.cs FixedUpdate
void Fireworks::FixedUpdate(float fixedDeltaTime) {
    for (size_t i = 0; i < shells_.size();) {
        Shell& s = shells_[i];
        s.age += fixedDeltaTime;
        if (s.body != nullptr) {
            if (!Alive(s)) {  // destroyed with its effects still to come: nothing bursts
                shells_.erase(shells_.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            Read(s);
            if (s.age > s.launch.shellDuration) {
                bubble_.DestroyPhysicalObject(s.body);
                s.body = nullptr;
            }
        } else {
            s.burstAge += fixedDeltaTime;
            if (s.burstAge > s.launch.burstDuration) {
                shells_.erase(shells_.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
        }
        ++i;
    }
}

const std::vector<kspcore_firework>& Fireworks::List(const Vector3d& centre) {
    list_.clear();
    for (const Shell& s : shells_) {
        kspcore_firework f{};
        f.struct_size = sizeof f;
        f.id = s.id;
        f.flags = s.body != nullptr ? KSPCORE_FIREWORK_FLYING : KSPCORE_FIREWORK_BURST;
        f.part_id = s.partId;
        const Vector3d p = s.position - centre;
        const double pos[3] = {p.x, p.y, p.z}, vel[3] = {s.velocity.x, s.velocity.y, s.velocity.z};
        std::copy(pos, pos + 3, f.position);
        std::copy(vel, vel + 3, f.velocity);
        const FireworkShellLaunch& l = s.launch;
        f.age = s.age;
        f.burst_time = l.shellDuration;
        f.burst_age = s.burstAge;
        f.burst_duration = l.burstDuration;
        f.burst_spread = l.burstSpread;
        f.burst_flare_size = l.burstFlareSize;
        const Color colors[5] = {l.burstColor1, l.burstColor2, l.burstColor3, l.trailColor1, l.trailColor2};
        for (int i = 0; i < 5; ++i) {
            float* out = i < 3 ? f.burst_color[i] : f.trail_color[i - 3];
            out[0] = colors[i].r, out[1] = colors[i].g, out[2] = colors[i].b, out[3] = colors[i].a;
        }
        f.burst_effect = l.burstPrefab.c_str();
        f.trail_effect = l.trailPrefab.c_str();
        list_.push_back(f);
    }
    return list_;
}

}  // namespace ksp::host
