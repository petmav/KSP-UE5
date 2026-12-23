// WP-32b: what the EVA host adds to the physics world (collider-level queries, a body posed by its Transform, a body whose colliders are off)
// against geometry worked out by hand, and the loader of <extraction_root>/eva/kerbals.json.
// The host as a whole runs in ctest capi.eva.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/host/eva_host.hpp"
#include "doctest/doctest.h"
#include "ksp/physics/physics_world.hpp"
#include "test_scratch.hpp"

using namespace ksp;
using namespace ksp::physics;

namespace {

BodyId Make(PhysicsWorld& w, const ShapeDesc& s, const Vector3d& at, MotionType m, uint64_t userData, uint32_t group = 0) {
    BodyDesc d;
    d.shape = s;
    d.motion = m;
    d.position = at;
    d.mass = 1.0f;
    d.userData = userData;
    d.vesselGroup = group;
    return w.CreateBody(d);
}

QuaternionD About(const Vector3d& axis, double degrees) {
    const double h = degrees * 3.14159265358979323846 / 360.0;
    return QuaternionD(axis.x * std::sin(h), axis.y * std::sin(h), axis.z * std::sin(h), std::cos(h));
}

std::string ReadAll(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

std::string Data(const std::string& name) { return std::string(KSPCORE_TEST_DATA_DIR) + "/wp32b/eva/" + name; }

}  // namespace

TEST_CASE("WP-32b PhysicsWorld::RayCastAll: every collider on the ray, nearest first; the layers; an origin inside is distance 0") {
    PhysicsWorld w(PhysicsWorldConfig{});
    Make(w, ShapeDesc::Box(Vector3f(1.0f, 1.0f, 1.0f)), Vector3d(10.0, 0.0, 0.0), MotionType::Dynamic, 10);
    Make(w, ShapeDesc::Sphere(0.5f), Vector3d(5.0, 0.0, 0.0), MotionType::Dynamic, 5);
    Make(w, ShapeDesc::Box(Vector3f(1.0f, 4.0f, 4.0f)), Vector3d(20.0, 0.0, 0.0), MotionType::Static, 20);
    Make(w, ShapeDesc::Sphere(1.0f), Vector3d(0.0, 0.0, 0.0), MotionType::Dynamic, 1);
    std::vector<PhysicsWorld::RayHitShape> hits;
    w.RayCastAll(Vector3d(0.0, 0.0, 0.0), Vector3d(1.0, 0.0, 0.0), 100.0, PhysicsWorld::kLayerAll, false, hits);
    REQUIRE(hits.size() == 4);
    const double expected[4] = {0.0, 4.5, 9.0, 19.0};  // faces of the shapes
    for (int i = 0; i < 4; ++i) CHECK(hits[static_cast<size_t>(i)].distance == doctest::Approx(expected[i]).epsilon(1e-6));
    CHECK(hits[1].normal.x == doctest::Approx(-1.0));
    CHECK(hits[1].point.x == doctest::Approx(4.5));
    w.RayCastAll(Vector3d(0.0, 0.0, 0.0), Vector3d(1.0, 0.0, 0.0), 100.0, PhysicsWorld::kLayerStatic, false, hits);
    REQUIRE(hits.size() == 1);
    CHECK(hits[0].userData == 20);
    w.RayCastAll(Vector3d(0.0, 0.0, 0.0), Vector3d(1.0, 0.0, 0.0), 8.9, PhysicsWorld::kLayerAll, false, hits);
    CHECK(hits.size() == 2);  // the box at 9 m is out of reach
    w.RayCastAll(Vector3d(0.0, 3.0, 0.0), Vector3d(1.0, 0.0, 0.0), 100.0, PhysicsWorld::kLayerMoving, false, hits);
    CHECK(hits.empty());
}

TEST_CASE("WP-32b PhysicsWorld::OverlapSphereShapes: the colliders within the radius, once each") {
    PhysicsWorld w(PhysicsWorldConfig{});
    const BodyId near_ = Make(w, ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f)), Vector3d(1.0, 0.0, 0.0), MotionType::Dynamic, 1);
    Make(w, ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f)), Vector3d(3.0, 0.0, 0.0), MotionType::Dynamic, 2);
    Make(w, ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f)), Vector3d(0.0, 1.0, 0.0), MotionType::Static, 3);
    std::vector<PhysicsWorld::ShapeOverlap> found;
    w.OverlapSphereShapes(Vector3d(0.0, 0.0, 0.0), 0.6, PhysicsWorld::kLayerMoving, found);  // the box's face is at 0.5
    REQUIRE(found.size() == 1);
    CHECK(found[0].body == near_);
    w.OverlapSphereShapes(Vector3d(0.0, 0.0, 0.0), 0.4, PhysicsWorld::kLayerAll, found);
    CHECK(found.empty());
    w.OverlapSphereShapes(Vector3d(0.0, 0.0, 0.0), 0.6, PhysicsWorld::kLayerAll, found);
    CHECK(found.size() == 2);
}

