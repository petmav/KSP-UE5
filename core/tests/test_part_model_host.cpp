// WP-UE-10: the model state of loaded parts (ksp/parts/part_model.hpp, ksp/host/part_model_host.hpp) on the stock parts whose models the repository holds.
//
//   * the real modules, driven the way the flight scene drives them, against tests/data/wpue10_model_state_reference.json: hidden nodes, local transforms and
//     re-parented poses computed by tools/wpue10/model_state_reference.py from the C#, the part cfgs and the .mu files (never from this code), 0 ULP;
//   * the look-at / constrain pistons against the reference's float64 sequence, with a tolerance (Quaternion.LookRotation is not capture-verified);
//   * the transform lookups that failed in the flight scene: the landing leg's names on the committed model, the antenna's on the renderer hierarchy KSP itself
//     reported (harness/captures/out2/part_database.json; the repository has no model of it).
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "nlohmann/json.hpp"
#include "test_scratch.hpp"

#include "ksp/aero/lifting_surface.hpp"
#include "ksp/core/log.hpp"
#include "ksp/eva/retractable_ladder.hpp"
#include "ksp/fx/fx_modules.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/modules/flag_decal_background.hpp"
#include "ksp/modules/animation_modules.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/modules/module_structural.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_loader.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/vessel/flight_ctrl_state.hpp"
#include "ksp/wheels/wheel_modules.hpp"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_game.h"

namespace fs = std::filesystem;
using namespace ksp;
using ksp::host::GameProcess;
using ksp::host::PartModelHost;

