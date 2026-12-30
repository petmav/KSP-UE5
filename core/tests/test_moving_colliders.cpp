// WP-FIX-17: the colliders of a part follow its model (ksp/host/moving_colliders.hpp, VesselPhysics::SetPartColliderPoses). SYNTHETIC models only (written here); the
// part they are put on is a part of the mirror. Expected poses come from the test's own arithmetic on the synthetic model, in float64. The same through the flight
// host, with saves, loads and warps: tests/capi/capi_moving_colliders.c. WP-FIX-19: lamps, a rebuild within a tick; variants and flags: tests/capi/capi_switched_colliders.c.
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "physics_bubble_fixture.hpp"

#include "ksp/config/config_node.hpp"
#include "ksp/host/debris_pieces.hpp"
#include "ksp/host/model_rules.hpp"
#include "ksp/host/moving_colliders.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/parts/compound_part.hpp"
#include "ksp/parts/mu_model.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/parts/part_visuals.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/unity/quaternion_native.hpp"

using namespace ksp;
using namespace ksp::physics;
using ksp::host::MovingColliders;
using ksp::host::PartModelHost;

namespace {

constexpr double kDeg = 0.017453292519943295;

mu::AnimCurve Line(const std::string& path, const std::string& property, float from, float to) {
    mu::AnimCurve c;
    c.path = path;
    c.property = property;
    const float slope = to - from;
    c.keys = {{0.0f, from, slope, slope, 0}, {1.0f, to, slope, slope, 0}};
    return c;
}
mu::ColliderChunk Chunk(mu::ColliderKind kind, mu::EntryType entry) {
    mu::ColliderChunk c;
    c.kind = kind;
    c.entry = entry;
    return c;
}
mu::ColliderChunk Box(const Vector3f& size, const Vector3f& center) {
    mu::ColliderChunk c = Chunk(mu::ColliderKind::Box, mu::EntryType::BoxCollider);
    c.size = size;
    c.center = center;
    return c;
}
mu::ColliderChunk Mesh(const Vector3f& lo, const Vector3f& hi) {
    mu::ColliderChunk c = Chunk(mu::ColliderKind::Mesh, mu::EntryType::MeshCollider);
    for (int i = 0; i < 8; ++i) c.mesh.vertices.emplace_back((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
    return c;
}

// A vessel of three stock parts at rest at the origin of the physics frame, the synthetic model on its root part; no gravity
struct Scene {
    wp20b::World w;
    std::shared_ptr<mu::Model> model = std::make_shared<mu::Model>();
    std::shared_ptr<PartModelPrototype> prototype = std::make_shared<PartModelPrototype>();
    std::unique_ptr<MuPartColliders> shapes;
    std::unique_ptr<MovingColliders> movers;
    std::unique_ptr<PartModelHost> models;
    std::unique_ptr<wp19b::BubbleScene> bubble;
    std::unique_ptr<Vessel> v;
    Part* part = nullptr;
    VesselPhysics* vp = nullptr;

    // `moves`: the nodes below the model's root; `curves`: the clip "move", one second long
    // `dress`: what is done to the part before its body is made
    Scene(std::vector<mu::Node> nodes, std::vector<mu::AnimCurve> curves, const std::function<void(Part&)>& dress = {}) {
        model->root.name = "model";
        model->root.children = std::move(nodes);
        mu::AnimClip clip;
        clip.name = "move";
        clip.curves = std::move(curves);
        if (!clip.curves.empty()) {
            mu::AnimationChunk animation;
            animation.clips.push_back(clip);
            model->root.animations.push_back(animation);
        }
        mu::ModelInstance mi;
        mi.model = model.get();
        prototype->models.push_back(model);
        prototype->rig = mu::PartModelRig::Build(1.0f, {mi});
        shapes = std::make_unique<MuPartColliders>([this](const std::string&) { return std::static_pointer_cast<const mu::Model>(model); });
        PhysicsBubbleOptions o;
        o.vessel.colliders = [this](const Part& p) {
            std::vector<ColliderProxy> now;
            return movers->Colliders(p, now) ? now : DragCubeColliderProxy(p);
        };
        o.vessel.mutableColliders = o.vessel.keepInertia = [this](const Part& p) { return movers->Moves(p); };
        bubble = std::make_unique<wp19b::BubbleScene>(w, o);
        models = std::make_unique<PartModelHost>([this](const Part& p) { return &p == part ? prototype : nullptr; }, &bubble->bubble);
        movers = std::make_unique<MovingColliders>(*models, *shapes, bubble->bubble);
        movers->Install();
        v = w.CraftHead("PhysProf-S", 3);
        part = v->rootPart;
        v->packed = false;
        if (dress) dress(*part);
        vp = &bubble->bubble.Host().Create(*v, VesselPose{});
    }
    ~Scene() {
        bubble->bubble.Host().DestroyAll();
        movers.reset();
        v.reset();
    }
    PhysicsWorld& World() { return bubble->world; }
    mu::PartModelRig& Rig() { return *models->LiveRig(*part); }
    void Sample(float t) { Rig().SampleClip(0, 0, t); }
    void Tick(int n = 1) {
        for (int i = 0; i < n; ++i) bubble->bubble.physicsStep(0.02f);
    }
    // the part's body
    BodyId Body() { return vp->ClusterBody(static_cast<size_t>(vp->ClusterOf(*part))); }
    // where the ray from `from` along `dir` (part space, the part stands at the physics frame's origin or moved with its body) meets the vessel; -1: nowhere
    double Ray(const Vector3d& from, const Vector3d& dir, double length = 50.0) {
        const PartPhysicsState s = vp->PartState(*part);
        const auto hit = World().RayCastIgnoring(s.position + s.rotation * from, s.rotation * dir, length, PhysicsWorld::kLayerAll, {});
        return hit.hit ? hit.distance : -1.0;
    }
};

mu::Node Node(const std::string& name, const Vector3f& position, std::vector<mu::ColliderChunk> colliders) {
    mu::Node n;
    n.name = name;
    n.position = position;
    n.colliders = std::move(colliders);
    return n;
}

}  // namespace

TEST_CASE("WP-FIX-17 every kind of collider is where its transform is, in the body too, and a model at rest costs no work") {
    if (!wp20b::GameAvailable()) return;
    // the four kinds on one arm, 40 m to the side of the craft, the arm on a turned and scaled parent
    mu::Node arm = Node("arm", Vector3f(0.0f, 1.0f, 0.0f), {Box(Vector3f(2, 1, 1), Vector3f(3, 0, 0)), Mesh(Vector3f(5, -1, -1), Vector3f(6, 1, 1))});
    mu::ColliderChunk ball = Chunk(mu::ColliderKind::Sphere, mu::EntryType::SphereCollider);
    ball.radius = 0.5f;
    ball.center = Vector3f(8, 0, 0);
    mu::ColliderChunk pill = Chunk(mu::ColliderKind::Capsule, mu::EntryType::CapsuleCollider2);
    pill.radius = 0.5f;
    pill.height = 3.0f;
    pill.center = Vector3f(10, 0, 0);
    arm.colliders.push_back(ball);
    arm.colliders.push_back(pill);
    mu::Node mount = Node("mount", Vector3f(40.0f, 0.0f, 0.0f), {Box(Vector3f(1, 1, 1), Vector3f())});
    const double tilt = 30.0 * kDeg;
    mount.rotation = Quaternionf(0.0f, 0.0f, static_cast<float>(std::sin(0.5 * tilt)), static_cast<float>(std::cos(0.5 * tilt)));
    mount.scale = Vector3f(2.0f, 2.0f, 2.0f);
    mount.children.push_back(arm);
    // the arm turns by 90 degrees about z in one second
    const float h = static_cast<float>(std::sqrt(0.5));
    Scene s({mount}, {Line("mount/arm", "m_LocalRotation.x", 0, 0), Line("mount/arm", "m_LocalRotation.y", 0, 0), Line("mount/arm", "m_LocalRotation.z", 0, h),
                      Line("mount/arm", "m_LocalRotation.w", 1, h)});
    REQUIRE(s.movers->Moves(*s.part));
    CHECK(!s.movers->Moves(*s.v->parts[1]));
    const float mass = s.vp->PartMass(*s.part);
    const Vector3f inertia = s.vp->PartInertia(*s.part);
    for (const float t : {0.0f, 0.25f, 0.5f, 1.0f}) {
        s.Sample(t);
        s.Tick();
        std::vector<ColliderProxy> now;
        REQUIRE(s.movers->Colliders(*s.part, now));
        REQUIRE(now.size() == 5);
        // the angle of the arm: two quaternion components on straight lines, normalised
        const double z = t * h, w = 1.0 + t * (h - 1.0), a = tilt + 2.0 * std::atan2(z, w);
        const auto at = [&](double x) {  // the point x on the arm's axis, in part space
            return Vector3d(40.0 + 2.0 * (-std::sin(tilt) + x * std::cos(a)), 2.0 * (std::cos(tilt) + x * std::sin(a)), 0.0);
        };
        const double middle[5] = {0.0, 3.0, 5.5, 8.0, 10.0};
        for (size_t k = 0; k < 5; ++k) {
            CAPTURE(t);
            CAPTURE(k);
            Vector3d c(now[k].center);
            if (now[k].kind == ShapeKind::ConvexHull) c += QuaternionD(now[k].rotation) * Vector3d(11.0, 0.0, 0.0);  // its frame is the arm's
            const Vector3d want = k == 0 ? Vector3d(40.0, 0.0, 0.0) : at(middle[k]);
            CHECK((c - want).magnitude() < 2e-5);
            // the body: a ray straight across the arm at the collider's middle meets the surface half a width before the axis (the mount's box from below: the
            // arm swings over it)
            const double b = k == 0 ? tilt + 180.0 * kDeg : a;
            const Vector3d side(-std::sin(b), std::cos(b), 0.0);
            const double hit = s.Ray(want + side * 10.0, side * -1.0);
            CHECK(hit == doctest::Approx(10.0 - (k == 4 ? 3.0 : (k == 2 ? 2.0 : 1.0))).epsilon(1e-4));
        }
    }
    CHECK(s.movers->stats().moved == 3);
    CHECK(s.movers->stats().rebuilds == 0);
    CHECK(s.vp->PartMass(*s.part) == mass);
    CHECK(s.vp->PartInertia(*s.part) == inertia);
    // at rest: nothing is looked at; a movement below the slack is not handed over, and adds up
    const uint64_t looked = s.movers->stats().looked, moved = s.movers->stats().moved;
    s.Tick(20);
    CHECK(s.movers->stats().looked == looked);
    int handed = 0;
    for (int i = 1; i <= 40; ++i) {
        s.Sample(1.0f - 2.0e-6f * static_cast<float>(i));
        s.Tick();
        handed = static_cast<int>(s.movers->stats().moved - moved);
    }
    CHECK(handed >= 1);
    CHECK(handed < 20);
}

TEST_CASE("WP-FIX-17 a shape that moves pushes a free body without giving it speed, and holds it while it stays") {
    if (!wp20b::GameAvailable()) return;
    // a plate 20 m over the craft that rises 1 m in 1 s, a light free box standing on it; no gravity
    Scene s({Node("plate", Vector3f(0.0f, 20.0f, 0.0f), {Box(Vector3f(4.0f, 0.2f, 4.0f), Vector3f())})}, {Line("plate", "m_LocalPosition.y", 20.0f, 21.0f), Line("plate", "m_LocalPosition.x", 0.0f, 0.0f),
                                                                                                          Line("plate", "m_LocalPosition.z", 0.0f, 0.0f)});
    s.Sample(0.0f);
    s.Tick();
    BodyDesc d;
    d.shape = ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f));
    d.position = Vector3d(0.0, 20.6, 0.0);
    d.mass = 0.001f;
    const BodyId box = s.World().CreateBody(d);
    const auto height = [&] { return s.World().GetPosition(box).y - s.vp->PartState(*s.part).position.y - 20.0; };  // over the plate's first place
    double fastest = 0.0, deepest = 0.0;
    for (int i = 1; i <= 50; ++i) {
        const float t = static_cast<float>(i) / 50.0f;
        s.Sample(t);
        s.Tick();
        fastest = std::max(fastest, s.World().GetLinearVelocity(box).magnitude());
        deepest = std::max(deepest, static_cast<double>(t) + 0.6 - height());
    }
    INFO("fastest ", fastest, " m/s, deepest ", deepest, " m");
    CHECK(fastest < 0.01);  // the plate went at 1 m/s; the body gets none of it (PhysX: a moved child shape has no velocity)
    CHECK(deepest < 0.1);
    s.Tick(100);
    const double y = height();
    CHECK(y > 1.6 - 0.03);  // pushed out to Jolt's penetration slop (0.02 m)
    CHECK(y < 1.6 + 0.01);
    CHECK(s.World().GetLinearVelocity(box).magnitude() < 0.01);
}

