// WP-29f: ModuleWheelDamage through the vessel tick (ModuleWheels/ModuleWheelDamage.cs), the persisted suspension positions
// (ModuleWheelSuspension.cs:200-206, :336) and the stand-in sphere (ModuleWheelDeployment.cs:394-403).
//
// No golden or capture covers a wheel. References, independent of the code under test:
//   * damage: the cfg's impactDamageVelocity / impactTolerance / explodeMultiplier of the stock RoveMax M1 (read from the mirror cfg) and
//     free fall without drag, v = sqrt(2 g h) with g = Kerbin's surface gravity, so a drop height above / below v^2 / 2g decides;
//   * suspension positions: the prefab local transform and the part-space pose of the pivot's parent from the independent python parse of
//     the .mu models (tests/data/wp29d_models_reference.json, tools/wp29d/wheel_model_reference.py).
#include <bit>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>

#include "doctest/doctest.h"
#include "ksp/config/kspparseable.hpp"
#include "nlohmann/json.hpp"
#include "vessel_wheels_fixture.hpp"

using namespace ksp;
using namespace ksp::physics;
using namespace wp29c;
using ModuleWheels::ModuleWheelDamage;
using ModuleWheels::ModuleWheelSuspension;

namespace {

constexpr int kSetupTicks = 3;
// collisionEnhancer is the third collider the M1 gives the physics world (checked against impactColliderMask in the route test)
constexpr uint64_t kEnhancerBit = 4;

struct DamageRun {
    World w;
    LoadedRover r;
    std::unique_ptr<RoverScene> scene;
    std::vector<Part*> parts;  // the craft as loaded (a hard hit may break joints)
    DamageRun(const std::string& craft, double clearance, bool wheelPath = true, bool impactPath = true, bool onSide = false) {
        r = LoadRover(w, craft);
        // on the side: the lateral axis is placed along the local vertical (the wheel rays point sideways, the wheels meet the ground flank first)
        if (onSide) r.craftUp = Vector3f::Cross(r.craftUp, r.craftFwd).normalized();
        scene = std::make_unique<RoverScene>(w, RealGeometry());
        GameSettings::WHEEL_DAMAGE_WHEELCOLLIDER_ENABLED = wheelPath;   // restored by the scene's WheelSettingsScope
        GameSettings::WHEEL_DAMAGE_IMPACTCOLLIDER_ENABLED = impactPath;
        scene->Place(r, 0.0, clearance, /*airborne=*/true);
        scene->pad.s.Start(*r.vessel);
        parts = r.vessel->parts;
    }
    ~DamageRun() {
        r.vessel.reset();
        scene.reset();
    }
    void Ticks(int n) {
        for (int k = 0; k < n; ++k) scene->Tick();
    }
    std::vector<ModuleWheelDamage*> Modules() const {
        std::vector<ModuleWheelDamage*> out;
        for (Part* p : parts)
            if (auto* d = dynamic_cast<ModuleWheelDamage*>(p->FindModuleOfClass("ModuleWheelDamage"))) out.push_back(d);
        return out;
    }
    int Damaged() const {
        int n = 0;
        for (ModuleWheelDamage* d : Modules()) n += d->Get<bool>("isDamaged") ? 1 : 0;
        return n;
    }
};

float M1Cfg(const std::string& key) {
    ConfigNode::NodePtr root = ConfigNode::Load(ksp::testing::GameRoot() + "/GameData/Squad/Parts/Wheel/roverWheelM1/roverWheelM1.cfg");
    REQUIRE(root != nullptr);
    for (ConfigNode* mod : root->nodes().GetNode("PART")->nodes().GetNodes("MODULE")) {
        const std::string* n = mod->GetValuePtr("name");
        if (n != nullptr && *n == "ModuleWheelDamage" && mod->GetValuePtr(key) != nullptr) return std::stof(*mod->GetValuePtr(key));
    }
    return -1.0f;
}

double FallHeight(double v, World& w) { return v * v / (2.0 * w.Kerbin().GeeASL * PhysicsGlobals::GravitationalAcceleration); }

}  // namespace

