// WP-UE-11c: the ocean child sphere of Kerbin's PQS (ksp/terrain/pqs_ocean.hpp) with SYNTHETIC settings (tests/data/wpue11c). Expected
// values are geometry (a sphere of the PQS radius under the target) and the C#'s rules: PQS.ChildSpheres follow their parent (PQS.cs:788,
// :1210, :1232) and AltitudeFade.DoFade (PQSMod_CelestialBodyTransform.cs:35) between the prefab's 80 and 150 km.
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"

#include "ksp/terrain/pq.hpp"
#include "ksp/terrain/pqs_cache.hpp"
#include "ksp/terrain/pqs_mods_quad.hpp"
#include "ksp/terrain/pqs_ocean.hpp"
#include "ksp/terrain/pqs_prefab.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/simplex.hpp"

using namespace ksp;

namespace {

const std::string kFixture = std::string(KSPCORE_TEST_DATA_DIR) + "/wpue11c";
const std::string kRemoveFixture = std::string(KSPCORE_TEST_DATA_DIR) + "/wpue64";  // the three oceans as serialized

// building a PQS rewrites the noise tables and the state of UnityEngine.Random that all tests share
struct GlobalStateGuard {
    std::array<int, 256> simplexP = Simplex::StaticPermutation();
    std::array<int, 256> simplexNoiseP = SimplexNoise::StaticPermutation();
    UnityRandom::State random = UnityRandom::Global().state();
    ~GlobalStateGuard() {
        Simplex::StaticPermutation() = simplexP;
        SimplexNoise::StaticPermutation() = simplexNoiseP;
        UnityRandom::Global().SetState(random);
    }
};

struct Scene {
    GlobalStateGuard guard;  // first: restored last
    terrain::MapLibrary maps{std::string(KSPCORE_DATA_DIR) + "/terrain"};
    PQSCache cache;
    PQSTarget target;
    std::unique_ptr<PQS> sphere = terrain::CreateStockPQS("Kerbin", maps);
    std::unique_ptr<PQS> ocean;
    PQSMod_CelestialBodyTransform* cbt = nullptr;

    explicit Scene(const Vector3d& at, const std::string& settings = kFixture) {
        ocean = terrain::LoadOceanPQS("Kerbin", settings, maps);
        cache.cachePQInitialCount = 64;
        target.position = at;
        sphere->cache = ocean->cache = &cache;
        ocean->parentSphere = sphere.get();
        sphere->childSpheres.push_back(ocean.get());
        for (auto& m : sphere->childMods)
            if (auto* cb = dynamic_cast<PQSMod_CelestialBodyTransform*>(m.get())) {
                cb->host.hasBody = [] { return true; };
                cb->host.flightGlobalsExists = [] { return true; };
                cb->host.activeVessel = [this] { return &target; };
                cb->host.isCurrentMainBody = [] { return true; };
                cb->host.loadedScene = [] { return 7; };  // GameScenes.FLIGHT
                cb->host.mapIsEnabled = [] { return false; };
                cbt = cb;
            }
        PQSCache::CreateDefaultPresetList();
        sphere->SetTarget(&target);
        sphere->Start();
        ocean->Start();
    }
    ~Scene() { PQSCache::PresetList.reset(); }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) {
            sphere->FixedUpdate();
            sphere->FrameUpdate();
            ocean->FixedUpdate();
            ocean->FrameUpdate();
        }
    }
    std::vector<PQ*> Drawn() const { return DrawnOf(*ocean); }
    static std::vector<PQ*> DrawnOf(const PQS& of) {
        std::vector<PQ*> out, stack(of.quads.begin(), of.quads.end());
        while (!stack.empty()) {
            PQ* q = stack.back();
            stack.pop_back();
            if (q == nullptr) continue;
            if (q->isSubdivided) stack.insert(stack.end(), q->subNodes.begin(), q->subNodes.end());
            else if (q->isBuilt && q->rendererEnabled) out.push_back(q);
        }
        return out;
    }
};

// Cracks between drawn quads: an edge of a quad's outline (a triangle edge used once) must be an edge of its neighbour too. An outline edge
// that has another quad's vertex at its middle is one side of a crack: one quad has twice as many points there. `open` counts the others
// without a partner (the rim of what is drawn). A crack is `stale` when the edge set of one of its two quads is not the one it should have
// by now: PQ.UpdateSubdivision (PQ.cs:303) returns without UpdateVisibility when a coarser neighbour keeps a quad from dividing, so KSP
// keeps drawing that quad with its old edges.
struct Seams {
    size_t outline = 0, open = 0, cracks = 0, stale = 0;
    double widest = 0.0;    // the distance between the edge's middle and that vertex, metres
    double nearest = 1e9;   // the crack nearest to the target, metres
    std::string where;
    double shift = 0.0;     // of the vertices within 30 km: how far another quad has the same vertex from it, metres
};