TEST_CASE("WP-FIX-17 an inactive or lost transform takes its collider away; mass, tensor and speed of the part stay") {
    if (!wp20b::GameAvailable()) return;
    Scene s({Node("door", Vector3f(40.0f, 0.0f, 0.0f), {Mesh(Vector3f(-1, -1, -1), Vector3f(1, 1, 1))}), Node("wall", Vector3f(0.0f, 0.0f, 0.0f), {Box(Vector3f(1, 1, 1), Vector3f())})},
            {Line("door", "m_LocalPosition.y", 0.0f, 10.0f), Line("door", "m_LocalPosition.x", 40.0f, 40.0f), Line("door", "m_LocalPosition.z", 0.0f, 0.0f)});
    s.Sample(0.0f);
    s.Tick();
    const Vector3f inertia = s.vp->PartInertia(*s.part);
    const Vector3d up(0, 1, 0);
    CHECK(s.Ray(Vector3d(40.0, 20.0, 0.0), up * -1.0) == doctest::Approx(19.0).epsilon(1e-4));
    s.Sample(1.0f);
    s.Tick();
    CHECK(s.Ray(Vector3d(40.0, 20.0, 0.0), up * -1.0) == doctest::Approx(9.0).epsilon(1e-4));
    // the vessel turns and flies; the door goes: one new body, with the momentum
    const int c = s.vp->ClusterOf(*s.part);
    s.World().SetLinearVelocity(s.Body(), Vector3d(3.0, -1.0, 0.5));
    s.World().SetAngularVelocity(s.Body(), Vector3d(0.0, 0.2, 0.1));
    s.Tick();
    const Vector3d v0 = s.vp->ClusterVelocity(static_cast<size_t>(c)), w0 = s.vp->ClusterAngularVelocity(static_cast<size_t>(c));
    const int door = s.Rig().Find("door");
    s.Rig().SetActive(door, false);
    s.Tick();
    CHECK(s.movers->stats().rebuilds == 1);
    CHECK(s.Ray(Vector3d(40.0, 20.0, 0.0), up * -1.0) < 0.0);
    CHECK((s.vp->ClusterVelocity(static_cast<size_t>(s.vp->ClusterOf(*s.part))) - v0).magnitude() < 1e-5);
    CHECK((s.vp->ClusterAngularVelocity(static_cast<size_t>(s.vp->ClusterOf(*s.part))) - w0).magnitude() < 1e-3);
    CHECK(s.vp->PartInertia(*s.part) == inertia);  // Part.cs:1890: read once
    s.Rig().SetActive(door, true);
    s.Tick();
    CHECK(s.movers->stats().rebuilds == 2);
    CHECK(s.Ray(Vector3d(40.0, 20.0, 0.0), up * -1.0) == doctest::Approx(9.0).epsilon(1e-4));
    s.part->model->Detach(door);  // debris of its own (ModuleDeployablePart.cs:983)
    s.Tick();
    CHECK(s.movers->stats().rebuilds == 3);
    CHECK(s.Ray(Vector3d(40.0, 20.0, 0.0), up * -1.0) < 0.0);
    CHECK(s.vp->PartInertia(*s.part) == inertia);
}