TEST_CASE("WP-29f a hard touchdown on the side breaks the downside rover wheels, a soft one does not, and the repair mends them (Prospector, RoveMax M1)") {
    if (!wp20b::GameAvailable()) return;
    const float vDamage = M1Cfg("impactDamageVelocity");
    REQUIRE(vDamage == 21.0f);
    struct Drop {
        double speed;   // free fall from v^2 / 2g
        bool side;      // the wheel rays point sideways: the wheels meet the ground flank first
        bool impact;    // GameSettings.WHEEL_DAMAGE_IMPACTCOLLIDER_ENABLED
        int damaged;
    };
    // The upright drop at the breaking speed breaks nothing: the suspension takes the speed in one step, before ModuleWheelBase's first grounded
    // tick reads the rb velocity (ModuleWheelBase.cs:432-443), and collisionEnhancer meets the ground only afterwards (UNVERIFIED native law).
    // On the side the outcome depends on which collider the first step's sample touches (0.54 m per step at 27 m/s), so the rule gated for
    // every drop is the C#'s: a wheel is damaged exactly when its collisionEnhancer got an OnCollisionEnter at >= impactDamageVelocity
    for (const Drop& drop : {Drop{0.25 * vDamage, true, true, 0}, Drop{27.0, true, true, 2}, Drop{35.0, true, true, 2}, Drop{27.3, true, true, 0},
                             Drop{27.0, true, false, 0}, Drop{27.0, false, true, 0}}) {
        CAPTURE(drop.speed);
        CAPTURE(drop.side);
        CAPTURE(drop.impact);
        double h = 0.0;
        {
            World probe;
            h = FallHeight(drop.speed, probe);
        }
        DamageRun run("Prospector Rover", h, true, drop.impact, drop.side);
        run.scene->pad.s.bubble.Contacts().recordDispatch = true;
        run.Ticks(kSetupTicks);
        CHECK(run.Damaged() == 0);
        REQUIRE(run.Modules().size() == 4);
        std::set<const Part*> hitOnEnhancer;  // the parts whose collisionEnhancer entered at a breaking speed
        double fastest = 0.0;
        const int ticks = static_cast<int>(std::ceil(std::sqrt(2.0 * h / 9.81) / 0.02)) + 100;
        for (int k = 0; k < ticks; ++k) {
            run.Ticks(1);
            for (const auto& rec : run.scene->pad.s.bubble.Contacts().LastDispatch()) {
                if (rec.kind != PhysicsWorld::ContactEvent::Kind::Enter || rec.receiver->FindModuleOfClass("ModuleWheelDamage") == nullptr) continue;
                const uint64_t mask = WheelModuleEnvironment::impactColliderMask(*rec.receiver);
                // a broken wheel's undamaged subtree is inactive: the sphere's bit is taken from the contact that broke it
                for (const UnityEngine::ContactPoint& cp : rec.collision.contacts) {
                    const float v = rec.collision.relativeVelocity.magnitude();
                    if ((cp.thisColliders & (mask != 0 ? mask : kEnhancerBit)) == 0) continue;
                    fastest = std::max(fastest, static_cast<double>(v));
                    if (v >= vDamage) hitOnEnhancer.insert(rec.receiver);
                }
            }
        }
        std::set<const Part*> damaged;
        for (Part* p : run.parts)
            if (auto* d = dynamic_cast<ModuleWheelDamage*>(p->FindModuleOfClass("ModuleWheelDamage")))
                if (d->Get<bool>("isDamaged")) damaged.insert(p);
        MESSAGE("drop " << h << " m (" << drop.speed << " m/s), side " << drop.side << ", impact route " << drop.impact << ": damaged wheels " << damaged.size()
                        << " of 4, fastest collisionEnhancer enter " << fastest << " m/s on " << hitOnEnhancer.size() << " wheels");
        CHECK(static_cast<int>(damaged.size()) == drop.damaged);
        if (drop.impact && drop.side) CHECK(damaged == hitOnEnhancer);
        if (drop.damaged == 0) continue;
        for (ModuleWheelDamage* d : run.Modules()) d->EventRepairExternal();  // ModuleWheelDamage.cs:452 -> SetDamaged(false)
        run.Ticks(5);
        CHECK(run.Damaged() == 0);
        for (const Part* p : damaged) {
            auto* d = static_cast<ModuleWheelDamage*>(const_cast<Part*>(p)->FindModuleOfClass("ModuleWheelDamage"));
            CHECK(d->repairImmunityTimeTotal() >= 30.0f);  // :412 Random.Range(30, 90)
            CHECK(d->repairImmunityTimeTotal() <= 90.0f);
            CHECK(d->repairImmunityTimeLeft() > 0.0f);
        }
    }
}