namespace {

float Bits(const std::string& hex) {
    const uint32_t u = static_cast<uint32_t>(std::strtoul(hex.c_str(), nullptr, 16));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
std::vector<float> Floats(const nlohmann::json& a) {
    std::vector<float> out;
    for (const auto& x : a) out.push_back(Bits(x.get<std::string>()));
    return out;
}
std::vector<float> PoseOf(const PartModel::NodeState& s) {
    return {s.position.x, s.position.y, s.position.z, s.rotation.x, s.rotation.y, s.rotation.z, s.rotation.w, s.scale.x, s.scale.y, s.scale.z};
}

// the process half of the game host (the part database and the rigs), and a flight scene flag for the modules
struct ProcessScope {
    bool ok = false;
    GameScenes scene;
    ProcessScope() : scene(SaveEnvironment::Current().loadedScene) {
        const std::string root = ksp::testing::GameRoot(), data = KSPCORE_DATA_DIR, reduced = KSPCORE_TEST_DATA_DIR;
        if (!fs::exists(fs::path(root) / "GameData" / "Squad")) return;
        const std::string saves = (kspcore_tests::ProcessScratch() / "wpue10" / "saves").generic_string();
        fs::create_directories(saves);
        kspcore_game_config cfg{};
        cfg.struct_size = sizeof cfg;
        cfg.guid_seed = 4242u;  // repeatable ids (WP-FIX-11)
        cfg.game_root = root.c_str();
        cfg.data_dir = data.c_str();
        cfg.reduced_model_dir = reduced.c_str();
        cfg.saves_dir = saves.c_str();
        ok = kspcore_game_init(&cfg) == 1 && kspcore_game_load_database(nullptr, nullptr) == 1;
        SaveEnvironment::Current().loadedScene = GameScenes::FLIGHT;
    }
    ~ProcessScope() {
        SaveEnvironment::Current().loadedScene = scene;
        kspcore_game_shutdown();
    }
};

std::shared_ptr<const PartModelPrototype> StockPrototype(const Part& p) {
    return p.partInfo != nullptr ? GameProcess::Prototype(GameProcess::ModelId(p.partInfo->name)) : nullptr;
}

std::unique_ptr<Part> NewPart(const std::string& name) {
    const AvailablePart* ap = PartLoader::Instance() != nullptr ? PartLoader::Instance()->getPartInfoByName(name) : nullptr;
    return ap != nullptr && ap->partPrefab ? Part::Instantiate(*ap->partPrefab) : nullptr;
}

template <class T>
T* Module(Part& p, size_t skip = 0) {
    for (size_t i = 0; i < p.Modules().Count(); ++i)
        if (auto* m = dynamic_cast<T*>(p.Modules().GetModule(i))) {
            if (skip == 0) return m;
            --skip;
        }
    return nullptr;
}

std::vector<int> Hidden(PartModel& m) {
    std::vector<int> out;
    for (const PartModel::NodeState& s : m.Changes())
        if (s.hidden) out.push_back(s.node);
    return out;
}

// the moved nodes of the model are the reference's, bit for bit (-0 == 0); returns the number of numbers that differ
int ComparePoses(PartModel& m, const nlohmann::json& nodes, std::string& first) {
    int bad = 0;
    std::map<int, std::vector<float>> want;
    for (auto it = nodes.begin(); it != nodes.end(); ++it) want[std::stoi(it.key())] = Floats(it.value());
    for (const PartModel::NodeState& s : m.Changes()) {
        const std::vector<float> have = PoseOf(s);
        const mu::RigNode& prefab = m.Rig().PrefabAt(s.node);
        const auto it = want.find(s.node);
        std::vector<float> ref = it != want.end() ? it->second
                                                  : std::vector<float>{prefab.lp.x, prefab.lp.y, prefab.lp.z, prefab.lr.x, prefab.lr.y,
                                                                       prefab.lr.z, prefab.lr.w, prefab.ls.x, prefab.ls.y, prefab.ls.z};
        for (size_t k = 0; k < 10; ++k)
            if (!(have[k] == ref[k])) {
                ++bad;
                if (first.empty()) first = prefab.name + " component " + std::to_string(k) + ": " + std::to_string(have[k]) + " reference " + std::to_string(ref[k]);
            }
        if (it != want.end()) want.erase(it);
    }
    for (const auto& [node, pose] : want) {
        ++bad;
        if (first.empty()) first = "node " + std::to_string(node) + " did not move";
    }
    return bad;
}

nlohmann::json LoadReference() {
    std::ifstream f(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue10_model_state_reference.json", std::ios::binary);
    REQUIRE(f.good());
    return nlohmann::json::parse(f);
}

std::vector<std::string>& Log() {
    static std::vector<std::string> v;
    return v;
}
void Capture(int, const char* message, void*) { Log().emplace_back(message); }

}  // namespace

TEST_CASE("WP-UE-10 model state of the stock parts: variants, shrouds, gimbals, control surfaces, animations, ladders and wheels at 0 ULP of the reference") {
    const ProcessScope process;
    if (!process.ok) return;
    const nlohmann::json ref = LoadReference();
    PartModelHost host(StockPrototype);
    host.Install();
    int parts = 0, variants = 0, shrouds = 0, reparented = 0, gimbals = 0, surfaces = 0, samples = 0, generics = 0, ladders = 0, damages = 0;
    const auto savedTransforms = ModuleGimbal::findModelTransforms;
    for (auto it = ref.at("parts").begin(); it != ref.at("parts").end(); ++it) {
        const std::string name = it.key();
        const nlohmann::json& r = it.value();
        CAPTURE(name);
        {
            std::unique_ptr<Part> part = NewPart(name);
            REQUIRE(part != nullptr);
            REQUIRE(host.ModelOf(*part).Valid());
            CHECK(host.ModelOf(*part).Rig().NodeCount() == r.at("nodes").get<size_t>());
            ++parts;
        }
        if (r.contains("variants")) {
            for (const auto& v : r["variants"]) {
                std::unique_ptr<Part> part = NewPart(name);
                auto* pv = Module<ModulePartVariants>(*part);
                REQUIRE(pv != nullptr);
                const std::string variant = v.at("name").get<std::string>();
                CAPTURE(variant);
                CHECK(pv->GetVariantIndex(variant) == v.at("index").get<int>());
                REQUIRE(pv->SetVariant(variant));
                CHECK(Hidden(host.ModelOf(*part)) == v.at("hidden").get<std::vector<int>>());
                ++variants;
            }
        }
        if (r.contains("jettison")) {
            const std::string node = r["jettison"].at("bottomNodeName").get<std::string>();
            for (const auto& c : r["jettison"]["cases"]) {
                std::unique_ptr<Part> part = NewPart(name), below = NewPart("fuelTank");
                auto* j = Module<ModuleJettison>(*part);
                REQUIRE(j != nullptr);
                CAPTURE(c.dump());
                if (c.at("variant").get<int>() >= 0) {
                    auto* pv = Module<ModulePartVariants>(*part);
                    pv->SetVariant(pv->variantList[c["variant"].get<size_t>()]->name);
                }
                AttachNode* bottom = part->FindAttachNode(node);
                REQUIRE(bottom != nullptr);
                if (c.at("below").get<bool>()) bottom->attachedPart = below.get();
                const auto place = [](Part& p, const nlohmann::json& pose) {
                    const std::vector<float> f = Floats(pose);
                    p.partTransform.position = Vector3f(f[0], f[1], f[2]);
                    p.partTransform.rotation = Quaternionf(f[3], f[4], f[5], f[6]);
                };
                if (c.contains("own")) {
                    place(*part, c["own"]);
                    place(*below, c["other"]);
                }
                host.BeforePartStart(*part);
                j->OnStart(StartState::Flying);
                j->LateUpdate();
                PartModel& m = host.ModelOf(*part);
                const int t = c.at("transform").get<int>();
                CHECK(j->HasJettisonTransform() == (t >= 0));
                if (t >= 0) CHECK(m.Rig().At(t).name == j->JettisonTransformName());
                CHECK(Hidden(m) == c.at("hidden").get<std::vector<int>>());
                if (!c.at("reparented").is_null()) {
                    CHECK(m.ParentPart(t) == below.get());
                    const PartModel::NodeState* s = nullptr;
                    for (const PartModel::NodeState& n : m.Changes())
                        if (n.node == t) s = &n;
                    REQUIRE(s != nullptr);
                    CHECK(s->parent == below.get());
                    CHECK(PoseOf(*s) == Floats(c["reparented"]));
                    ++reparented;
                } else if (t >= 0) {
                    CHECK(m.ParentPart(t) == nullptr);
                }
                j->Jettison();
                CHECK(Hidden(m) == c.at("hiddenAfterJettison").get<std::vector<int>>());
                bottom->attachedPart = nullptr;
                ++shrouds;
            }
        }
        if (r.contains("gimbal")) {
            const nlohmann::json& g = r["gimbal"];
            const std::vector<int> nodes = g.at("nodes").get<std::vector<int>>();
            // the transforms of the module: at the origin with an identity world rotation, so the actuation is the control input; the initial local rotations
            // are the reference's
            ModuleGimbal::findModelTransforms = [&](Part&, const std::string& asked) {
                CHECK(asked == g.at("name").get<std::string>());
                std::vector<std::pair<PartTransform, Quaternionf>> v;
                for (const auto& q : g.at("init")) {
                    const std::vector<float> f = Floats(q);
                    v.emplace_back(PartTransform(), Quaternionf(f[0], f[1], f[2], f[3]));
                }
                return v;
            };
            for (const auto& c : g.at("cases")) {
                std::unique_ptr<Part> part = NewPart(name);
                auto* gm = Module<ModuleGimbal>(*part);
                REQUIRE(gm != nullptr);
                CAPTURE(c.dump());
                gm->OnStart(StartState::Flying);
                gm->OnActive();
                gm->Set<bool>("enablePitch", true);
                gm->Set<bool>("enableRoll", true);
                FlightCtrlState ctrl;
                ctrl.pitch = c.at("pitch").get<float>();
                ctrl.roll = c.at("local_y").get<float>();
                REQUIRE(gm->FixedUpdate(PartTransform(), Vector3f(0.0f, 10.0f, 0.0f), ctrl, 0.02f));
                host.Collect(*part);
                PartModel& m = host.ModelOf(*part);
                REQUIRE(c.at("rotations").size() == nodes.size());
                for (size_t i = 0; i < nodes.size(); ++i) {
                    const std::vector<float> want = Floats(c["rotations"][i]);
                    const Quaternionf q = m.Rig().At(nodes[i]).lr;
                    CHECK(std::vector<float>{q.x, q.y, q.z, q.w} == want);
                    ++gimbals;
                }
                CHECK(m.Changes().size() <= nodes.size());
            }
            ModuleGimbal::findModelTransforms = savedTransforms;
        }
        if (r.contains("surface")) {
            std::unique_ptr<Part> part = NewPart(name);
            auto* cs = Module<ModuleControlSurface>(*part);
            REQUIRE(cs != nullptr);
            for (auto c = r["surface"]["cases"].begin(); c != r["surface"]["cases"].end(); ++c) {
                CAPTURE(c.key());
                cs->AssumeDragCubePosition(c.key());
                host.Collect(*part);
                const Quaternionf q = host.ModelOf(*part).Rig().At(r["surface"].at("node").get<int>()).lr;
                CHECK(std::vector<float>{q.x, q.y, q.z, q.w} == Floats(c.value()));
                ++surfaces;
            }
        }
        if (r.contains("animations")) {
            std::unique_ptr<Part> part = NewPart(name);
            PartModel& m = host.ModelOf(*part);
            for (const auto& a : r["animations"]) {
                const size_t component = a.at("component").get<size_t>();
                const std::string clip = a.at("clip").get<std::string>();
                CAPTURE(clip);
                REQUIRE(component < m.Animations().size());
                AnimationState* st = (*m.Animations()[component])[clip];
                REQUIRE(st != nullptr);
                CHECK(st->length == Bits(a.at("length").get<std::string>()));
                CHECK(m.Rig().Animations()[component].owner == a.at("owner").get<int>());
                CHECK(m.Animations()[component]->isPlaying() == a.at("auto").get<bool>());
                for (const auto& s : a.at("samples")) {
                    m.Rig().ResetLocal();
                    m.SampleState(component, clip, Bits(s.at("t").get<std::string>()));
                    std::string first;
                    CHECK_MESSAGE(ComparePoses(m, s.at("nodes"), first) == 0, first);
                    ++samples;
                }
            }
        }
        if (r.contains("generic")) {
            for (const auto& g : r["generic"]) {
                std::unique_ptr<Part> part = NewPart(name);
                auto* a = dynamic_cast<ModuleAnimateGeneric*>(part->Modules().GetModule(g.at("module").get<size_t>()));
                REQUIRE(a != nullptr);
                host.BeforePartStart(*part);
                a->OnStart(StartState::Flying);
                PartModel& m = host.ModelOf(*part);
                const auto frame = [&] {
                    host.FixedUpdate(*part);
                    host.Update(*part);
                    host.UpdateAnimations(*part, 0.02f);
                    host.LateUpdate(*part);
                };
                frame();
                std::string first;
                CHECK_MESSAGE(ComparePoses(m, g.at("start"), first) == 0, first);
                a->Toggle();
                int done = 0;
                for (const auto& f : g.at("frames")) {
                    const int n = f.at("frame").get<int>();
                    CAPTURE(n);
                    for (; done < n; ++done) frame();
                    first.clear();
                    CHECK_MESSAGE(ComparePoses(m, f.at("nodes"), first) == 0, first);
                    ++generics;
                }
            }
        }
        if (r.contains("ladder")) {
            std::unique_ptr<Part> part = NewPart(name);
            auto* l = Module<RetractableLadder>(*part);
            REQUIRE(l != nullptr);
            host.BeforePartStart(*part);
            l->OnStart(StartState::Flying);
            CHECK(l->errors.empty());
            PartModel& m = host.ModelOf(*part);
            const auto frame = [&] {
                host.FixedUpdate(*part);
                host.Update(*part);
                host.UpdateAnimations(*part, 0.02f);
            };
            frame();
            std::string first;
            CHECK_MESSAGE(ComparePoses(m, r["ladder"].at("retracted"), first) == 0, first);
            l->Extend();
            int done = 0;
            for (const auto& f : r["ladder"].at("frames")) {
                const int n = f.at("frame").get<int>();
                CAPTURE(n);
                for (; done < n; ++done) frame();
                first.clear();
                CHECK_MESSAGE(ComparePoses(m, f.at("nodes"), first) == 0, first);
                ++ladders;
            }
        }
        if (r.contains("damage")) {
            std::unique_ptr<Part> part = NewPart(name);
            auto* d = Module<ModuleWheels::ModuleWheelDamage>(*part);
            REQUIRE(d != nullptr);
            // ModuleWheelDamage.OnStart forces a change to the persistent state (ModuleWheelDamage.cs:176)
            d->Set<bool>("isDamaged", true);
            d->SetDamaged(false);
            CHECK(Hidden(host.ModelOf(*part)) == r["damage"].at("whole").get<std::vector<int>>());
            d->SetDamaged(true);
            CHECK(Hidden(host.ModelOf(*part)) == r["damage"].at("damaged").get<std::vector<int>>());
            ++damages;
        }
    }
    ModuleGimbal::findModelTransforms = savedTransforms;
    MESSAGE(parts << " parts, " << variants << " variants, " << shrouds << " shroud cases (" << reparented << " re-parented), " << gimbals << " gimbal rotations, " << surfaces
                  << " control surface poses, " << samples << " clip samples, " << generics << " generic animation frames, " << ladders << " ladder frames, " << damages
                  << " wheels");
    CHECK(parts == static_cast<int>(ref.at("parts").size()));
    CHECK(variants == 10);
    CHECK(shrouds == 30);
    CHECK(damages == 4);
    CHECK(ladders == 6);
}

TEST_CASE("WP-UE-10 look-at and constrain modules: the movers' poses in part space against the float64 reference") {
    const ProcessScope process;
    if (!process.ok) return;
    const nlohmann::json ref = LoadReference();
    PartModelHost host(StockPrototype);
    host.Install();
    int lookAts = 0, constrains = 0;
    double worstPosition = 0.0, worstRotation = 0.0;
    for (auto it = ref.at("parts").begin(); it != ref.at("parts").end(); ++it) {
        if (!it.value().contains("constraints")) continue;
        const nlohmann::json& r = it.value()["constraints"];
        CAPTURE(it.key());
        std::unique_ptr<Part> part = NewPart(it.key());
        REQUIRE(part != nullptr);
        host.BeforePartStart(*part);
        PartModel& m = host.ModelOf(*part);
        for (const auto& c : r.at("modules")) {
            const bool lookAt = c.at("kind").get<std::string>() == "FXModuleLookAtConstraint";
            PartModule* module = part->Modules().GetModule(c.at("module").get<size_t>());
            REQUIRE((lookAt ? dynamic_cast<FXModuleLookAtConstraint*>(module) != nullptr : dynamic_cast<FXModuleConstrainPosition*>(module) != nullptr));
            module->OnStart(StartState::Flying);
            (lookAt ? lookAts : constrains) += static_cast<int>(c.at("pairs").size());
        }
        for (size_t a = 0; a < m.Animations().size(); ++a)
            for (const auto& st : m.Animations()[a]->States()) m.SampleState(a, st->name, st->length * 0.4f);
        host.LateUpdate(*part);
        for (auto mv = r.at("movers").begin(); mv != r.at("movers").end(); ++mv) {
            const std::vector<double> want = mv.value().get<std::vector<double>>();
            const int node = std::stoi(mv.key());
            CAPTURE(m.Rig().At(node).name);
            const mu::RigPose have = m.Rig().PartSpace(node);
            const double q[4] = {have.rotation.x, have.rotation.y, have.rotation.z, have.rotation.w};
            const double sign = q[0] * want[3] + q[1] * want[4] + q[2] * want[5] + q[3] * want[6] < 0.0 ? -1.0 : 1.0;
            double dr = 0.0;
            for (size_t k = 0; k < 4; ++k) dr = std::max(dr, std::fabs(sign * q[k] - want[3 + k]));
            const double dp = (Vector3d(have.position) - Vector3d(want[0], want[1], want[2])).magnitude();
            worstPosition = std::max(worstPosition, dp);
            worstRotation = std::max(worstRotation, dr);
            CHECK(dr < 1e-5);  // float32 positions and rotations of a few operations each against float64
            CHECK(dp < 1e-5);
        }
    }
    MESSAGE(lookAts << " look-at pairs, " << constrains << " constrained pairs; worst quaternion component " << worstRotation << ", worst position " << worstPosition << " m");
    CHECK(lookAts == 36);
    CHECK(constrains == 3);
}

TEST_CASE("WP-UE-10 the transform lookups that failed in flight: the modules find their transforms on the part's model, and fail without one") {
    const ProcessScope process;
    if (!process.ok) return;
    // the renderer hierarchy KSP reported in game: `<path of the renderer's transform>:<material>:<property>` per part
    std::map<std::string, std::vector<std::string>> paths;
    {
        std::ifstream f(std::string(KSPCORE_PROJECT_ROOT) + "/harness/captures/out2/part_database.json", std::ios::binary);
        REQUIRE(f.good());
        const nlohmann::json capture = nlohmann::json::parse(f);
        for (const auto& table : capture.at("tables"))
            for (const auto& row : table.at("rows"))
                if (row.size() > 3 && row[3].is_string()) {
                    const std::string cell = row[3].get<std::string>();
                    if (cell.rfind("model/", 0) == 0 && row[0].is_string()) paths[row[0].get<std::string>()].push_back(cell.substr(0, cell.find(':')));
                }
    }
    // a model with the captured transforms (names and parents only)
    const auto captured = [&](const std::string& part) {
        auto proto = std::make_shared<PartModelPrototype>();
        auto model = std::make_shared<mu::Model>();
        for (const std::string& path : paths[part]) {
            mu::Node* at = &model->root;
            size_t i = path.find('/');
            while (i != std::string::npos) {
                const size_t j = path.find('/', i + 1);
                const std::string name = path.substr(i + 1, j == std::string::npos ? std::string::npos : j - i - 1);
                mu::Node* next = nullptr;
                for (mu::Node& c : at->children)
                    if (c.name == name) next = &c;
                if (next == nullptr) {
                    at->children.emplace_back();
                    next = &at->children.back();
                    next->name = name;
                    next->scale = Vector3f(1.0f, 1.0f, 1.0f);
                }
                at = next;
                i = j;
            }
        }
        proto->models.push_back(model);
        mu::ModelInstance mi;
        mi.model = model.get();
        proto->rig = mu::PartModelRig::Build(1.0f, {mi});
        return proto;
    };
    const auto start = [](const std::string& name) {
        std::unique_ptr<Part> part = NewPart(name);
        REQUIRE(part != nullptr);
        Log().clear();
        kspcore_set_log_callback(&Capture, nullptr);
        for (size_t i = 0; i < part->Modules().Count(); ++i)
            if (auto* d = dynamic_cast<ModuleDeployablePart*>(part->Modules().GetModule(i))) d->OnStart(StartState::Flying);
        kspcore_set_log_callback(nullptr, nullptr);
        int failures = 0;
        for (const std::string& l : Log())
            if (l.find("Could not find the pivotName") != std::string::npos) ++failures;
        return failures;
    };
    // The antenna: pivotName / raycastTransformName = AntennaHolster, a renderer node in KSP's own report. (solarPanels5's `suncatcher` draws nothing, so the
    // capture cannot name it: not checked here.)
    const std::string name = "mediumDishAntenna";
    REQUIRE(!paths[name].empty());
    CHECK(start(name) > 0);  // no host: the lookup fails
    {
        PartModelHost none([](const Part&) { return nullptr; });
        none.Install();
        CHECK(start(name) > 0);  // a host, but no readable model (the repository's zero-byte .mu)
    }
    {
        PartModelHost host([&](const Part& p) { return captured(p.partInfo->name); });
        host.Install();
        CHECK(start(name) == 0);
    }
    // The landing leg on its committed model: the wheel host builds suspension, wheel collider and deployment from the part's rig (test_vessel_wheels.cpp); the
    // names the modules ask for are there
    PartModelHost host(StockPrototype);
    host.Install();
    std::unique_ptr<Part> leg = NewPart("landingLeg1-2");
    REQUIRE(leg != nullptr);
    for (const char* asked : {"leg", "piston", "foot", "wheelCollider"}) {
        CAPTURE(asked);
        CHECK(host.ModelOf(*leg).Find(asked) >= 0);
    }
}

TEST_CASE("WP-FIX-27 flag part: mass and price of the chosen size (flagSize1.cfg), a panel is a part with a body of its own") {
    const ProcessScope process;
    if (!process.ok) return;
    std::unique_ptr<Part> part = NewPart("flagPartSize1");
    REQUIRE(part != nullptr);
    auto* flag = Module<FlagDecalBackground>(*part);
    auto* variants = Module<ModulePartVariants>(*part);
    REQUIRE(flag != nullptr);
    REQUIRE(variants != nullptr);
    CHECK(flag->flagMeshes.size() == 12);
    part->ModulesOnStart(StartState::Orbital);
    const auto choose = [&](const char* variant, int size) {
        CHECK(variants->SetVariant(variant));
        flag->Set<int32_t>("flagSize", size);
        flag->EnableCurrentFlagMesh();
    };
    // FlagDecalBackground.cs:417: every mesh of the size and variant writes the two, the landscape one stands after the portrait one of the cfg
    struct Want {
        const char* variant;
        int size;
        float mass, cost;
    };
    for (const Want& w : {Want{"White", 0, 0.0f, 0.0f}, Want{"White", 2, 0.00075f, 15.0f}, Want{"WhitePanel", 0, 0.00045f, 5.0f},
                          Want{"DarkPanel", 1, 0.00195f, 15.0f}, Want{"OrangePanel", 2, 0.00795f, 35.0f}}) {
        CAPTURE(w.variant);
        CAPTURE(w.size);
        choose(w.variant, w.size);
        CHECK(flag->GetModuleMass(0.0f, ModifierStagingSituation::CURRENT) == w.mass);
        CHECK(flag->GetModuleCost(0.0f, ModifierStagingSituation::CURRENT) == w.cost);
    }
    CHECK(flag->SizeOptions().size() == 3);
    part->fields.physicalSignificance = static_cast<int32_t>(Part_PhysicalSignificance::NONE);
    part->hasRigidbody = false;
    CHECK(variants->SetVariant("White"));
    CHECK(part->fields.PhysicsSignificance == 1);
    CHECK_FALSE(part->hasRigidbody);
    CHECK(variants->SetVariant("WhitePanel"));
    CHECK(part->fields.PhysicsSignificance == 0);
    CHECK(part->fields.dragModel == static_cast<int32_t>(PartDragModel::CUBE));
    CHECK(part->fields.physicalSignificance == static_cast<int32_t>(Part_PhysicalSignificance::FULL));
    CHECK(part->hasRigidbody);
}