std::string About(const PQ& q) {
    std::string s = q.name + " (level " + std::to_string(q.subdivision) + ", edge set " + std::to_string(q.mesh.triangleSet) + ", now " +
                    std::to_string(static_cast<int>(const_cast<PQ&>(q).GetEdgeState())) + ", north";
    for (const PQ* n : {q.north, q.south, q.east, q.west}) s += " " + (n != nullptr ? n->name + (n->isSubdivided ? "/" : "") : std::string("-"));
    return s + ")";
}

Seams FindSeams(const std::vector<PQ*>& drawn, const PQSMeshCache& meshCache, const Vector3d& target) {
    struct Edge {
        Vector3d a, b;
        const PQ* quad;
    };
    std::vector<Edge> edges;
    std::map<std::array<long long, 3>, std::vector<std::pair<Vector3d, const PQ*>>> points;  // the outlines' vertices in 50 m cells
    const auto cell = [](const Vector3d& p) {
        return std::array<long long, 3>{std::llround(std::floor(p.x / 50.0)), std::llround(std::floor(p.y / 50.0)), std::llround(std::floor(p.z / 50.0))};
    };
    for (const PQ* q : drawn) {
        const std::vector<int>& idx = meshCache.cacheIndices.at(static_cast<size_t>(q->mesh.triangleSet));
        std::map<std::pair<int, int>, int> used;
        for (size_t t = 0; t + 2 < idx.size(); t += 3) {
            if (idx[t] == idx[t + 1] || idx[t + 1] == idx[t + 2] || idx[t] == idx[t + 2]) continue;  // emptied by PQS.CreateIndexState
            for (int k = 0; k < 3; ++k) {
                const int i = idx[t + static_cast<size_t>(k)], j = idx[t + static_cast<size_t>((k + 1) % 3)];
                ++used[{std::min(i, j), std::max(i, j)}];
            }
        }
        const auto at = [&](int i) { return q->meshOrigin + Vector3d(q->mesh.vertices[static_cast<size_t>(i)]); };
        for (const auto& [e, n] : used)
            if (n == 1) {
                edges.push_back({at(e.first), at(e.second), q});
                points[cell(at(e.first))].emplace_back(at(e.first), q);
                points[cell(at(e.second))].emplace_back(at(e.second), q);
            }
    }
    const PQ* with = nullptr;
    const auto near = [&](const Vector3d& p, const PQ* other, double reach) {  // the distance to the nearest outline vertex of another quad
        double best = 1e300;
        const std::array<long long, 3> lo = cell(p - Vector3d(reach, reach, reach)), hi = cell(p + Vector3d(reach, reach, reach));
        for (long long x = lo[0]; x <= hi[0]; ++x)
            for (long long y = lo[1]; y <= hi[1]; ++y)
                for (long long z = lo[2]; z <= hi[2]; ++z)
                    if (const auto it = points.find({x, y, z}); it != points.end())
                        for (const auto& [v, q] : it->second)
                            if (q != other && (v - p).magnitude() < best) best = (v - p).magnitude(), with = q;
        return best;
    };
    Seams out;
    out.outline = edges.size();
    for (const Edge& e : edges) {
        const double length = (e.b - e.a).magnitude();
        if (const double d = near(e.a, e.quad, 0.5); d < 0.5 && (e.a - target).magnitude() < 30000.0) out.shift = std::max(out.shift, d);
        if (near(e.a, e.quad, 0.5) > 0.5 || near(e.b, e.quad, 0.5) > 0.5) ++out.open;
        const double off = near((e.a + e.b) * 0.5, e.quad, std::min(0.05 * length, 500.0));
        if (off > 0.05 * length) continue;
        ++out.cracks;
        const auto old = [](const PQ& q) { return q.mesh.triangleSet != static_cast<int>(const_cast<PQ&>(q).GetEdgeState()); };
        out.stale += old(*e.quad) || old(*with) ? 1 : 0;
        out.nearest = std::min(out.nearest, (e.a - target).magnitude());
        if (off > out.widest) {
            out.widest = off;
            out.where = About(*e.quad) + " and " + About(*with);
        }
    }
    return out;
}

// a PQS of its own, started below `at`, without a parent sphere
struct Alone {
    GlobalStateGuard guard;
    PQSCache cache;
    PQSTarget target;
    std::unique_ptr<PQS> sphere;