TEST_CASE("WP-FIX-17 a collider an animation scales gets its new size without a new body") {
    if (!wp20b::GameAvailable()) return;
    std::vector<mu::AnimCurve> curves;
    for (const char* axis : {"x", "y", "z"}) curves.push_back(Line("shield", std::string("m_LocalScale.") + axis, 0.001f, axis[0] == 'y' ? 1.0f : 5.0f));
    Scene s({Node("shield", Vector3f(40.0f, 0.0f, 0.0f), {Mesh(Vector3f(-1, -1, -1), Vector3f(1, 1, 1)), Box(Vector3f(1, 1, 1), Vector3f(0, 4, 0))})}, curves);
    s.Sample(0.0f);
    s.vp->Rebuild();
    const BodyId body = s.Body();
    for (const float t : {0.2f, 0.5f, 1.0f, 0.3f}) {
        s.Sample(t);
        s.Tick();
        CAPTURE(t);
        const double sx = 0.001 + t * 4.999, sy = 0.001 + t * 0.999;
        CHECK(s.Ray(Vector3d(20.0, 0.0, 0.0), Vector3d(1, 0, 0)) == doctest::Approx(20.0 - sx).epsilon(1e-3));       // the mesh, |x| <= 1
        CHECK(s.Ray(Vector3d(20.0, 4.0 * sy, 0.0), Vector3d(1, 0, 0)) == doctest::Approx(20.0 - 0.5 * sx).epsilon(1e-3));  // the box, |x| <= 0.5
    }
    CHECK(s.movers->stats().rebuilds == 0);
    CHECK(s.Body() == body);
}

