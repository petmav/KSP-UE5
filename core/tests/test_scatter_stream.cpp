// WP-UE-11d: the scatter stream of the host (ksp/host/scatter_stream.hpp, kspcore_scatter) over the ported placement code. What must be
// listed is known independently of the stream: the placements of core/tests/data/wp12d_scatter_reference.json (an independent Python model
// of PQSLandControl.CreateScatterMesh, tools/wp12d/scatter_reference.py) and, over a flight, the state of the scatter objects themselves.
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"

#include "ksp/host/scatter_stream.hpp"
#include "ksp/terrain/pq.hpp"
#include "ksp/terrain/pqs_mods.hpp"
#include "ksp/terrain/pqs_prefab.hpp"
#include "scatter_scene.hpp"  // tools/wp12d: the stock Kerbin sphere as the flight scene builds it

using namespace ksp;
using host::ScatterStream;
using json = nlohmann::json;

namespace {

using ScatterQuad = PQSLandControl::LandClassScatterQuad;

constexpr double kPlainLat = -15.0, kPlainLon = 100.0;  // the second scene of the reference: grass, trees and boulders

// what a consumer holds: added minus removed, with the rules of kspcore_frame.h checked on the way
struct Consumer {
    struct Quad {
        int kind = -1, quadId = 0, bodyId = -1;
        std::array<double, 3> origin{};
        std::vector<kspcore_scatter_instance> instances;
    };
    std::map<uint32_t, Quad> shown;
    std::map<uint32_t, Quad> everSeen;  // an id that comes again must be the same placement
    int added = 0, removed = 0, again = 0;

