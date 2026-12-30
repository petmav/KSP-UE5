// WP-FIX-19: the colliders of a procedural fairing and its panels after the jettison (ksp/host/fairing_colliders.hpp). The fairing is put on a part of the mirror with
// cross sections made here; the shell stands 10 m over the craft (module field `pivot`) so that nothing but its own colliders is near. Expected numbers are the
// test's own arithmetic on the cross sections. On the launch pad, with saves and loads: tests/capi/capi_fairing.c.
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "physics_bubble_fixture.hpp"

#include "ksp/config/config_node.hpp"
#include "ksp/host/fairing_colliders.hpp"
#include "ksp/host/fairing_panels.hpp"
#include "ksp/modules/fairing_panel.hpp"
#include "ksp/modules/module_procedural_fairing.hpp"
#include "ksp/physics/physical_object.hpp"

using namespace ksp;
using namespace ksp::physics;
using ksp::host::FairingColliders;

namespace {

constexpr double kPi = 3.14159265358979323846, kDeg = kPi / 180.0;
constexpr double kBase = 10.0;  // the pivot's height
constexpr double kWall = 0.1;   // FairingPanel.cs:51 wallThickness

struct Section {
    double h, r;
};
// a cylinder of 1 m radius and 2 m height, a cone, and a nose cone over the last section (its radius is capRadius)
const std::vector<Section> kClosed = {{0.0, 1.0}, {2.0, 1.0}, {3.0, 0.2}};
const std::vector<Section> kOpen = {{0.0, 1.0}, {2.0, 1.0}};

// what the part's cfg says (fairingSize1.cfg but for the pivot)
const char* const kConfig = "name = ModuleProceduralFairing\nnSides = 30\nnCollidersPerXSection = 6\npivot = 0,10,0\naxis = 0,1,0\nbaseRadius = 0.625\nmaxRadius = 1.5\n"
                            "capRadius = 0.2\nxSectionHeightMin = 0.2\nxSectionHeightMax = 2\nedgeSlide = 0.15\nedgeWarp = 0\nnoseTip = 0.7\nUnitAreaMass = 0.01\n";

ConfigNode::NodePtr FairingNode(const std::vector<Section>& sections, bool clamshell) {
    std::string s = std::string(kConfig) + "nArcs = 2\n";
    s += std::string("useClamshell = ") + (clamshell ? "True" : "False") + "\nisCapped = " + (sections.size() > 2 ? "True" : "False") + "\nfsm = st_idle\n";
    for (const Section& x : sections) s += "XSECTION\n{\n\th = " + std::to_string(x.h) + "\n\tr = " + std::to_string(x.r) + "\n}\n";
    ConfigNode::NodePtr n = ConfigNode::Parse(s);
    REQUIRE(n != nullptr);
    return n;
}

// one stock part at rest at the origin of the physics frame with the fairing on it; no gravity
struct Scene {
    wp20b::World w;
    std::unique_ptr<FairingColliders> fairings;
    std::unique_ptr<wp19b::BubbleScene> bubble;
    std::unique_ptr<Vessel> v;
    Part* part = nullptr;
    ModuleProceduralFairing* fairing = nullptr;