TEST_CASE("WP-FIX-19 a collider that goes in the middle of a tick does not cost the vessel the forces of that tick") {
    if (!wp20b::GameAvailable()) return;
    // red before: the body was made again after the forces of the tick were handed to it and before the step: one tick without gravity, drag and thrust
    double pushed[2] = {};
    for (const bool goes : {false, true}) {
        Scene s({Node("door", Vector3f(40.0f, 0.0f, 0.0f), {Mesh(Vector3f(-1, -1, -1), Vector3f(1, 1, 1))}), Node("wall", Vector3f(0.0f, 0.0f, 0.0f), {Box(Vector3f(1, 1, 1), Vector3f())})},
                {Line("door", "m_LocalPosition.y", 0.0f, 10.0f), Line("door", "m_LocalPosition.x", 40.0f, 40.0f), Line("door", "m_LocalPosition.z", 0.0f, 0.0f)});
        s.Sample(0.0f);
        s.Tick();
        const Vector3d v0 = s.World().GetLinearVelocity(s.Body());
        const int ticks = 10;
        for (int i = 0; i < ticks; ++i) {
            if (goes && i == 4) s.Rig().SetActive(s.Rig().Find("door"), false);
            s.vp->AddForce(*s.part, Vector3d(0.0, 0.0, 3.0));
            s.vp->IntegratePartBuffers(Vector3d(0.0, -9.81, 0.0));
            s.Tick();
        }
        CAPTURE(goes);
        CHECK(s.movers->stats().rebuilds == (goes ? 1u : 0u));
        const Vector3d dv = s.World().GetLinearVelocity(s.Body()) - v0;
        CHECK(dv.y == doctest::Approx(-9.81 * 0.02 * ticks).epsilon(2e-3));
        CHECK(dv.z == doctest::Approx(3.0 * 0.02 * ticks / s.World().GetMass(s.Body())).epsilon(2e-3));
        pushed[goes ? 1 : 0] = dv.z;
    }
    CHECK(pushed[1] == doctest::Approx(pushed[0]).epsilon(1e-3));
}