TEST_CASE("WP-33c PhysicsWorld::OverlapShapeShapes: a turned box meets the colliders it reaches into, on the asked layers") {
    PhysicsWorld w(PhysicsWorldConfig{});
    const BodyId near_ = Make(w, ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f)), Vector3d(1.0, 0.0, 0.0), MotionType::Dynamic, 1);
    Make(w, ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f)), Vector3d(0.0, 3.0, 0.0), MotionType::Static, 2);
    PlacedShape s;
    s.shape = ShapeDesc::Box(Vector3f(0.6f, 0.1f, 0.1f));  // long in x: it reaches the box whose face is at x = 0.5
    std::vector<PhysicsWorld::ShapeOverlap> found;
    w.OverlapShapeShapes(s, PhysicsWorld::kLayerAll, found);
    REQUIRE(found.size() == 1);
    CHECK(found[0].body == near_);
    w.OverlapShapeShapes(s, PhysicsWorld::kLayerStatic, found);
    CHECK(found.empty());
    s.rotation = QuaternionD(Quaternionf(0.0f, 0.0f, 0.70710677f, 0.70710677f));  // 90 degrees about z: long in y, short in x
    w.OverlapShapeShapes(s, PhysicsWorld::kLayerAll, found);
    CHECK(found.empty());
    s.position = Vector3d(0.0, 2.0, 0.0);  // now its end reaches the upper box, whose face is at y = 2.5
    w.OverlapShapeShapes(s, PhysicsWorld::kLayerAll, found);
    CHECK(found.size() == 1);
}

TEST_CASE("WP-32b PhysicsWorld: a body whose colliders are off falls through the floor and is still seen by queries; a posed body keeps its velocity") {
    PhysicsWorld w(PhysicsWorldConfig{});
    Make(w, ShapeDesc::Box(Vector3f(5.0f, 0.5f, 5.0f)), Vector3d(0.0, -0.5, 0.0), MotionType::Static, 0);
    const BodyId a = Make(w, ShapeDesc::Sphere(0.25f), Vector3d(0.0, 0.5, 0.0), MotionType::Dynamic, 1, 7);
    const BodyId b = Make(w, ShapeDesc::Sphere(0.25f), Vector3d(2.0, 0.5, 0.0), MotionType::Dynamic, 2, 8);
    CHECK(w.BodyCollisions(a));
    w.SetBodyCollisions(a, false);
    CHECK_FALSE(w.BodyCollisions(a));
    CHECK(w.BodyCollisions(b));
    w.SetLinearVelocity(a, Vector3d(0.0, -2.0, 0.0));
    w.SetLinearVelocity(b, Vector3d(0.0, -2.0, 0.0));
    for (int i = 0; i < 50; ++i) w.Step(0.02f);
    CHECK(w.GetPosition(a).y == doctest::Approx(0.5 - 2.0).epsilon(1e-5));  // 1 s at 2 m/s, nothing in the way
    CHECK(w.GetPosition(b).y > 0.2);                                        // rests on the floor
    std::vector<PhysicsWorld::ShapeOverlap> found;
    w.OverlapSphereShapes(w.GetPosition(a), 0.1, PhysicsWorld::kLayerMoving, found);
    REQUIRE(found.size() == 1);
    CHECK(found[0].body == a);

    // Transform.position = ...: the velocity stays
    w.SetPositionAndRotation(a, Vector3d(100.0, 50.0, 0.0), About(Vector3d(0.0, 1.0, 0.0), 90.0));
    CHECK((w.GetPosition(a) - Vector3d(100.0, 50.0, 0.0)).magnitude() < 1e-9);
    CHECK(w.GetLinearVelocity(a).y == doctest::Approx(-2.0));
    w.Step(0.02f);
    CHECK(w.GetPosition(a).y == doctest::Approx(50.0 - 0.04).epsilon(1e-6));
    const Vector3d x = w.GetRotation(a) * Vector3d(1.0, 0.0, 0.0);
    CHECK(x.x == doctest::Approx(0.0).epsilon(1e-5));
    CHECK(std::fabs(x.z) == doctest::Approx(1.0).epsilon(1e-5));

    w.SetBodyCollisions(a, true);
    CHECK(w.BodyCollisions(a));
}