    // `saved`: loaded into the module after its cfg `node`
    explicit Scene(const ConfigNode::NodePtr& node, const ConfigNode* saved = nullptr) {
        PhysicsBubbleOptions o;
        o.vessel.colliders = [this](const Part& p) {
            std::vector<ColliderProxy> c = DragCubeColliderProxy(p);
            fairings->Append(p, c);
            return c;
        };
        o.vessel.keepInertia = [](const Part& p) { return FairingColliders::Of(p) != nullptr; };
        bubble = std::make_unique<wp19b::BubbleScene>(w, o);
        fairings = std::make_unique<FairingColliders>(bubble->bubble);
        SaveEnvironment::Current().loadedScene = GameScenes::FLIGHT;
        v = w.CraftHead("PhysProf-S", 1);
        part = v->rootPart;
        v->packed = false;
        REQUIRE(part->AddModule(*node) != nullptr);
        fairing = FairingColliders::Of(*part);
        REQUIRE(fairing != nullptr);
        if (saved != nullptr) fairing->Load(*saved);
        fairing->OnStart(StartState::Orbital);
        bubble->bubble.Host().Create(*v, VesselPose{});
    }
    ~Scene() {
        bubble->bubble.Host().DestroyAll();
        fairings.reset();
        v.reset();
    }
    VesselPhysics& Vp() { return *bubble->bubble.Host().Find(*v); }  // a jettison makes a new one
    PhysicsWorld& World() { return bubble->world; }
    void Tick(int n = 1) {
        for (int i = 0; i < n; ++i) bubble->bubble.PhysicsStep();
    }
    BodyId Body() { return Vp().ClusterBody(static_cast<size_t>(Vp().ClusterOf(*part))); }
    double Ray(const Vector3d& from, const Vector3d& dir, double length = 8.0) {
        const auto hit = World().RayCastIgnoring(from, dir, length, PhysicsWorld::kLayerAll, {});
        return hit.hit ? hit.distance : -1.0;
    }
    // where the part's frame is
    Vector3d Moved() { return Vp().PartState(*part).position; }
    // a point of the physics frame in part space
    Vector3d InPart(const Vector3d& p) {
        const PartPhysicsState at = Vp().PartState(*part);
        return QuaternionD::Inverse(at.rotation) * (p - at.position);
    }
    BodyId Ball(const Vector3d& at, const Vector3d& velocity, float mass = 0.001f) {
        BodyDesc d;
        d.shape = ShapeDesc::Sphere(0.2f);
        d.position = at;
        d.linearVelocity = velocity;
        d.mass = mass;
        return World().CreateBody(d);
    }
};

double PanelArea(const Section& a, const Section& b) {  // half of a frustum's side
    return 0.5 * kPi * (a.r + b.r) * std::sqrt((a.r - b.r) * (a.r - b.r) + (a.h - b.h) * (a.h - b.h));
}
// FairingPanel.cs:204: the height of the nose cone over the last section
double Tip() {
    const Section &a = kClosed[1], &b = kClosed[2];
    return b.h + b.r * ((b.h - a.h) / (a.r - b.r)) * 0.7;
}

}  // namespace

TEST_CASE("WP-FIX-19 the wall of a fairing is where its cross sections say, hollow inside, and closed at the nose") {
    if (!wp20b::GameAvailable()) return;
    Scene s(FairingNode(kClosed, false));
    REQUIRE(s.fairing->Panels.size() == 6);  // two halves of the cylinder, the cone and the nose
    size_t pieces = 0;
    for (const auto& p : s.fairing->Panels) pieces += ksp::host::PanelPieces(*s.fairing, *p, 1.0f).size();
    CHECK(pieces == 2 * (2 * 3 * 3 + 1));  // a half: three strips of three pieces per section, the nose is one
    // the wall is a polygon with 15 corners on each half (nSides / nArcs): 14 sides of 180 / 14 degrees; a piece's inner side is the chord between its two ends,
    // five, five and four sides apart
    const double side = 180.0 / 14.0;
    const int from[3] = {0, 5, 10}, to[3] = {5, 10, 14};
    for (int half = 0; half < 2; ++half)
        for (int k = 0; k < 14; ++k) {
            CAPTURE(half);
            CAPTURE(k);
            const double middle = (half * 180.0 + (k + 0.5) * side) * kDeg;
            const Vector3d out(std::sin(middle), 0.0, std::cos(middle));
            const int piece = k < 5 ? 0 : (k < 10 ? 1 : 2);
            const double centre = (half * 180.0 + 0.5 * (from[piece] + to[piece]) * side) * kDeg;
            const double chord = (1.0 - kWall) * std::cos(0.5 * (to[piece] - from[piece]) * side * kDeg) / std::cos(middle - centre);
            for (const double h : {0.3, 1.0, 1.7}) {
                CHECK(s.Ray(Vector3d(0.0, kBase + h, 0.0) + out * 5.0, out * -1.0) == doctest::Approx(5.0 - std::cos(0.5 * side * kDeg)).epsilon(1e-4));
                CHECK(s.Ray(Vector3d(0.0, kBase + h, 0.0), out) == doctest::Approx(chord).epsilon(1e-3));
            }
            // the cone, halfway up: radius 0.6
            CHECK(s.Ray(Vector3d(0.0, kBase + 2.5, 0.0) + out * 5.0, out * -1.0) == doctest::Approx(5.0 - 0.6 * std::cos(0.5 * side * kDeg)).epsilon(1e-3));
        }
    CHECK(s.Ray(Vector3d(0.01, kBase + 7.0, 0.01), Vector3d(0, -1, 0)) == doctest::Approx(7.0 - Tip()).epsilon(5e-3));
    CHECK(s.Ray(Vector3d(0.0, kBase + 0.5, 0.0), Vector3d(0, 1, 0)) > 1.0);  // nothing between the payload and the nose
}