TEST_CASE("WP-FIX-19 a lamp that can be aimed: the transforms and their colliders turn with the two sliders, inside their limits") {
    if (!wp20b::GameAvailable()) return;
    // ModuleLight.cs:419: the foot turns about y, the lamp on it about x; the lamp's box is 2 m along its z axis
    mu::Node lamp = Node("Lamp", Vector3f(0.0f, 1.0f, 0.0f), {Box(Vector3f(0.4f, 0.4f, 0.4f), Vector3f(0, 0, 2))});
    mu::Node foot = Node("foot", Vector3f(40.0f, 0.0f, 0.0f), {});
    foot.children.push_back(lamp);
    Scene s({foot}, {}, [](Part& p) {
        ConfigNode::NodePtr n = ConfigNode::Parse("name = ModuleLight\nmovementRotateTransformName = foot\ncanRotate = true\nrotateAxisName = Y\nmovementPitchTransformName = Lamp\n"
                                                  "canPitch = true\npitchAxisName = X-\nrotateMin = 0\nrotateMax = 360\npitchMin = -20\npitchMax = 30\n");
        REQUIRE(n != nullptr);
        REQUIRE(p.AddModule(*n) != nullptr);
    });
    PartModule* light = s.part->FindModuleOfClass("ModuleLight");
    REQUIRE(light != nullptr);
    CHECK(s.movers->Moves(*s.part));
    struct Case {
        float turn, tilt, tilted;  // the slider values, the tilt after its limits
    };
    for (const Case c : {Case{0, 0, 0}, Case{90, 0, 0}, Case{90, 30, 30}, Case{215, -20, -20}, Case{10, 80, 30}}) {
        light->Set<float>("rotationAngle", c.turn);
        light->Set<float>("pitchAngle", c.tilt);
        s.models->Collect(*s.part);
        s.Tick();
        std::vector<ColliderProxy> now;
        REQUIRE(s.movers->Colliders(*s.part, now));
        REQUIRE(now.size() == 1);
        // left-handed axes, the pitch axis is "X-": a positive angle lifts the lamp's z axis
        const double a = c.turn * kDeg, b = c.tilted * kDeg;
        const Vector3d dir(std::sin(a) * std::cos(b), std::sin(b), std::cos(a) * std::cos(b));
        const Vector3d want = Vector3d(40.0, 1.0, 0.0) + dir * 2.0;
        CAPTURE(c.turn);
        CAPTURE(c.tilt);
        CHECK((Vector3d(now[0].center) - want).magnitude() < 2e-5);
        CHECK(s.Ray(want + dir * 10.0, dir * -1.0) == doctest::Approx(9.8).epsilon(1e-4));
    }
    CHECK(s.movers->stats().rebuilds == 0);
}