    void Apply(const kspcore_scatter_view& v) {
        REQUIRE(v.struct_size == sizeof(kspcore_scatter_view));
        for (uint32_t i = 0; i < v.quads_removed_count; ++i) {
            const kspcore_scatter_removed& r = v.quads_removed[i];
            const auto it = shown.find(r.id);
            REQUIRE(it != shown.end());
            CHECK(it->second.kind == r.kind);
            CHECK(it->second.bodyId == r.body_id);
            shown.erase(it);
            ++removed;
        }
        for (uint32_t i = 0; i < v.quads_added_count; ++i) {
            const kspcore_scatter_quad& a = v.quads_added[i];
            REQUIRE(shown.count(a.id) == 0);
            REQUIRE(a.kind >= 0);
            REQUIRE(static_cast<uint32_t>(a.kind) < v.kind_count);
            CHECK(a.instance_count > 0);
            CHECK(a.instance_count <= static_cast<uint32_t>(v.kinds[a.kind].max_scatter));
            Quad q{a.kind, a.quad_id, a.body_id, {a.origin[0], a.origin[1], a.origin[2]}, {a.instances, a.instances + a.instance_count}};
            const auto before = everSeen.find(a.id);
            if (before != everSeen.end()) {
                ++again;
                CHECK(Same(before->second, q));
            } else {
                everSeen[a.id] = q;
            }
            shown[a.id] = std::move(q);
            ++added;
        }
    }
    static bool Same(const Quad& a, const Quad& b) {
        return a.kind == b.kind && a.quadId == b.quadId && a.bodyId == b.bodyId && a.origin == b.origin && a.instances.size() == b.instances.size() &&
               std::memcmp(a.instances.data(), b.instances.data(), a.instances.size() * sizeof(kspcore_scatter_instance)) == 0;
    }
};

bool Same(const Consumer::Quad& c, const ScatterQuad& q) {
    const Vector3d origin(q.quad->positionPlanet.ToVector3f());
    if (c.quadId != q.quad->id || c.origin != std::array<double, 3>{origin.x, origin.y, origin.z} || c.instances.size() != q.instances.size()) return false;
    for (size_t i = 0; i < q.instances.size(); ++i) {
        const ScatterQuad::Instance& w = q.instances[i];
        const kspcore_scatter_instance& g = c.instances[i];
        if (g.position[0] != w.position.x || g.position[1] != w.position.y || g.position[2] != w.position.z || g.rotation[0] != w.rotation.x ||
            g.rotation[1] != w.rotation.y || g.rotation[2] != w.rotation.z || g.rotation[3] != w.rotation.w || g.scale != w.scale)
            return false;
    }
    return true;
}

// the consumer's set is the set of active scatter objects, placement by placement; returns how many
size_t CheckEqual(const Consumer& c, const PQSLandControl& land) {
    std::map<std::pair<int, int>, const ScatterQuad*> want;  // (kind, ground quad)
    for (size_t k = 0; k < land.scatters.size(); ++k)
        for (const auto& o : land.scatters[k].objects)
            if (o->objActive && !o->destroyed) want[{static_cast<int>(k), o->quad->id}] = o.get();
    size_t wrong = 0;
    for (const auto& [id, q] : c.shown) {
        const auto it = want.find({q.kind, q.quadId});
        if (it == want.end() || !Same(q, *it->second)) ++wrong;
    }
    CHECK(wrong == 0);
    CHECK(c.shown.size() == want.size());
    return want.size();
}

float FromHex(const json& h) {
    const uint32_t bits = static_cast<uint32_t>(std::stoul(h.get<std::string>(), nullptr, 16));
    float f = 0.0f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// PQSLandControl with one scatter kind on hand-made ground quads: which pooled object goes where is under the test's control
struct Bench {
    PQSCache cache;
    PQS sphere;
    PQSLandControl land;
    Bench() {
        sphere.radius = 600000.0;
        sphere.maxLevel = 9;
        sphere.cache = &cache;
        sphere.quadAllowBuild = true;
        sphere.landControl = &land;
        land.sphere = &sphere;
        PQSLandControl::LandClassScatter s;
        s.scatterName = "Grass";
        s.materialName = "GrassMat";
        s.maxScatter = 100;
        s.maxCacheDelta = 1;
        s.densityFactor = 1.0;
        s.minScale = 1.0f;
        s.maxScale = 2.0f;
        land.scatters.push_back(std::move(s));
        land.altitudeOctaves = land.latitudeOctaves = land.longitudeOctaves = 1;
        land.OnSetup();
        land.OnSphereStarted();
    }
    ~Bench() { sphere.landControl = nullptr; }
    std::unique_ptr<PQ> Ground(int id) {
        auto q = std::make_unique<PQ>();
        q->id = id;
        q->name = "q" + std::to_string(id);
        q->quadArea = 600000.0 * 1000.0 * 0.05;
        q->sphereRoot = &sphere;
        q->positionPlanet = Vector3d(0.0, 600000.0, 100.0 * id);
        q->verts.assign(225, Vector3f(1.0f, 2.0f, 3.0f));
        land.scatters[0].AddScatterMeshController(*q, 1.0);
        q->onUpdate(*q);  // OnQuadUpdate: filled
        return q;
    }
};

}  // namespace

TEST_CASE_FIXTURE(wp12d::StateGuard, "WP-UE-11d scatter stream: the placements of the independent reference come out bit for bit") {
    const json ref = json::parse(std::ifstream(std::string(KSPCORE_TEST_DATA_DIR) + "/wp12d_scatter_reference.json"));
    terrain::MapLibrary maps(std::string(KSPCORE_DATA_DIR) + "/terrain");
    wp12d::ScatterScene sc(maps, 3, 0, kPlainLat, kPlainLon);
    ScatterStream stream;
    Consumer c;
    stream.Update(sc.sphere.get(), 1);
    c.Apply(stream.View());
    REQUIRE(stream.View().present == 1);
    REQUIRE(stream.View().kind_count == sc.LandControl()->scatters.size());
    std::map<std::string, int> groundIds;  // names repeat between levels only: a scatter quad stands on the finest level
    for (const auto& s : sc.LandControl()->scatters)
        for (const ScatterQuad* q : s.cacheAssigned)
            if (q->quad != nullptr) groundIds[q->quad->name] = q->quad->id;
    size_t quads = 0, compared = 0, wrong = 0;
    for (const json& r : ref.at("quads")) {
        if (r.at("scene").get<int>() != 1) continue;
        const kspcore_scatter_kind& kind = stream.View().kinds[r.at("scatter").get<size_t>()];
        CHECK(std::string(kind.name) == r.at("scatterName").get<std::string>());
        const Consumer::Quad* got = nullptr;
        for (const auto& [id, q] : c.shown)
            if (q.kind == kind.kind && q.quadId == groundIds.at(r.at("quad").get<std::string>())) got = &q;
        REQUIRE_MESSAGE(got != nullptr, r.at("quad").get<std::string>());
        CHECK(got->instances.size() == r.at("count").get<size_t>());
        ++quads;
        if (!r.contains("firstInstances")) continue;
        for (size_t k = 0; k < r.at("firstInstances").size(); ++k) {
            const json& w = r.at("firstInstances")[k];
            const kspcore_scatter_instance& g = got->instances.at(k);
            for (size_t a = 0; a < 3; ++a) wrong += g.position[a] != FromHex(w.at("position")[a]) ? 1 : 0;
            for (size_t a = 0; a < 4; ++a) wrong += g.rotation[a] != FromHex(w.at("rotation")[a]) ? 1 : 0;
            wrong += g.scale != FromHex(w.at("scale")) ? 1 : 0;
            ++compared;
        }
    }
    MESSAGE("reference: " << quads << " scatter quads, " << compared << " instances compared in full, " << wrong << " values differ; the scene shows " << c.shown.size());
    CHECK(quads > 0);
    CHECK(compared > 0);
    CHECK(wrong == 0);
    CHECK(CheckEqual(c, *sc.LandControl()) == c.shown.size());
}

TEST_CASE_FIXTURE(wp12d::StateGuard, "WP-UE-11d scatter stream over a flight: quads come and go, the sum stays equal to the active objects") {
    terrain::MapLibrary maps(std::string(KSPCORE_DATA_DIR) + "/terrain");
    wp12d::ScatterScene sc(maps, 3, 0, kPlainLat, kPlainLon);
    float now = 1.0f;
    sc.sphere->realtimeSinceStartup = [&now] { return now; };
    PQSLandControl& land = *sc.LandControl();
    ScatterStream stream;
    Consumer c;
    const Vector3d up = terrain::GetRelSurfaceNVector(kPlainLat, kPlainLon).normalized();
    const Vector3d east = Vector3d::Cross(up, Vector3d(0.0, 1.0, 0.0)).normalized();
    auto Fly = [&](double metres, double height, int frames) {
        sc.target.position = (up * 600000.0 + east * metres).normalized() * (600000.0 + height);
        for (int f = 0; f < frames; ++f) {
            now += 0.02f;
            sc.sphere->FixedUpdate();
            sc.sphere->FrameUpdate();
            stream.Update(sc.sphere.get(), 1);
            c.Apply(stream.View());
            CheckEqual(c, land);
        }
    };
    // jumps with a rest after each: during the jump the target is faster than any maxSpeed, afterwards it stands
    for (int step = 0; step <= 14; ++step) Fly(1000.0 * step, 800.0, 4);
    const int addedOnTheWay = c.added, removedOnTheWay = c.removed;
    CHECK(addedOnTheWay > 0);
    CHECK(removedOnTheWay > 0);
    REQUIRE(!c.shown.empty());
    // to a height at which the finest quads are gone, and down again
    Fly(14000.0, 60000.0, 20);
    CHECK(c.shown.empty());
    Fly(14000.0, 800.0, 20);
    CHECK(!c.shown.empty());
    // above PQSMod_CelestialBodyTransform.deactivateAltitude the sphere is reset; six times: the freed objects do not pile up
    size_t objects = 0;
    for (int round = 0; round < 6; ++round) {
        Fly(14000.0, 175000.0, 5);
        CHECK(c.shown.empty());
        Fly(14000.0, 800.0, 25);
        CHECK(!c.shown.empty());
        size_t n = 0;
        for (const auto& s : land.scatters) n += s.objects.size();
        if (round == 0) objects = n;
        CHECK(n <= objects + 100);
    }
    MESSAGE("flight: " << c.added << " scatter quads added, " << c.removed << " removed, " << c.again << " shown again; " << c.everSeen.size() << " ids, "
                       << c.shown.size() << " shown at the end, " << objects << " pooled objects");
    // faster than maxSpeed: the ground builds on, no new scatter quad of the kind is filled
    const size_t before = c.everSeen.size();
    for (int f = 0; f < 60; ++f) Fly(14000.0 + (f + 1) * 40.0, 800.0, 1);  // 2,000 m/s, 2.4 km
    CHECK(c.everSeen.size() == before);
    Fly(16400.0, 800.0, 4);
    CHECK(c.everSeen.size() > before);
    // the sphere goes
    stream.Drop();
    stream.Update(nullptr, -1);
    c.Apply(stream.View());
    CHECK(stream.View().present == 0);
    CHECK(c.shown.empty());
    CHECK(stream.Shown() == 0);
    stream.Update(nullptr, -1);
    CHECK(stream.View().quads_removed_count == 0);
}

TEST_CASE_FIXTURE(wp12d::StateGuard, "WP-UE-11d scatter stream: a pooled object given to another ground quad in the same frame is a removal and an addition") {
    Bench b;
    ScatterStream stream;
    Consumer c;
    auto first = b.Ground(1);
    stream.Update(&b.sphere, 3);
    c.Apply(stream.View());
    REQUIRE(c.shown.size() == 1);
    CHECK(std::string(stream.View().kinds[0].name) == "Grass");
    CHECK(std::string(stream.View().kinds[0].material_name) == "GrassMat");
    CHECK(std::string(stream.View().kinds[0].mesh_name).empty());
    const uint32_t firstId = c.shown.begin()->first;
    const ScatterQuad* object = b.land.scatters[0].cacheAssigned.at(0);
    first->onDestroy(*first);
    auto second = b.Ground(2);
    REQUIRE(b.land.scatters[0].cacheAssigned.at(0) == object);  // the same object
    stream.Update(&b.sphere, 3);
    CHECK(stream.View().quads_added_count == 1);
    CHECK(stream.View().quads_removed_count == 1);
    c.Apply(stream.View());
    REQUIRE(c.shown.size() == 1);
    CHECK(c.shown.begin()->first != firstId);
    CHECK(c.shown.begin()->second.quadId == 2);
    // hidden and shown again with its quad: the same id
    const uint32_t id = c.shown.begin()->first;
    second->onInvisible(*second);
    stream.Update(&b.sphere, 3);
    c.Apply(stream.View());
    CHECK(c.shown.empty());
    second->onVisible(*second);
    stream.Update(&b.sphere, 3);
    c.Apply(stream.View());
    REQUIRE(c.shown.size() == 1);
    CHECK(c.shown.begin()->first == id);
    CHECK(c.again == 1);
    // nothing new: empty lists
    stream.Update(&b.sphere, 3);
    CHECK(stream.View().quads_added_count == 0);
    CHECK(stream.View().quads_removed_count == 0);
    // another body: everything of this one goes, and its return gets new ids
    Bench other;
    auto there = other.Ground(1);
    stream.Update(&other.sphere, 4);
    c.Apply(stream.View());
    REQUIRE(c.shown.size() == 1);
    CHECK(c.shown.begin()->second.bodyId == 4);
    stream.Update(&b.sphere, 3);
    c.Apply(stream.View());
    REQUIRE(c.shown.size() == 1);
    CHECK(c.shown.begin()->first != id);
    // the shadow flags follow the setting (PQSLandControl.cs:627)
    b.land.scatters[0].castShadows = true;
    b.land.scatters[0].recieveShadows = false;
    stream.Update(&b.sphere, 3);
    CHECK(stream.View().kinds[0].cast_shadows == 1);
    CHECK(stream.View().kinds[0].receive_shadows == 0);
    stream.Drop();
}

TEST_CASE_FIXTURE(wp12d::StateGuard, "WP-UE-11d scatter stream: a sphere set up without scatter lists nothing") {
    struct Off {
        bool was = PQS::Global_AllowScatter;
        Off() { PQS::Global_AllowScatter = false; }
        ~Off() { PQS::Global_AllowScatter = was; }
    } off;
    PQSCache cache;
    PQS sphere;
    sphere.radius = 600000.0;
    sphere.maxLevel = 9;
    sphere.cache = &cache;
    PQSLandControl land;
    land.sphere = &sphere;
    land.altitudeOctaves = land.latitudeOctaves = land.longitudeOctaves = 1;
    land.scatters.emplace_back();
    sphere.landControl = &land;
    land.OnSetup();
    ScatterStream stream;
    stream.Update(&sphere, 1);
    CHECK(stream.View().present == 0);
    CHECK(stream.View().kind_count == 0);
    CHECK(stream.View().body_id == 1);
    stream.Drop();
    sphere.landControl = nullptr;
}
