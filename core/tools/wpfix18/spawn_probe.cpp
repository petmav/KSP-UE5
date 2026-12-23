// WP-FIX-18: what happens to a craft in its first seconds on the runway or the pad: per physics step the vertical motion, the wheels (travel,
// spring, force), the parts that touch static geometry, the most loaded joints, and every joint that breaks with its load against its limits.
// Through the C ABI like capi_pad_reload, plus the diagnostic seam VesselPhysicsHost::stepObserver.
//
//   wpfix18_spawn_probe <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <LaunchPad|Runway> [frames [verbose_from verbose_to]]
#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "../../tests/capi/capi_followups_common.h"
#include "ksp/core/log.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_world.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/space_center/scenery_colliders.hpp"
#include "ksp/wheels/wheel_modules.hpp"

using namespace ksp;
using namespace ksp::physics;

namespace {

int gStep = 0, gFrom = 0, gTo = -1, gBreaks = 0;
std::set<std::string> gTouching;
SceneryColliders gScenery;

// the static collider keys of the KSC are 0x5343... + object << 16 + collider (game_host.cpp, CityColliderSet::KeyOf)
std::string StaticName(uint64_t key) {
    if ((key >> 48) != 0x5343) return "terrain";
    const SceneryCity* ksc = gScenery.Find("Kerbin/KSC");
    const size_t i = static_cast<size_t>((key & 0xffffffffffffull) >> 16);
    if (ksc == nullptr || i >= ksc->objects.size()) return "?";
    std::string path = ksc->objects[i].path;
    return path.size() > 60 ? "..." + path.substr(path.size() - 60) : path;
}

std::string Name(const Part* p) {
    if (p == nullptr) return "-";
    return (p->partInfo != nullptr ? p->partInfo->name : std::string("?")) + "#" + std::to_string(p->fields.craftID % 100000u);
}

ModuleWheelBase* WheelOf(Part& p) {
    for (size_t i = 0; i < p.Modules().Count(); ++i)
        if (auto* w = p.Modules()[i]->AsWheelBase()) return w;
    return nullptr;
}

void Wheels(Vessel& v, VesselPhysics& vp) {
    for (Part* p : v.parts) {
        ModuleWheelBase* w = WheelOf(*p);
        if (w == nullptr || w->Wheel() == nullptr || w->Wheel()->wheelCollider == nullptr) continue;
        const auto& wc = w->Wheel()->wheelCollider->wheelColliderData;
        const float D = wc.suspensionDistance, t = wc.suspensionSpring.targetPosition;
        const float c = wc.physx.jounce > -1e30f && wc.physx.jounce < 1e30f ? wc.physx.jounce + D * t : -1.0f;
        std::printf("      wheel %-28s set %d on %d travel %.4f of %.4f spring %.1f damper %.1f force %.1f sprung %.3f v %.3f\n", Name(p).c_str(), w->IsWheelSetUp(),
                    wc.isGrounded, c, D, wc.suspensionSpring.spring, wc.suspensionSpring.damper, wc.groundHitValid ? wc.groundHit.force : 0.0f, wc.sprungMass,
                    Vector3d::Dot(vp.PartState(*p).velocity, v.upAxis));
    }
}

// how the craft was set down: every part's origin in the root's axes, and its height over the static surface found from 60 m above it
void Placement(VesselPhysicsHost& host) {
    for (const auto& b : host.Bindings()) {
        Vessel* v = b->VesselPtr();
        if (v == nullptr || v->rootPart == nullptr) continue;
        std::vector<BodyId> own;
        for (size_t c = 0; c < b->ClusterCount(); ++c) own.push_back(b->ClusterBody(c));
        const Vector3d up = v->upAxis, root(v->rootPart->partTransform.position);
        const Vector3d f = QuaternionD(v->vesselTransform.rotation) * Vector3d(0.0, 1.0, 0.0), r = QuaternionD(v->vesselTransform.rotation) * Vector3d(1.0, 0.0, 0.0);
        for (Part* p : v->parts) {
            const Vector3d x(p->partTransform.position);
            const Vector3d o = b->PhysicsFromTransform(x);
            const auto hit = host.World().RayCastIgnoring(o + up * 60.0, up * -1.0, 200.0, PhysicsWorld::kLayerAll, own);
            std::printf("place %-30s ahead %7.2f right %7.2f above-root %6.2f over-ground %6.2f of %s%s\n", Name(p).c_str(), Vector3d::Dot(x - root, f),
                        Vector3d::Dot(x - root, r), Vector3d::Dot(x - root, up), hit.hit ? hit.distance - 60.0 : -1.0, hit.hit ? StaticName(hit.userData).c_str() : "-",
                        p == v->rootPart ? "  ROOT" : "");
        }
    }
}

void Observe(VesselPhysicsHost& host) {
    ++gStep;
    static bool placed = false;
    if (!placed && !host.Bindings().empty()) placed = true, Placement(host);
    const auto contacts = host.World().StaticContacts();
    std::set<std::string> now;
    for (const auto& b : host.Bindings()) {
        Vessel* v = b->VesselPtr();
        if (v == nullptr) continue;
        const Vector3d up = v->upAxis;
        for (const auto& c : contacts)
            if (b->ClusterOfBody(c.body) >= 0) now.insert(Name(b->PartAt(c.subShapeUserData)));
        for (const auto& e : host.World().ContactEvents())
            if (e.kind == PhysicsWorld::ContactEvent::Kind::Enter && gStep <= 200 && b->ClusterOfBody(e.body1) >= 0)
                std::printf("step %d contact %s with %s depth %.3f normal.up %.2f v.n %.2f\n", gStep, Name(b->PartAt(e.sub1)).c_str(),
                            e.otherStatic ? StaticName(e.other).c_str() : "a part", e.depth, Vector3d::Dot(e.normal, up), Vector3d::Dot(e.v1, e.normal));
        const bool verbose = gStep >= gFrom && gStep <= gTo;
        if (verbose || !b->Breaks().empty()) {
            std::printf("step %d vessel %s: ignore %d gravity %.4f clusters %zu", gStep, v->vesselName.c_str(), v->IgnoreCollisionsFrames(), v->gravityMultiplier,
                        b->ClusterCount());
            for (size_t c = 0; c < b->ClusterCount() && c < 4; ++c)
                std::printf(" [%.2f t vy %.4f w %.4f]", b->ClusterMass(c), Vector3d::Dot(b->ClusterVelocity(c), up), b->ClusterAngularVelocity(c).magnitude());
            std::printf("\n");
            std::vector<std::pair<float, size_t>> top;
            for (size_t j = 0; j < b->JointLoads().size(); ++j)
                if (b->JointLoads()[j].valid && b->Joints()[j].kind == JointKind::Attach) top.emplace_back(b->JointLoads()[j].ratio, j);
            std::sort(top.rbegin(), top.rend());
            for (size_t k = 0; k < top.size() && k < 4; ++k) {
                const PartJointSpec& js = b->Joints()[top[k].second];
                const auto& L = b->JointLoads()[top[k].second];
                std::printf("      load %.3f %s -> %s force %.1f of %.1f torque %.1f of %.1f\n", L.ratio, Name(js.child).c_str(), Name(js.parent).c_str(), L.maxForce,
                            js.breakForce, L.maxTorque, js.breakTorque);
            }
            Wheels(*v, *b);
        }
        for (const auto& br : b->Breaks()) {
            ++gBreaks;
            const PartJointSpec& js = b->Joints()[br.joint];
            std::printf("  BREAK %d step %d: %s -> %s mode %d size %d x%d mask %u force %.1f of %.1f torque %.1f of %.1f, ignore %d\n", gBreaks, gStep, Name(js.child).c_str(),
                        Name(js.parent).c_str(), js.mode, js.nodeSize, js.internalJoints, br.mask, br.force, js.breakForce, br.torque, js.breakTorque,
                        v->IgnoreCollisionsFrames());
        }
    }
    if (now != gTouching) {
        std::printf("step %d touching static:", gStep);
        for (const std::string& s : now) std::printf(" %s", s.c_str());
        std::printf("\n");
        gTouching = now;
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 7) {
        std::printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft site [frames [from to]]\n", argv[0]);
        return 2;
    }
    const int n = argc > 7 ? std::atoi(argv[7]) : 150;
    if (argc > 9) {
        gFrom = std::atoi(argv[8]);
        gTo = std::atoi(argv[9]);
    }
    start_game(argc, argv, "spawn");
    gScenery = LoadSceneryColliders(std::string(argv[2]) + "/scenery/scenery_colliders.json");
    VesselPhysicsHost::stepObserver = Observe;
    log::SetSink([](log::Level, std::string_view m) {
        if (m.find("ground") != std::string_view::npos) std::printf("log (step %d): %.*s\n", gStep, static_cast<int>(m.size()), m.data());
    });
    CHECK(kspcore_game_launch_craft(sim, argv[5], argv[6]) == 1);
    frames(1);
    if (kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) != 1) {
        std::printf("launch failed: %s\n", kspcore_last_error());
        kspcore_game_shutdown();
        return 1;
    }
    frames(1);
    const uint32_t launched = snap()->vessels[0].part_count;
    frames(n);
    std::printf("RESULT %s %s: steps %d, breaks %d, parts %u of %u, vessels %u\n", argv[5], argv[6], gStep, gBreaks, snap()->vessels[0].part_count, launched,
                snap()->vessel_count);
    VesselPhysicsHost::stepObserver = nullptr;
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