TEST_CASE("WP-FIX-19 a panel that is out breaks when it hits something faster than its impactResistance, a folded one takes more") {
    if (!wp20b::GameAvailable()) return;
    // ModuleDeployablePart.cs:854; red before: nothing told the module of a contact
    struct Case {
        bool out;
        double speed;
        bool breaks;
    };
    for (const Case c : {Case{true, 1.5, false}, Case{true, 3.0, true}, Case{false, 3.0, false}, Case{false, 6.0, true}}) {
        CAPTURE(c.out);
        CAPTURE(c.speed);
        Scene s({Node("panel", Vector3f(40.0f, 0.0f, 0.0f), {Box(Vector3f(4, 0.2f, 1), Vector3f())})},
                {Line("panel", "m_LocalPosition.x", 40.0f, 40.0f), Line("panel", "m_LocalPosition.y", 0.0f, 10.0f), Line("panel", "m_LocalPosition.z", 0.0f, 0.0f)}, [](Part& p) {
            ConfigNode::NodePtr n = ConfigNode::Parse("name = ModuleDeployableSolarPanel\nisTracking = True\nisBreakable = True\nimpactResistance = 2\nimpactResistanceRetracted = 5\n");
            REQUIRE(n != nullptr);
            REQUIRE(p.AddModule(*n) != nullptr);
        });
        auto* panel = dynamic_cast<ModuleDeployablePart*>(s.part->FindModuleOfClass("ModuleDeployableSolarPanel"));
        REQUIRE(panel != nullptr);
        panel->hasPivot = true;
        panel->Set<bool>("useAnimation", false);  // it has no clip: OnStart finds that out (ModuleDeployablePart.cs, FindAnimations), this one is not started
        s.part->fields.packed = false;  // a part on rails cannot break (ModuleDeployablePart.cs:965)
        const auto before = c.out ? ModuleDeployablePart::DeployState::EXTENDED : ModuleDeployablePart::DeployState::RETRACTED;
        panel->set_deployState(before);
        s.Sample(0.0f);
        s.Tick();
        CHECK(s.Ray(Vector3d(50.0, 0.0, 0.0), Vector3d(-1, 0, 0)) == doctest::Approx(8.0).epsilon(1e-4));
        BodyDesc wall;
        wall.motion = MotionType::Static;
        wall.shape = ShapeDesc::Box(Vector3f(0.5f, 60.0f, 60.0f));
        wall.position = Vector3d(43.0, 0.0, 0.0);
        s.World().CreateBody(wall);
        s.World().SetLinearVelocity(s.Body(), Vector3d(c.speed, 0.0, 0.0));
        for (double way = 0.0; way < 0.9; way += 0.02 * c.speed) s.bubble->bubble.PhysicsStep();
        // it got there. The arm is long, the joints to the other two parts may break: the part has another body then
        VesselPhysics* now = s.bubble->bubble.Host().Find(*s.part->vessel);
        REQUIRE(now != nullptr);
        CHECK(now->PartState(*s.part).position.x > 0.4);
        CHECK(now->PartState(*s.part).position.x < 0.6);
        CHECK(panel->deployState() == (c.breaks ? ModuleDeployablePart::DeployState::BROKEN : before));
        CHECK(s.part->State() != PartStates::DEAD);
    }
}