TEST_CASE("WP-29f the impact collider route: a contact on collisionEnhancer at impactDamageVelocity breaks the wheel, another collider or a slower one does not") {
    if (!wp20b::GameAvailable()) return;
    const float vDamage = M1Cfg("impactDamageVelocity");
    DamageRun run("Prospector Rover", 0.0, /*wheelPath=*/false);
    run.Ticks(100);
    REQUIRE(run.Damaged() == 0);
    Part* wheel = nullptr;
    for (Part* p : run.parts)
        if (p->FindModuleOfClass("ModuleWheelDamage") != nullptr) {
            wheel = p;
            break;
        }
    REQUIRE(wheel != nullptr);
    ModuleWheelDamage* d = static_cast<ModuleWheelDamage*>(wheel->FindModuleOfClass("ModuleWheelDamage"));
    CHECK(d->impactDamageColliderPresent);
    const uint64_t mask = WheelModuleEnvironment::impactColliderMask(*wheel);
    const std::vector<ColliderProxy> hub = run.scene->pad.s.bubble.Host().options.colliders(*wheel);
    // the M1's collisionEnhancer is its one sphere collider (the model's node of that name)
    int spheres = 0;
    for (size_t k = 0; k < hub.size(); ++k)
        if ((mask >> k) & 1u) {
            CHECK(hub[k].kind == ShapeKind::Sphere);
            ++spheres;
        }
    REQUIRE(spheres == 1);
    CHECK(mask == kEnhancerBit);
    auto collision = [&](uint64_t colliders, float speed) {
        UnityEngine::Collision c;
        c.collider = UnityEngine::ColliderRef{12345, 15};
        c.layer = 15;
        c.relativeVelocity = Vector3f(0.0f, -speed, 0.0f);
        UnityEngine::ContactPoint cp;
        cp.thisColliderPart = wheel;
        cp.thisColliders = colliders;
        cp.normal = Vector3f(0.0f, 1.0f, 0.0f);
        c.contacts.push_back(cp);
        return c;
    };
    wheel->CheckCollision(collision(mask, vDamage - 0.5f));
    CHECK(run.Damaged() == 0);
    wheel->CheckCollision(collision(~mask, vDamage + 0.5f));
    CHECK(run.Damaged() == 0);
    GameSettings::WHEEL_DAMAGE_IMPACTCOLLIDER_ENABLED = false;
    wheel->CheckCollision(collision(mask, vDamage + 0.5f));
    CHECK(run.Damaged() == 0);
    GameSettings::WHEEL_DAMAGE_IMPACTCOLLIDER_ENABLED = true;
    wheel->CheckCollision(collision(mask, vDamage + 0.5f));
    CHECK(run.Damaged() == 1);
}

