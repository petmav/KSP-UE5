// WP-UE-16c: the legacy effect objects: one object per fx_* line shared by its groups (PartLoader.cs:826), the prefab data loader on the
// SYNTHETIC file of tests/data/wpue16c (ue5/Tools/test_extract_fx_particles.py --write-fixture; no value in it is KSP's). The placement and
// the values over a flight are gated by ctest capi.fx_legacy_reference.
#include <doctest/doctest.h>

#include <string>

#include "ksp/fx/effect_classes.hpp"
#include "ksp/fx/fx_group.hpp"
#include "ksp/fx/fx_prefab_data.hpp"
#include "ksp/parts/part.hpp"

using namespace ksp;

namespace {
struct Seams {
    Seams() { Clear(); }
    ~Seams() { Clear(); }
    static void Clear() {
        FXGroupEnvironment::fxPrefabParticleSystems = nullptr;
        FXGroupEnvironment::fxPrefabLights = nullptr;
        FXGroupEnvironment::randomRange = nullptr;
        EffectEnvironment::Reset();
    }
};
const std::string kData = std::string(KSPCORE_TEST_DATA_DIR) + "/wpue16c/" + kFxPrefabDataFile;
}  // namespace

TEST_CASE("WP-UE-16c one fx_ line makes one object, shared by every group it names") {
    Seams seams;
    FXGroupEnvironment::fxPrefabParticleSystems = [](const std::string&) {
        FXParticleSystem s;
        s.startSizeMin = 1.0f;
        s.startSizeMax = 3.0f;
        s.startLifetimeMin = 2.0f;
        s.startLifetimeMax = 4.0f;
        return std::vector<FXParticleSystem>{s};
    };
    Part part;
    part.fxScale = 2.0f;
    part.fxDefinitions.emplace_back("fx_two", "1, 2, 3, 0, 1, 0, first, second, true");
    part.BeginFXGroups();
    FXGroup* a = part.FindFXGroup("first");
    FXGroup* b = part.FindFXGroup("second");
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(a->fxEmittersNewSystem.size() == 1);
    REQUIRE(b->fxEmittersNewSystem.size() == 1);
    const FXParticleSystem* ps = a->fxEmittersNewSystem[0].get();
    CHECK(b->fxEmittersNewSystem[0].get() == ps);
    CHECK(ps->position.x == 2.0f);  // the line's position in units of num2
    CHECK(ps->position.z == 6.0f);
    // "true" counts as the Keep Pos flag only as the 8th value (PartLoader.cs:841)
    CHECK_FALSE(ps->keepPos);
    a->setActive(true);
    CHECK(b->Snapshot().emitters[0].playing);
    a->SetPower(0.5f);
    CHECK(b->Snapshot().emitters[0].startSizeMax == 1.5f);
    CHECK(b->Snapshot().emitters[0].startLifetimeMin == 1.0f);
    b->SetPower(0.25f);  // b's own initial values, read at its begin, are the same object's
    CHECK(a->Snapshot().emitters[0].startSizeMax == 0.75f);
    b->setActive(false);
    CHECK_FALSE(a->Snapshot().emitters[0].playing);
}

TEST_CASE("WP-UE-16c the prefab data file: templates by the PartLoader rule, unresolved when a prefab or the file is not there") {
    Seams seams;
    CHECK_FALSE(InstallFxPrefabData(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue16c/none.json"));
    CHECK_FALSE(static_cast<bool>(FXGroupEnvironment::fxPrefabParticleSystems));
    CHECK_FALSE(static_cast<bool>(EffectEnvironment::prefabParticle));
    REQUIRE(InstallFxPrefabData(kData));

    const auto flame = FXGroupEnvironment::fxPrefabParticleSystems("fx_exhaustFlame_blue");
    REQUIRE(flame.size() == 1);
    CHECK(flame[0].resolved);
    CHECK(flame[0].path.empty());
    CHECK(flame[0].startSizeMax > 0.0f);
    // no system on the root: the children's, without the inactive one
    const auto trail = FXGroupEnvironment::fxPrefabParticleSystems("fx_smokeTrail_light");
    REQUIRE(trail.size() == 2);
    CHECK(trail[0].path == "puff");
    CHECK(trail[1].path == "core");
    // a light
    CHECK(FXGroupEnvironment::fxPrefabParticleSystems("fx_exhaustLight_blue").empty());
    const auto light = FXGroupEnvironment::fxPrefabLights("fx_exhaustLight_blue");
    REQUIRE(light.size() == 1);
    CHECK(light[0].intensity > 0.0f);
    // left out of the synthetic data
    const auto absent = FXGroupEnvironment::fxPrefabParticleSystems("fx_exhaustSparks_flameout");
    REQUIRE(absent.size() == 1);
    CHECK_FALSE(absent[0].resolved);
    CHECK(FXGroupEnvironment::fxPrefabLights("fx_exhaustSparks_flameout").empty());

    const PrefabParticleInfo known = EffectEnvironment::prefabParticle("fx_exhaustFlame_yellow_tiny_Z");
    CHECK(known.found);
    CHECK(known.hasParticleSystem);
    CHECK(known.baseKnown);
    CHECK(known.rateOverTime > 0.0f);
    const PrefabParticleInfo unknown = EffectEnvironment::prefabParticle("not_there");
    CHECK(unknown.found);
    CHECK_FALSE(unknown.baseKnown);
}