TEST_CASE("WP-UE-62 a panel that breaks leaves the part as pieces of its own, one per renderer, that fall") {
    if (!wp20b::GameAvailable()) return;
    // ModuleDeployablePart.cs:963 breakPanels, :943 recurse: a body per renderer below the pivot
    mu::Node wing = Node("wing", Vector3f(2.0f, 0.0f, 0.0f), {});
    wing.meshRenderers.emplace_back();
    wing.renderSize = Vector3f(2.0f, 0.1f, 1.0f);  // PartModelPrototype::StripRenderData's box
    mu::Node tip = Node("tip", Vector3f(2.0f, 0.0f, 0.0f), {Box(Vector3f(1.0f, 0.1f, 1.0f), Vector3f())});
    tip.meshRenderers.emplace_back();
    wing.children = {tip};
    mu::Node pivot = Node("pivot", Vector3f(40.0f, 0.0f, 0.0f), {});
    pivot.children = {wing};
    Scene s({pivot}, {}, [](Part& p) {
        ConfigNode::NodePtr n = ConfigNode::Parse("name = ModuleDeployableSolarPanel\nisBreakable = True\npivotName = pivot\nsubPartMass = 0.02\npanelDrag = 1\n");
        REQUIRE(n != nullptr);
        REQUIRE(p.AddModule(*n) != nullptr);
    });
    auto* panel = dynamic_cast<ModuleDeployablePart*>(s.part->FindModuleOfClass("ModuleDeployableSolarPanel"));
    REQUIRE(panel != nullptr);
    panel->hasPivot = true;
    panel->Set<bool>("useAnimation", false);
    s.part->fields.packed = false;
    s.Tick();
    s.models->Install();  // the module hooks (ModuleDeployablePart.cs:963 in the flight scene)
    REQUIRE(s.models->Debris() != nullptr);
    CHECK(s.models->Debris()->Pieces().empty());
    s.World().SetLinearVelocity(s.Body(), Vector3d(0.0, 0.0, 3.0));
    s.bubble->bubble.PhysicsStep();
    panel->breakPanels();
    CHECK(panel->deployState() == ModuleDeployablePart::DeployState::BROKEN);
    const auto& pieces = s.models->Debris()->Pieces();
    REQUIRE(pieces.size() == 2);
    std::vector<Vector3d> at;
    for (const auto& piece : pieces) {
        REQUIRE(piece.nodes.size() == 1);
        CHECK(s.World().GetMass(piece.id) == doctest::Approx(0.02));
        CHECK(piece.body->origDrag == 1.0f);
        at.push_back(s.World().GetPosition(piece.id));
    }
    // the last renderer first, as KSP converts them; each about its own collider, 4 and 2 m along the pivot's arm
    CHECK(at[0].x == doctest::Approx(44.0).epsilon(1e-3));
    CHECK(at[1].x == doctest::Approx(42.0).epsilon(1e-3));
    for (const auto& piece : pieces) CHECK(s.World().GetLinearVelocity(piece.id).z == doctest::Approx(3.0).epsilon(0.5));  // the part's speed, and 0 or 1 of KSP's throw (:985)
    for (int i = 0; i < 50; ++i) s.bubble->bubble.PhysicsStep();
    CHECK(s.World().GetPosition(pieces[0].id).z - at[0].z > 2.0);
}

TEST_CASE("WP-UE-62 the colour curves of a clip are the part's glow at the time the clip was sampled") {
    if (!wp20b::GameAvailable()) return;
    // ModuleAnimateHeat / FXModuleAnimateThrottle drive an Animation; Unity writes its material curves to the renderers
    mu::AnimCurve red = Line("nozzle", "_EmissiveColor.r", 0.0f, 1.0f), green = Line("nozzle", "_EmissiveColor.g", 0.0f, 0.5f), shine = Line("nozzle", "_Shininess", 0.0f, 1.0f);
    red.type = green.type = shine.type = static_cast<int32_t>(mu::AnimationType::Material);
    Scene s({Node("nozzle", Vector3f(), {})}, {red, green, shine});
    PartModel& model = s.models->ModelOf(*s.part);
    std::vector<MaterialColor> colors;
    model.AnimatedColors(colors);
    CHECK(colors.empty());  // never sampled: the material keeps its own
    model.SampleState(0, "move", 0.5f);
    model.AnimatedColors(colors);
    REQUIRE(colors.size() == 1);
    CHECK(colors[0].property == "_EmissiveColor");
    CHECK(model.Rig().At(colors[0].node).name == "nozzle");
    CHECK(colors[0].color.r == doctest::Approx(0.5f));
    CHECK(colors[0].color.g == doctest::Approx(0.25f));
    CHECK(colors[0].color.b == 0.0f);
    CHECK(colors[0].color.a == 1.0f);
}