TEST_CASE("WP-29f the contact events carry which compound colliders touch") {
    PhysicsWorld world;
    CompoundBodyDesc d;
    CompoundChild hull;
    hull.shape = ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f));
    hull.position = Vector3f(0.0f, 1.0f, 0.0f);
    hull.colliderIndex = 0;
    CompoundChild sphere;
    sphere.shape = ShapeDesc::Sphere(0.25f);
    sphere.position = Vector3f(0.0f, 0.0f, 0.0f);
    sphere.colliderIndex = 3;
    d.children = {hull, sphere};
    d.position = Vector3d(0.0, 0.245, 0.0);
    const BodyId body = world.CreateCompoundBody(d);
    REQUIRE(body != kInvalidBody);
    BodyDesc ground;
    ground.shape = ShapeDesc::Box(Vector3f(10.0f, 0.5f, 10.0f));
    ground.motion = MotionType::Static;
    ground.position = Vector3d(0.0, -0.5, 0.0);
    world.CreateBody(ground);
    world.SetContactEventTracking(true);
    world.Step(0.02f);
    REQUIRE(world.ContactEvents().size() == 1);
    const PhysicsWorld::ContactEvent& e = world.ContactEvents().front();
    CHECK((e.colliders1 | e.colliders2) == (uint64_t(1) << 3));
}

TEST_CASE("WP-29f a downforce spike over impactTolerance breaks a wheel, over impactTolerance x explodeMultiplier explodes it (ModuleWheelDamage.cs:345-362)") {
    if (!wp20b::GameAvailable()) return;
    const float tol = M1Cfg("impactTolerance");
    REQUIRE(tol == 200.0f);
    const float multiplier = M1Cfg("explodeMultiplier") < 0.0f ? 5.0f : M1Cfg("explodeMultiplier");  // the C# field default :37
    DamageRun run("Prospector Rover", 0.0);
    run.Ticks(100);
    std::vector<ModuleWheelDamage*> m = run.Modules();
    REQUIRE(m.size() == 4);
    PartContactEnvironment::noCrashDamage = true;
    auto spike = [&](ModuleWheelDamage* d, float delta) {
        d->startupTime = 0.0f;
        d->initialized = true;
        d->currentDownForce = -delta;  // the previous tick's: lastDownForce = currentDownForce at the top of the tick
        d->FixedUpdate();
    };
    spike(m[0], 0.5f * tol);
    CHECK(!m[0]->Get<bool>("isDamaged"));
    spike(m[1], 1.5f * tol);
    CHECK(m[1]->Get<bool>("isDamaged"));
    spike(m[2], tol * multiplier + 100.0f);
    CHECK(run.Damaged() == 1);
    Part* third = nullptr;
    for (Part* p : run.parts)
        if (p->FindModuleOfClass("ModuleWheelDamage") == m[2]) third = p;
    run.Ticks(1);  // the queued explode runs at the end of the wheel tick
    CHECK(third->State() == PartStates::DEAD);
}

