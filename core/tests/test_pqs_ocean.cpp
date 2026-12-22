// WP-UE-11c: the ocean child sphere of Kerbin's PQS (ksp/terrain/pqs_ocean.hpp) with SYNTHETIC settings (tests/data/wpue11c). Expected
// values are geometry (a sphere of the PQS radius under the target) and the C#'s rules: PQS.ChildSpheres follow their parent (PQS.cs:788,
// :1210, :1232) and AltitudeFade.DoFade (PQSMod_CelestialBodyTransform.cs:35) between the prefab's 80 and 150 km.
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

#include "doctest/doctest.h"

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
    std::unique_ptr<PQS> ocean = terrain::LoadOceanPQS("Kerbin", kFixture);
    PQSMod_CelestialBodyTransform* cbt = nullptr;

    explicit Scene(const Vector3d& at) {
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
    std::vector<PQ*> Drawn() const {
        std::vector<PQ*> out, stack(ocean->quads.begin(), ocean->quads.end());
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

}  // namespace

TEST_CASE("WP-UE-11c ocean settings: absent file or body gives no ocean, a foreign file is refused") {
    CHECK(terrain::LoadOceanPQS("Kerbin", "") == nullptr);
    CHECK(terrain::LoadOceanPQS("Kerbin", kFixture + "/nowhere") == nullptr);
    CHECK(terrain::LoadOceanPQS("Mun", kFixture) == nullptr);
    const auto o = terrain::LoadOceanPQS("Kerbin", kFixture);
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