// CompoundParts/CModuleLinkedMesh.cs:95, :130, :179: the far end of a strut is off until it has a target, then it stands at the target
TEST_CASE("WP-FIX-26 the sphere at a strut's far end is at the strut's target, and nowhere without one") {
    if (!wp20b::GameAvailable()) return;
    wp20b::World w;
    auto v = w.CraftHead("PhysProf-S", 3);
    const AvailablePart* info = w.data.parts.getPartInfoByName("strutConnector");
    REQUIRE(info != nullptr);
    const auto made = Part::Instantiate(*info->partPrefab);
    auto* strut = dynamic_cast<CompoundPart*>(made.get());
    REQUIRE(strut != nullptr);
    REQUIRE(strut->FindModuleOfClass("CModuleLinkedMesh") != nullptr);
    strut->vessel = v.get();
    mu::Model model;
    model.root = Node("strutConnector", Vector3f(), {});
    mu::ColliderChunk ball = Chunk(mu::ColliderKind::Sphere, mu::EntryType::SphereCollider);
    ball.radius = 0.08f;
    mu::Node main = Node("obj_mainAnchor", Vector3f(), {ball}), far = Node("obj_targetAnchor", Vector3f(-1.0f, 0.5f, 0.0f), {});
    far.children.push_back(Node("obj_targetCollider", Vector3f(0.25f, 0.0f, 0.0f), {ball}));
    model.root.children = {main, far, Node("obj_strut", Vector3f(), {})};
    mu::ModelInstance mi;
    mi.model = &model;
    const mu::PartModelRig prefab = mu::PartModelRig::Build(1.0f, {mi});
    strut->compoundFields.targetPosition = Vector3f(0.0f, -2.0f, 3.0f);
    strut->compoundFields.targetRotation = UnityNative::Euler(Vector3f(0.0f, 90.0f, 0.0f));  // turns +x to -z
    const auto spheres = [&](bool applies) {
        mu::PartModelRig rig = prefab;
        CHECK(ksp::host::PoseLinkedMesh(*strut, rig) == applies);
        return ProxiesFromShapes(rig.Colliders(true));
    };
    // before OnStart: as in the file
    strut->fields.started = false;
    CHECK(spheres(false).size() == 2);
    strut->fields.started = true;
    // no target: only the near end
    CHECK(spheres(true).size() == 1);
    strut->target = v->parts[1];
    CHECK(spheres(true).size() == 1);  // not attached
    strut->set_attachState(CompoundPart::AttachState::Attached);
    const std::vector<ColliderProxy> linked = spheres(true);
    REQUIRE(linked.size() == 2);
    CHECK((linked[0].center - Vector3f()).magnitude() < 1e-6f);
    CHECK((linked[1].center - Vector3f(0.0f, -2.0f, 2.75f)).magnitude() < 1e-6f);
    // a target of another vessel (the joint is cut, the link not yet)
    auto other = w.CraftHead("PhysProf-S", 1);
    strut->target = other->rootPart;
    CHECK(spheres(true).size() == 1);
    strut->target = nullptr;
    strut->set_attachState(CompoundPart::AttachState::Detached);
}

// PartLoader.cs:934-935 and :1426-1428: the two icon tags of a .mu node
TEST_CASE("WP-UE-62 an Icon_Only object is no part of the part, an Icon_Hidden one is") {
    mu::Node sample = Node("ExampleFairing", Vector3f(), {Box(Vector3f(1.0f, 1.0f, 1.0f), Vector3f())});
    sample.tag = "Icon_Only";
    sample.meshRenderers.emplace_back();
    mu::Node under = Node("under", Vector3f(), {Box(Vector3f(1.0f, 1.0f, 1.0f), Vector3f())});
    sample.children = {under};
    mu::Node flag = Node("flag", Vector3f(), {Box(Vector3f(1.0f, 1.0f, 1.0f), Vector3f())});
    flag.tag = "Icon_Hidden";
    flag.meshRenderers.emplace_back();
    flag.children = {Node("pole", Vector3f(), {})};
    mu::Node bare = Node("bare", Vector3f(), {});
    bare.tag = "Icon_Hidden";  // no renderer of its own: StripComponent finds nothing to start from
    bare.children = {Node("kept", Vector3f(), {})};
    mu::Model model;
    model.root = Node("root", Vector3f(), {});
    model.root.children = {sample, flag, bare};
    mu::ModelInstance mi;
    mi.model = &model;
    const mu::PartModelRig rig = mu::PartModelRig::Build(1.0f, {mi});
    const auto at = [&](const char* name) -> const mu::RigNode& { return rig.At(rig.Find(name)); };
    CHECK(at("ExampleFairing").iconOnly);
    CHECK(at("under").iconOnly);
    CHECK_FALSE(at("flag").iconOnly);
    CHECK(at("flag").iconHidden);
    CHECK(at("pole").iconHidden);
    CHECK_FALSE(at("bare").iconHidden);
    CHECK_FALSE(at("kept").iconHidden);
    CHECK(rig.Colliders(false).size() == 1);  // the flag's
    mi.iconHidden = true;                     // MODEL iconHidden (PartLoader.cs:1846): the instance and its direct children
    const mu::PartModelRig hidden = mu::PartModelRig::Build(1.0f, {mi});
    CHECK(hidden.At(hidden.Find("flag")).iconHidden);
}