TEST_CASE("WP-29f suspensionDefaultPos / suspensionPos persist Transform.localPosition of the suspension pivot") {
    if (!wp20b::GameAvailable()) return;
    std::ifstream in(std::string(KSPCORE_TEST_DATA_DIR) + "/wp29d_models_reference.json");
    REQUIRE(static_cast<bool>(in));
    const nlohmann::json ref = nlohmann::json::parse(in);
    DamageRun run("Prospector Rover", 0.0);
    run.Ticks(200);
    int checked = 0;
    VesselWheels* vw = run.scene->wheels.Find(*run.r.vessel);
    REQUIRE(vw != nullptr);
    for (auto& w : vw->Wheels()) {
        auto* s = dynamic_cast<ModuleWheelSuspension*>(w->part->FindModuleOfClass("ModuleWheelSuspension"));
        REQUIRE(s != nullptr);
        ConfigNode node("MODULE");
        s->Save(node);
        REQUIRE(node.GetValuePtr("suspensionPos") != nullptr);
        auto vec = [](std::string t) {  // the saved form "(x, y, z)"
            std::erase(t, '(');
            std::erase(t, ')');
            return KSPUtil::ParseVector3(t);
        };
        const Vector3f saved = vec(*node.GetValuePtr("suspensionPos"));
        const Vector3f savedDefault = vec(*node.GetValuePtr("suspensionDefaultPos"));
        const std::string pivot = s->Get<std::string>("suspensionTransformName");
        const nlohmann::json& nodes = ref["parts"]["roverWheel1"]["nodes"];
        const nlohmann::json* self = nullptr;
        for (const auto& n : nodes) {
            const std::string path = n["path"];
            if (path.substr(path.rfind('/') + 1) == pivot) {
                self = &n;
                break;
            }
        }
        REQUIRE(self != nullptr);
        const std::string path = (*self)["path"];
        const std::string parentPath = path.substr(0, path.rfind('/'));
        const nlohmann::json* parent = nullptr;
        for (const auto& n : nodes)
            if (n["path"] == parentPath) parent = &n;
        REQUIRE(parent != nullptr);
        auto f = [](const nlohmann::json& v) { return std::bit_cast<float>(static_cast<uint32_t>(std::stoul(v.get<std::string>(), nullptr, 16))); };
        const Vector3f prefab(f((*self)["pos"][0]), f((*self)["pos"][1]), f((*self)["pos"][2]));
        CHECK(savedDefault.x == doctest::Approx(prefab.x).epsilon(1e-5));
        CHECK(savedDefault.y == doctest::Approx(prefab.y).epsilon(1e-5));
        CHECK(savedDefault.z == doctest::Approx(prefab.z).epsilon(1e-5));
        // parent part-space pose (ps = position, rotation, scale) applied to the saved local position gives the pivot the wheel collider set
        const auto& ps = (*parent)["ps"];
        const Vector3f pp(f(ps[0]), f(ps[1]), f(ps[2])), sc(f(ps[7]), f(ps[8]), f(ps[9]));
        const Quaternionf pr(f(ps[3]), f(ps[4]), f(ps[5]), f(ps[6]));
        const Vector3f partSpace = pp + pr * Vector3f(sc.x * saved.x, sc.y * saved.y, sc.z * saved.z);
        VehiclePhysics::NativeTransform pt;
        pt.position = w->part->partTransform.position;
        pt.rotation = w->part->partTransform.rotation;
        const Vector3f world = pt.TransformPoint(partSpace);
        REQUIRE(w->Controller() != nullptr);
        const Vector3f expected = w->Controller()->wheelCollider->suspensionPosition();
        MESSAGE("saved local (" << saved.x << ", " << saved.y << ", " << saved.z << ") default (" << savedDefault.x << ", " << savedDefault.y << ", " << savedDefault.z
                                << "), world error " << (world - expected).magnitude() << " m");
        CHECK((world - expected).magnitude() < 2e-3f);
        ++checked;
    }
    CHECK(checked == 4);
}

// ---- the part types no stock craft carries -------------------------------------------------------------------------------------------------
// roverWheel3, GearFixed, GearLarge and miniLandingLeg put into stock crafts in place of the wheel part with the same mounting (part database
// prefabs, their reduced models, the craft's positions; the replaced part's persisted MODULE nodes are dropped, so the prefab values apply)
namespace {

struct Swap {
    const char* craft;
    const char* from;
    const char* to;
    double lower;    // m down in the editor: a shorter part is moved down so that it meets the ground
    int grounded;    // wheels on the ground at rest
    bool bearsAll;   // the wheels carry the whole weight (else the hull takes a share: the swapped part is shorter than the craft was built for)
};

void SwapParts(ConfigNode& craft, const std::string& from, const std::string& to, double lower) {
    std::vector<std::pair<std::string, std::string>> ids;
    for (ConfigNode* part : craft.nodes().GetNodes("PART")) {
        const std::string id = *part->GetValuePtr("part");
        if (id.rfind(from + "_", 0) == 0) {
            ids.emplace_back(id, to + id.substr(from.size()));
            part->RemoveNodes("MODULE");
            if (lower != 0.0) {
                Vector3d pos = ConfigNode::ParseVector3D(*part->GetValuePtr("pos"));
                pos.y -= lower;
                part->values().SetValue("pos", std::to_string(pos.x) + "," + std::to_string(pos.y) + "," + std::to_string(pos.z), std::nullopt, 0, true);
            }
        }
    }
    REQUIRE(!ids.empty());
    for (ConfigNode* part : craft.nodes().GetNodes("PART"))
        for (int v = 0; v < part->values().Count(); ++v) {
            std::string& value = part->values()[v].value;
            for (const auto& [a, b] : ids)
                for (size_t at = value.find(a); at != std::string::npos; at = value.find(a, at + b.size())) value.replace(at, a.size(), b);
        }
}

}  // namespace