    Alone(std::unique_ptr<PQS> of, const Vector3d& at) : sphere(std::move(of)) {
        cache.cachePQInitialCount = 64;
        target.position = at;
        sphere->cache = &cache;
        sphere->SetTarget(&target);
        sphere->Start();
    }
    std::vector<PQ*> Leaves() const {
        std::vector<PQ*> out, stack(sphere->quads.begin(), sphere->quads.end());
        while (!stack.empty()) {
            PQ* q = stack.back();
            stack.pop_back();
            if (q->isSubdivided) stack.insert(stack.end(), q->subNodes.begin(), q->subNodes.end());
            else out.push_back(q);
        }
        return out;
    }
};

}  // namespace

TEST_CASE("WP-UE-11c ocean settings: absent file or body gives no ocean, a foreign file is refused") {
    terrain::MapLibrary maps{std::string(KSPCORE_DATA_DIR) + "/terrain"};
    CHECK(terrain::LoadOceanPQS("Kerbin", "", maps) == nullptr);
    CHECK(terrain::LoadOceanPQS("Kerbin", kFixture + "/nowhere", maps) == nullptr);
    CHECK(terrain::LoadOceanPQS("Mun", kFixture, maps) == nullptr);
    const auto o = terrain::LoadOceanPQS("Kerbin", kFixture, maps);
    REQUIRE(o != nullptr);
    CHECK(o->name == "KerbinOcean");
    CHECK(o->radius == 600000.0);
    CHECK(o->maxLevel == 6);
    CHECK(o->visRadSeaLevelValue == 7.0);
    CHECK(o->surfaceRelativeQuads);
    CHECK(o->childMods.size() == 1);
}

TEST_CASE("WP-UE-11c the ocean sphere lies at sea level below the target and refines towards it") {
    const Vector3d up = Vector3d(0.3, 0.1, -0.8).normalized();
    Scene s(up * 600100.0);
    s.Run(40);
    REQUIRE(s.ocean->isStarted);
    CHECK(s.ocean->isActive);
    const std::vector<PQ*> drawn = s.Drawn();
    REQUIRE(!drawn.empty());
    double worst = 0.0, nearest = -2.0;
    int nearestLevel = -1, deepest = 0;
    std::set<int> ids;
    for (const PQ* q : drawn) {
        CHECK(ids.insert(q->id).second);
        deepest = std::max(deepest, q->subdivision);
        for (const Vector3f& v : q->mesh.vertices) {
            const Vector3d p = q->meshOrigin + Vector3d(v);
            worst = std::max(worst, std::abs(p.magnitude() - 600000.0));
            const double c = Vector3d::Dot(p.normalized(), up);
            if (c > nearest) nearest = c, nearestLevel = q->subdivision;
        }
    }
    CHECK(worst < 0.05);                              // float32 offsets inside a quad
    CHECK(std::acos(std::min(1.0, nearest)) * 600000.0 < 1000.0);  // there is water right below, one mesh cell away at most
    CHECK(nearestLevel == deepest);                   // the finest quads are the ones below the target
    CHECK(deepest == s.ocean->maxLevel);
}

TEST_CASE("WP-UE-11c the ocean fades between 80 and 150 km, after the land has begun to, and leaves with its parent") {
    const Vector3d up = Vector3d(0.3, 0.1, -0.8).normalized();
    Scene s(up * 600100.0);
    s.Run(20);
    REQUIRE(s.cbt != nullptr);
    REQUIRE(s.cbt->secondaryFades.size() == 1);
    const auto& fade = s.cbt->secondaryFades[0];
    CHECK(fade.secondaryRendererNames == std::vector<std::string>{s.ocean->name});
    for (double km : {5.0, 60.0, 80.0, 97.5, 115.0, 132.5, 150.0, 158.0}) {
        CAPTURE(km);
        s.target.position = up * (600000.0 + km * 1000.0);
        s.Run(3);
        CHECK(fade.a == doctest::Approx(std::min(1.0, std::max(0.0, (km - 80.0) / 70.0))).epsilon(1e-5));
        CHECK(s.cbt->planetFade.a == doctest::Approx(std::min(1.0, std::max(0.0, (km - 20.0) / 100.0))).epsilon(1e-5));
        CHECK(!s.Drawn().empty());
    }
    s.target.position = up * (600000.0 + 175000.0);  // deactivateAltitude 160 km
    s.Run(5);
    CHECK(!s.sphere->isActive);
    CHECK(!s.ocean->isActive);
    // SetMasterInvisible (PQ.cs:830) only switches quads off that are `isVisible`, so far-side quads of the land and the ocean stay enabled;
    // KSP does not show them because FadeOutSphere (PQSMod_CelestialBodyTransform.cs:346) leaves both materials at opacity 1 = planet only
    CHECK(fade.a == 1.0f);
    CHECK(s.cbt->planetFade.a == 1.0f);
    s.target.position = up * (600000.0 + 100000.0);
    s.Run(10);
    CHECK(s.ocean->isActive);
    CHECK(!s.Drawn().empty());
}