TEST_CASE("WP-FIX-19 a loose payload stays in a closed fairing, and the fairing stops at a wall") {
    if (!wp20b::GameAvailable()) return;
    Scene s(FairingNode(kClosed, false));
    const BodyId ball = s.Ball(Vector3d(0.0, kBase + 0.5, 0.0), Vector3d(1.5, 0.6, 0.4));
    double widest = 0.0;
    for (int i = 0; i < 1000; ++i) {
        s.Tick();
        const Vector3d p = s.InPart(s.World().GetPosition(ball));
        widest = std::max(widest, std::sqrt(p.x * p.x + p.z * p.z));
        if (p.y < kBase) break;  // the shell is open below: the part's own collider closes it in the game
    }
    CHECK(widest > 0.4);
    CHECK(widest < 0.9);
    const Vector3d p = s.InPart(s.World().GetPosition(ball));
    MESSAGE("the ball: widest " << widest << " m, now at " << p.x << ", " << p.y << ", " << p.z);
    CHECK(p.y < kBase + Tip());

    BodyDesc wall;
    wall.motion = MotionType::Static;
    wall.shape = ShapeDesc::Box(Vector3f(0.5f, 30.0f, 30.0f));
    wall.position = s.Moved() + Vector3d(6.5, 0.0, 0.0);
    s.World().CreateBody(wall);
    const double face = wall.position.x - 0.5;
    s.World().SetLinearVelocity(s.Body(), Vector3d(2.0, 0.0, 0.0));
    double shell = -1e9;
    for (int i = 0; i < 400; ++i) {
        s.Tick();
        const PartPhysicsState at = s.Vp().PartState(*s.part);
        shell = std::max(shell, (at.position + at.rotation * Vector3d(1.0, kBase + 1.0, 0.0)).x);
    }
    CHECK(shell > face - 0.05);
    CHECK(shell < face + 0.05);
}