TEST_CASE("WP-32b ShapesOverlap / ShapeRayCast: a ladder's trigger box, a kerbal's capsule") {
    PlacedShape ladder;
    ladder.shape = ShapeDesc::Box(Vector3f(0.2f, 5.0f, 0.2f));
    PlacedShape kerbal;
    kerbal.shape = ShapeDesc::Capsule(0.129f, 0.14f);
    kerbal.position = Vector3d(0.33, 2.0, 0.0);
    CHECK(ShapesOverlap(ladder, kerbal));  // 0.33 < 0.2 + 0.14
    CHECK(ShapesOverlap(kerbal, ladder));
    kerbal.position.x = 0.36;
    CHECK_FALSE(ShapesOverlap(ladder, kerbal));
    kerbal.position = Vector3d(0.0, 5.26, 0.0);  // above the end: 0.129 + 0.14 = 0.269
    CHECK(ShapesOverlap(ladder, kerbal));
    kerbal.position.y = 5.29;
    CHECK_FALSE(ShapesOverlap(ladder, kerbal));
    ladder.rotation = About(Vector3d(0.0, 0.0, 1.0), 90.0);  // lies along x now
    kerbal.position = Vector3d(4.9, 0.0, 0.0);
    CHECK(ShapesOverlap(ladder, kerbal));

    double distance = -1.0;
    Vector3d normal;
    REQUIRE(ShapeRayCast(ladder, Vector3d(2.0, 3.0, 0.0), Vector3d(0.0, -1.0, 0.0), 10.0, distance, normal));
    CHECK(distance == doctest::Approx(2.8).epsilon(1e-6));
    CHECK(normal.y == doctest::Approx(1.0));
    CHECK_FALSE(ShapeRayCast(ladder, Vector3d(2.0, 3.0, 0.0), Vector3d(0.0, -1.0, 0.0), 2.7, distance, normal));
    CHECK_FALSE(ShapeRayCast(ladder, Vector3d(2.0, 0.0, 0.0), Vector3d(0.0, -1.0, 0.0), 10.0, distance, normal));  // starts inside
}

TEST_CASE("WP-32b eva/kerbals.json: the loader takes the synthetic file and names what a file lacks") {
    const std::shared_ptr<const host::EvaPrefabData> data = host::LoadEvaPrefabData(Data("kerbals.json"));
    CHECK(data->synthetic);
    REQUIRE(data->parts.count("kerbalEVA") == 1);
    const host::EvaKerbalData& k = data->parts.at("kerbalEVA");
    CHECK(k.crewCapacity == 1);
    CHECK(k.nodes.size() == 3);
    CHECK(k.layer == 17);
    CHECK(data->Meet(17, 0));
    CHECK(data->Meet(17, 21));
    CHECK_FALSE(data->Meet(21, 0));  // the ladder collider is no obstacle
    CHECK_FALSE(data->Meet(15, 21));
    CHECK(k.clips.at("syn_walkFwd").length == 1.0f);

    const std::string text = ReadAll(Data("kerbals.json"));
    const std::filesystem::path dir = kspcore_tests::ProcessScratch() / "wp32b";
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& content) -> std::string {
        const std::string path = (dir / "kerbals.json").string();
        std::ofstream(path, std::ios::binary) << content;
        try {
            host::LoadEvaPrefabData(path);
        } catch (const std::exception& e) {
            return e.what();
        }
        return "";
    };
    const auto without = [&](const std::string& what, const std::string& with) {
        std::string t = text;
        const size_t at = t.find(what);
        REQUIRE(at != std::string::npos);
        return load(t.replace(at, what.size(), with));
    };
    CHECK(load(text) == "");
    CHECK(without("\"syn_walkFwd\": {", "\"x\": {") == "");  // a clip the Animation component lacks: KSP goes on without it
    CHECK(without("ksp-ue5-eva/2", "ksp-ue5-eva/1").find("schema") != std::string::npos);
    CHECK(without("\"ladderPivot\"", "\"x\"").find("ladderPivot") != std::string::npos);
    CHECK(without("\"crewCapacity\"", "\"x\"").find("crewCapacity") != std::string::npos);
    CHECK(without("\"underNode\"", "\"x\"").find("underNode") != std::string::npos);
    CHECK(without("\"layerCollisionMatrix\"", "\"x\"").find("layerCollisionMatrix") != std::string::npos);
    CHECK(without("\"walkFwd\": {", "\"x\": {").find("walkFwd") != std::string::npos);
    CHECK(without("\"body\"", "\"x\"").find("kerbalEVA: no characterColliders / bodyColliders") != std::string::npos);
    CHECK(load("{").find("kerbals.json") != std::string::npos);
    CHECK_THROWS_WITH_AS(host::LoadEvaPrefabData((dir / "absent.json").string()), doctest::Contains("cannot read"), std::runtime_error);
}