TEST_CASE("WP-29f the wheel parts no stock craft carries stand on flat ground: roverWheel3, GearFixed, GearLarge, miniLandingLeg") {
    if (!wp20b::GameAvailable()) return;
    for (const Swap& s : {Swap{"Prospector Rover", "roverWheel1", "roverWheel3", 0.0, 4, true}, Swap{"Aeris 3A", "SmallGearBay", "GearFixed", 1.0, 2, false},
                          Swap{"Aeris 3A", "SmallGearBay", "GearLarge", 0.0, 3, true}, Swap{"Two-Stage Lander", "landingLeg1-2", "miniLandingLeg", 1.0, 4, false}}) {
        CAPTURE(s.to);
        World w;
        LoadedRover r = LoadRover(w, s.craft, false, [&](ConfigNode& c) { SwapParts(c, s.from, s.to, s.lower); });
        auto scene = std::make_unique<RoverScene>(w, RealGeometry());
        scene->Place(r, 0.0, 0.0);
        scene->pad.s.Start(*r.vessel);
        Vessel& v = *r.vessel;
        for (int k = 0; k < 500; ++k) scene->Tick();  // 10 s
        for (Part* p : v.parts)  // legs stored in the craft as retracted: deploy them (ModuleWheelDeployment.cs:775 ActionToggle)
            if (auto* d = dynamic_cast<ModuleWheels::ModuleWheelDeployment*>(p->FindModuleOfClass("ModuleWheelDeployment")))
                if (d->Get<std::string>("stateString") == "Retracted") d->ActionToggle(KSPActionType::Activate);
        SetBrakes(v, true);
        for (int k = 0; k < 750; ++k) scene->Tick();  // 15 s
        VesselWheels* vw = scene->wheels.Find(v);
        REQUIRE(vw != nullptr);
        VesselPhysics* vp = scene->pad.s.bubble.Host().Find(v);
        REQUIRE(vp != nullptr);
        int count = 0, grounded = 0, damaged = 0;
        double force = 0.0, mass = 0.0;
        for (auto& wh : vw->Wheels()) {
            if (wh->part->partInfo->name != s.to) continue;
            ++count;
            if (wh->nativeOn && wh->Controller() != nullptr && wh->Controller()->IsGrounded()) ++grounded;
            if (wh->nativeOn) force += wh->last.suspensionForce;
            if (auto* d = dynamic_cast<ModuleWheelDamage*>(wh->part->FindModuleOfClass("ModuleWheelDamage"))) damaged += d->Get<bool>("isDamaged") ? 1 : 0;
        }
        for (size_t c = 0; c < vp->ClusterCount(); ++c) mass += vp->ClusterMass(c);
        const Vector3d start = VesselCoM(*vp);
        for (int k = 0; k < 250; ++k) scene->Tick();
        const Vector3d drift = VesselCoM(*vp) - start;
        const double g = w.Kerbin().GeeASL * PhysicsGlobals::GravitationalAcceleration;
        MESSAGE(std::string(s.to) << " in " << std::string(s.craft) << ": wheels " << count << " set up " << vw->SetUpCount() << " grounded " << grounded << ", wheel force " << force
                                  << " kN vs weight " << mass * g << " kN, CoM drift over 5 s " << drift.magnitude() * 1e3 << " mm, speed " << VesselVelocity(*vp).magnitude()
                                  << " m/s, damaged " << damaged << ", vessels " << FlightGlobals::Vessels.size());
        CHECK(count >= 3);
        CHECK(vw->SetUpCount() == static_cast<size_t>(count));
        CHECK(grounded == s.grounded);
        CHECK(damaged == 0);
        CHECK(force > 0.0);
        if (s.bearsAll) CHECK(force == doctest::Approx(mass * g).epsilon(0.02));
        CHECK(FlightGlobals::Vessels.size() == 1);
        CHECK(drift.magnitude() < 0.01);
        r.vessel.reset();
        scene.reset();
    }
}