TEST_CASE("WP-FIX-19 jettisoned panels are bodies of their own: mass, speed, no contact for 0.05 s, then they hit what is in the way") {
    if (!wp20b::GameAvailable()) return;
    for (const bool clamshell : {false, true}) {
        CAPTURE(clamshell);
        Scene s(FairingNode(kClosed, clamshell));
        const Vector3f tensor = s.Vp().PartInertia(*s.part);
        CHECK(tensor.x > 0.0f);
        // a wall across the way of the panels that go to +x
        BodyDesc wall;
        wall.motion = MotionType::Static;
        wall.shape = ShapeDesc::Box(Vector3f(5.0f, 80.0f, 80.0f));  // thick: the nose does a metre per step
        wall.position = Vector3d(17.0, 0.0, 0.0);
        s.World().CreateBody(wall);
        const Vector3d flight(0.0, 0.0, 1.0);
        s.World().SetLinearVelocity(s.Body(), flight);
        s.Tick();
        const float push = clamshell ? 100.0f : 2.0f;
        s.fairing->Set<float>("ejectionForce", push);
        const float perMass = s.Vp().PartInertia(*s.part).x / s.Vp().PartMass(*s.part);
        s.fairing->DeployFairing();
        CHECK(s.fairing->Panels.empty());
        CHECK(s.fairings->Jettisoned() == (clamshell ? 2u : 6u));
        const std::vector<physicalObject*> objects(FlightGlobals::physicalObjects.begin(), FlightGlobals::physicalObjects.end());
        REQUIRE(objects.size() == (clamshell ? 2u : 6u));
        // the masses: the area of every panel times UnitAreaMass; the nose is a cone
        const double section[3] = {PanelArea(kClosed[0], kClosed[1]) * 0.01, PanelArea(kClosed[1], kClosed[2]) * 0.01, PanelArea(kClosed[2], {Tip(), 0.0}) * 0.01};
        std::vector<double> want, got;
        if (clamshell) want.assign(2, section[0] + section[1] + section[2]);
        else want = {section[2], section[2], section[1], section[1], section[0], section[0]};
        double sum = 0.0;
        for (const physicalObject* o : objects) got.push_back(s.World().GetMass(o->rb));
        std::sort(want.begin(), want.end());
        std::vector<double> sorted = got;
        std::sort(sorted.begin(), sorted.end());
        for (size_t i = 0; i < want.size(); ++i) CHECK(sorted[i] == doctest::Approx(want[i]).epsilon(1e-4));
        // the ejection force is one of the next step (ForceMode.Force, ModuleProceduralFairing.cs:1885): until then the panels have the vessel's speed, which is
        // what the air's drag of that tick reads (WP-FIX-26)
        for (const physicalObject* o : objects) CHECK((s.World().GetLinearVelocity(o->rb) - flight).magnitude() < 1e-5);
        // physicalObject.cs:22: no collisions for 0.05 s
        for (int step = 1; step <= 3; ++step) {
            for (const physicalObject* o : objects) CHECK(!s.World().BodyCollisions(o->rb));
            s.Tick();
            // the speed: the vessel's, and the ejection force outward for one step (kN and t; a clamshell's is per tonne), once
            for (size_t i = 0; i < objects.size(); ++i) {
                const Vector3d u = s.World().GetLinearVelocity(objects[i]->rb) - flight;
                const double dv = (clamshell ? push : push / got[i]) * 0.02;
                CHECK(std::fabs(u.x) == doctest::Approx(dv).epsilon(1e-3));
                CHECK(std::fabs(u.y) < 1e-3 * dv);
                CHECK(std::fabs(u.z) < 2e-2 * dv);
                if (step == 1) sum += u.x * got[i];
                CHECK(u.x * s.World().GetPosition(objects[i]->rb).x > 0.0);
            }
        }
        CHECK(std::fabs(sum) < 1e-4);  // the halves go apart
        for (const physicalObject* o : objects) CHECK(s.World().BodyCollisions(o->rb));
        // the part has its other colliders only, its tensor stays (Part.cs:1890)
        double furthest = -1e9, back = 1e9, step = 0.0;
        for (int i = 0; i < 2000; ++i) {
            s.Tick();
            for (const physicalObject* o : objects) {
                furthest = std::max(furthest, s.World().GetPosition(o->rb).x);
                step = std::max(step, 0.02 * s.World().GetLinearVelocity(o->rb).x);
                back = std::min(back, s.World().GetPosition(o->rb).x);
            }
        }
        CHECK(step < 1.5);
        CHECK(furthest < 12.0 + step);  // the wall's face; a body can be one step's way in it before it is pushed out
        CHECK(furthest > 10.0);
        CHECK(back < -12.0);     // the other half met nothing
        // the part has its other colliders only; its tensor stays (Part.cs:1890), per unit of mass
        CHECK(s.Ray(s.Moved() + Vector3d(-5.0, kBase + 1.0, 0.0), Vector3d(1, 0, 0)) < 0.0);
        CHECK(s.Vp().PartInertia(*s.part).x / s.Vp().PartMass(*s.part) == doctest::Approx(perMass).epsilon(1e-6));
    }
}

TEST_CASE("WP-FIX-26 in physics warp the ejection force acts for the whole tick, in every substep of it") {
    if (!wp20b::GameAvailable()) return;
    for (const int substeps : {1, 4}) {
        CAPTURE(substeps);
        Scene s(FairingNode(kClosed, false));
        int steps = 0;
        s.bubble->bubble.physicsStep = [&](float dt) {
            for (int i = 0; i < substeps; ++i, ++steps) s.bubble->bubble.Host().Step(dt / static_cast<float>(substeps));
        };
        s.fairing->Set<float>("ejectionForce", 2.0f);
        s.fairing->DeployFairing();
        REQUIRE(FlightGlobals::physicalObjects.size() == 6);
        for (int tick = 1; tick <= 2; ++tick) {  // 2: the force is gone after its tick
            s.Tick();
            CHECK(steps == tick * substeps);
            for (const physicalObject* o : FlightGlobals::physicalObjects)
                CHECK(std::fabs(s.World().GetLinearVelocity(o->rb).x) == doctest::Approx(2.0 * 0.02 / s.World().GetMass(o->rb)).epsilon(1e-3));
        }
        s.bubble->bubble.physicsStep = nullptr;
    }
}