// ---- WP-UE-64 ------------------------------------------------------------------------------------------------------------------------------

TEST_CASE("WP-UE-64 PQSMod_RemoveQuadMap takes away the ocean quads that lie below high land (independent reference)") {
    std::ifstream in(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue64_reference.json", std::ios::binary);
    REQUIRE(in.good());
    const nlohmann::json bodies = nlohmann::json::parse(in).at("bodies");
    REQUIRE(bodies.size() == 2);
    terrain::MapLibrary maps{std::string(KSPCORE_DATA_DIR) + "/terrain"};
    for (const auto& [body, ref] : bodies.items()) {
        CAPTURE(body);
        const int level = ref.at("level").get<int>();
        const std::string whole = ref.at("whole").get<std::string>();
        {
            std::unique_ptr<PQS> ocean = terrain::LoadOceanPQS(body, kRemoveFixture, maps);
            REQUIRE(ocean != nullptr);
            REQUIRE(ocean->childMods.size() == 2);
            ocean->minLevel = level - 1;
            ocean->maxLevel = level;
            ocean->subdivisionThreshold = 1e6;  // PQS.UpdateQuadsInit divides every quad
            const double radius = ocean->radius;
            Alone s(std::move(ocean), Vector3d(radius * 1.5, 0.0, 0.0));
            const std::vector<PQ*> leaves = s.Leaves();
            REQUIRE(leaves.size() == whole.size());
            int wrong = 0, gone = 0;
            std::set<size_t> seen;
            for (PQ* q : leaves) {
                q->Build();
                const std::string path = q->name.substr(s.sphere->name.size() + 1);  // "Xp" and one digit a level
                REQUIRE(path.size() == 2 + static_cast<size_t>(level));
                size_t i = static_cast<size_t>((path[0] - 'X') * 2 + (path[1] == 'n' ? 1 : 0));
                for (size_t k = 2; k < path.size(); ++k) i = i * 4 + static_cast<size_t>(path[k] - '0');
                CHECK(seen.insert(i).second);
                wrong += (whole[i] == '0') != q->isForcedInvisible ? 1 : 0;
                gone += q->isForcedInvisible ? 1 : 0;
            }
            CHECK(wrong == 0);
            CHECK(gone > 0);
        }
        for (const nlohmann::json& f : ref.at("flights")) {
            double at[3];
            for (size_t k = 0; k < 3; ++k) at[k] = std::strtod(f.at("target").at(k).get<std::string>().c_str(), nullptr);
            Alone s(terrain::LoadOceanPQS(body, kRemoveFixture, maps), Vector3d(at[0], at[1], at[2]));
            s.sphere->ActivateSphere();
            for (int i = 0; i < 3; ++i) s.sphere->FrameUpdate();
            std::map<std::string, int> built;
            for (const PQ* q : s.Leaves()) {
                if (!q->isBuilt) continue;
                built[q->name] = q->isForcedInvisible ? 0 : 1;
                if (q->isForcedInvisible) CHECK(!q->rendererEnabled);  // PQ.SetVisible (PQ.cs:778)
            }
            CHECK(built == f.at("quads").get<std::map<std::string, int>>());
        }
    }
}

TEST_CASE("WP-UE-64 Kerbin's PQSMod_RemoveQuadMap is switched off, a body without a map is refused") {
    terrain::MapLibrary maps{std::string(KSPCORE_DATA_DIR) + "/terrain"};
    CHECK(terrain::LoadOceanPQS("Kerbin", kFixture, maps)->childMods.size() == 1);
    const auto eve = terrain::LoadOceanPQS("Eve", kRemoveFixture, maps);
    REQUIRE(eve != nullptr);
    CHECK(eve->name == "EveOcean");
    CHECK(eve->maxLevel == 7);
    terrain::MapLibrary none{std::string(KSPCORE_TEST_DATA_DIR) + "/wpue64"};
    CHECK_THROWS_AS(terrain::LoadOceanPQS("Laythe", kRemoveFixture, none), std::runtime_error);
}

// What of `quads` lies on the half of the planet below the target. PQS.UpdateQuads only visits the five nearest of the six cube faces
// (PQS.cs:1430), so quads on the far side keep the state of the start.
std::vector<PQ*> NearHalf(const std::vector<PQ*>& quads, const Vector3d& up) {
    std::vector<PQ*> out;
    for (PQ* q : quads)
        if (Vector3d::Dot(q->positionPlanetRelative, up) > 0.0) out.push_back(q);
    return out;
}

TEST_CASE("WP-UE-64 the quads of the ocean and of the land join, but for the old edges KSP itself keeps far away") {
    const Vector3d places[] = {Vector3d(157000.0, -1000.0, -570000.0).normalized(),  // the KSC (PQSCity.repositionRadial)
                               Vector3d(0.3, 0.1, -0.8).normalized()};
    for (const std::string& settings : {kRemoveFixture, kFixture})
        for (const Vector3d& up : places) {
            const Vector3d across = Vector3d::Cross(up, Vector3d(0.0, 1.0, 0.0)).normalized();
            Scene s(up * 600070.0, settings);
            for (int stop = 0; stop < 6; ++stop) {
                CAPTURE(settings);
                CAPTURE(stop);
                const double angle = stop * 0.004;  // 2.4 km a stop
                const Vector3d here = up * std::cos(angle) + across * std::sin(angle);
                s.target.position = here * (600000.0 + (stop == 5 ? 20000.0 : 70.0 + 300.0 * stop));
                s.Run(stop == 0 ? 3 : 30);
                for (const PQS* of : {s.ocean.get(), s.sphere.get()}) {
                    const Seams seams = FindSeams(NearHalf(Scene::DrawnOf(*of), here), s.cache.meshCache, s.target.position);
                    CAPTURE(of->name);
                    CAPTURE(seams.where);
                    CAPTURE(seams.widest);
                    MESSAGE(of->name, " stop ", stop, ": outline ", seams.outline, " cracks ", seams.cracks, " stale ", seams.stale, " nearest ", seams.nearest, " shift ", seams.shift);
                    CHECK(seams.outline > 1000);
                    CHECK(seams.cracks == seams.stale);
                    CHECK(seams.nearest > 100000.0);
                    CHECK(seams.shift < 0.11);  // two roundings of a float32 at 600 km (0.0625 m, in up to three axes)
                }
            }
        }
}

// TEMP-PLACES
TEST_CASE("TEMP places for pictures" * doctest::skip()) {
    terrain::MapLibrary maps{std::string(KSPCORE_DATA_DIR) + "/terrain"};
    for (const char* body : {"Eve", "Laythe", "Duna", "Mun", "Minmus"}) {
        GlobalStateGuard guard;
        auto s = terrain::LoadStockPQS(body, maps);
        const bool sea = std::string(body) == "Eve" || std::string(body) == "Laythe";
        auto h = [&](double lat, double lon) { return s->GetSurfaceHeight(terrain::GetRelSurfaceNVector(lat, lon)) - s->radius; };
        const double deg = 57.29577951308232 / s->radius;  // degrees a metre
        int found = 0;
        for (double lat = -30.0; lat <= 30.0 && found < 14; lat += 1.7)
            for (double lon = -180.0; lon < 180.0 && found < 14; lon += 2.3) {
                const double c = h(lat, lon);
                const double e = 6.0 * deg;
                const double slope = std::max(std::abs(h(lat + e, lon) - h(lat - e, lon)), std::abs(h(lat, lon + e) - h(lat, lon - e))) / 12.0;
                if (slope > 0.05) continue;
                double lo = 1e9, hi = -1e9;
                std::string where;
                for (int k = 0; k < 8; ++k)
                    for (double r : {1200.0, 3000.0, 6000.0}) {
                        const double a = k * 0.7853981633974483, v = h(lat + r * deg * std::cos(a), lon + r * deg * std::sin(a));
                        if (v < lo) lo = v, where = std::to_string(k * 45) + " at " + std::to_string(static_cast<int>(r));
                        if (v > hi) hi = v;
                    }
                const bool good = sea ? c > 15.0 && c < 250.0 && lo < -60.0 : hi - lo > (std::string(body) == "Minmus" ? 1500.0 : 1800.0);
                if (!good) continue;
                ++found;
                std::printf("%s lat %.2f lon %.2f: %.0f m, slope %.3f, around %.0f (%s) to %.0f\n", body, lat, lon, c, slope, lo, where.c_str(), hi);
            }
    }
}