TEST_CASE("WP-FIX-19 a part that a flying panel hits is told so, with the panel's mass, and that it is gone again") {
    if (!wp20b::GameAvailable()) return;
    Scene s(FairingNode(kOpen, false));
    ContactHost& contacts = s.bubble->bubble.Contacts();
    contacts.recordDispatch = true;
    s.fairing->DeployFairing();
    REQUIRE(FlightGlobals::physicalObjects.size() == 2);
    const BodyId panel = FlightGlobals::physicalObjects[0]->rb;
    const float mass = s.World().GetMass(panel);
    CHECK(mass == doctest::Approx(PanelArea(kOpen[0], kOpen[1]) * 0.01).epsilon(1e-4));
    s.Tick(4);
    // brought round to the part's side, thrown at it
    s.World().SetPosition(panel, s.Moved() + Vector3d(6.0, 0.0, 0.0));
    s.World().SetLinearVelocity(panel, Vector3d(-3.0, 0.0, 0.0));
    s.World().SetAngularVelocity(panel, Vector3d());
    int enters = 0, exits = 0;
    float speed = 0.0f;
    for (int i = 0; i < 300; ++i) {
        s.Tick();
        for (const ContactHost::DispatchRecord& d : contacts.LastDispatch()) {
            if (d.receiver != s.part || d.collision.layer != 19) continue;
            if (d.kind == PhysicsWorld::ContactEvent::Kind::Enter && ++enters == 1) {
                CHECK(d.collision.otherPart == nullptr);
                CHECK(d.collision.otherHasRigidbody);
                CHECK(d.collision.otherRigidbodyMass == mass);
                speed = d.collision.relativeVelocity.magnitude();
            }
            if (d.kind == PhysicsWorld::ContactEvent::Kind::Exit) ++exits;
        }
        if (enters > 0 && exits == 0) s.World().SetLinearVelocity(panel, Vector3d(2.0, 0.0, 0.0));  // and taken away again
    }
    CHECK(enters >= 1);
    CHECK(exits == enters);
    CHECK(speed == doctest::Approx(3.0f).epsilon(0.02));
    CHECK(s.part->State() != PartStates::DEAD);
}

TEST_CASE("WP-FIX-19 a fairing keeps its wall over a save and a load, and has none after it was jettisoned") {
    if (!wp20b::GameAvailable()) return;
    for (const bool jettisoned : {false, true}) {
        CAPTURE(jettisoned);
        ConfigNode::NodePtr saved = ConfigNode::Parse(std::string());
        {
            Scene s(FairingNode(kClosed, false));
            if (jettisoned) s.fairing->DeployFairing();
            s.fairing->Save(*saved);
        }
        Scene s(ConfigNode::Parse(kConfig), saved.get());
        const double hit = s.Ray(Vector3d(5.0, kBase + 1.0, 0.0), Vector3d(-1, 0, 0), 4.5);
        if (jettisoned) CHECK(hit < 0.0);
        else CHECK(hit == doctest::Approx(4.0).epsilon(0.01));
    }
}

// WP-UE-48: what a shell draws (kspcore_fairing.h): every panel as a mesh, on the part and then on the body that carries it
TEST_CASE("WP-UE-48 the panels of a fairing are listed with their meshes, and keep them when they are jettisoned") {
    if (!wp20b::GameAvailable()) return;
    ConfigNode::NodePtr node = FairingNode(kClosed, false);
    node->AddValue("TextureURL", "Squad/Parts/Aero/fairings/fairings_diff");
    node->AddValue("TextureNormalURL", "Squad/Parts/Aero/fairings/fairings_normals");
    node->AddValue("CapTextureURL", "Squad/Parts/Aero/fairings/fairingsCap");
    Scene s(node);
    ksp::host::FairingPanelLists lists;
    lists.Begin();
    lists.AddPart(*s.part, 7);
    const std::vector<kspcore_fairing_panel> on = lists.End();
    REQUIRE(on.size() == 6);
    int caps = 0;
    for (const kspcore_fairing_panel& p : on) {
        CAPTURE(p.id);
        CHECK(p.part_id == 7);
        CHECK((p.flags & KSPCORE_FAIRING_FLYING) == 0);
        REQUIRE(p.vertex_count > 3);
        REQUIRE(p.index_count % 3 == 0);
        REQUIRE(p.normals != nullptr);
        REQUIRE(p.uvs != nullptr);
        for (uint32_t i = 0; i < p.index_count; ++i) REQUIRE((p.indices[i] >= 0 && static_cast<uint32_t>(p.indices[i]) < p.vertex_count));
        const bool cap = (p.flags & KSPCORE_FAIRING_CAP) != 0;
        caps += cap ? 1 : 0;
        CHECK(std::string(p.texture) == (cap ? "Squad/Parts/Aero/fairings/fairingsCap" : "Squad/Parts/Aero/fairings/fairings_diff"));
        // the wall reaches the radius of its cross sections (part space: position + vertex)
        double widest = 0.0, low = 1e9, high = -1e9;
        for (uint32_t v = 0; v < p.vertex_count; ++v) {
            const double x = p.position[0] + p.positions[3 * v], y = p.position[1] + p.positions[3 * v + 1] - 10.0, z = p.position[2] + p.positions[3 * v + 2];
            widest = std::max(widest, std::sqrt(x * x + z * z));
            low = std::min(low, y);
            high = std::max(high, y);
        }
        CHECK(widest <= 1.0 + 1e-4);
        CHECK(low > -0.2);
        CHECK(high < Tip() + 0.2);
    }
    CHECK(caps == 2);
    // the same panels, the same meshes and ids on the next read
    lists.Begin();
    lists.AddPart(*s.part, 7);
    const std::vector<kspcore_fairing_panel> again = lists.End();
    REQUIRE(again.size() == on.size());
    for (size_t i = 0; i < on.size(); ++i) {
        CHECK(again[i].id == on[i].id);
        CHECK(again[i].positions == on[i].positions);
    }
    s.fairing->DeployFairing();
    CHECK(s.fairing->Panels.empty());
    REQUIRE(s.fairings->Bodies().size() == 6);
    auto flying = [&]() {
        lists.Begin();
        lists.AddPart(*s.part, 7);
        for (const FairingColliders::Flying& f : s.fairings->Bodies())
            lists.AddBody(f, s.World().GetPosition(f.id), s.World().GetRotation(f.id).ToQuaternionf());
        return lists.End();
    };
    const std::vector<kspcore_fairing_panel> off = flying();
    REQUIRE(off.size() == 6);
    for (const kspcore_fairing_panel& p : off) {
        CAPTURE(p.id);
        CHECK(p.part_id == 0);
        CHECK((p.flags & KSPCORE_FAIRING_FLYING) != 0);
        const auto was = std::find_if(on.begin(), on.end(), [&](const kspcore_fairing_panel& q) { return q.id == p.id; });
        REQUIRE(was != on.end());
        CHECK(was->vertex_count == p.vertex_count);
        // at the jettison a panel is where it was on the part (the part's frame is the physics frame's origin)
        const Vector3d expected = s.Vp().PartState(*s.part).position + s.Vp().PartState(*s.part).rotation * Vector3d(was->position[0], was->position[1], was->position[2]);
        CHECK((Vector3d(p.position[0], p.position[1], p.position[2]) - expected).magnitude() < 0.05);
    }
    s.Tick(50);
    const std::vector<kspcore_fairing_panel> later = flying();
    REQUIRE(later.size() == 6);
    for (size_t i = 0; i < later.size(); ++i)
        CHECK((Vector3d(later[i].position[0], later[i].position[1], later[i].position[2]) - Vector3d(off[i].position[0], off[i].position[1], off[i].position[2])).magnitude() > 0.01);
}
