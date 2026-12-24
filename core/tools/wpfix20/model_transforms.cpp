// WP-FIX-20 / WP-FIX-21: do the parts' models have the transforms that engines, gimbals, RCS blocks and air intakes push and breathe with, and are they the ones of the
// tables core/data/engine_thrust_transforms.json and rcs_thruster_transforms.json, bit for bit?
//
//   model_transforms <game_root> <data_dir> <scratch dir> [<reduced_model_dir>]
//
// ctest tools.wpfix21_model_and_table: over the repository's GameData mirror with its reduced models (the full node trees of 19 engines and a few other parts); a part
// without a readable model is counted. By hand: over a whole install, which has every model. The numbers in core/STATUS.md (WP-FIX-20, WP-FIX-21) are from it.
//
// For every part with one of the four modules: how many transforms of the name in its cfg its model has, as the hosted flight looks them up
// (src/host/part_transforms.cpp). A part without one pushes nothing and takes in no air. For engines, gimbals and RCS: the model's chain (names, local positions,
// rotations and scales) against the table's, and the place and direction that tools/wp17/mu_transforms.py computed (in Python, from the same file) against the C++ ones.
// Then the other modules that take a place, a direction or a moving piece from a transform by its name (decoupler anchors, launch clamps, parachutes, solar panels, radiators,
// antennas, drills, docking ports, claws, control surfaces, seats): the port looks all of them up in the part's live model (src/host/part_model_host.cpp, game_host.cpp),
// none in a list; here whether the model has them. A name the cfg leaves empty is not counted.
// Exit code 1: a stock engine or RCS part is in no table, or a bit differs, or a readable model lacks a transform.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../../src/host/host_internal.hpp"
#include "../../src/host/part_transforms.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_rcs.hpp"
#include "ksp/modules/module_resource_intake.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/parts/part_module_data.hpp"
#include "ksp/physics/part_forces.hpp"

namespace {

using namespace ksp;
using physics::ModelTransformChain;

struct Kind {
    int modules = 0, found = 0, transforms = 0, compared = 0;
    std::vector<std::string> without, unreadable;
};

struct Named {
    const char* module;  // a class, with those derived from it
    const char* field;
};
const Named kOthers[] = {
    {"ModuleAnchoredDecoupler", "anchorName"}, {"LaunchClamp", "trf_towerPivot_name"}, {"LaunchClamp", "trf_towerStretch_name"}, {"LaunchClamp", "trf_anchor_name"},
    {"LaunchClamp", "trf_animationRoot_name"}, {"ModuleParachute", "canopyName"}, {"ModuleParachute", "capName"}, {"ModuleDeployablePart", "pivotName"},
    {"ModuleDeployablePart", "secondaryTransformName"}, {"ModuleDeployablePart", "breakName"}, {"ModuleResourceHarvester", "ImpactTransform"},
    {"ModuleAsteroidDrill", "ImpactTransform"}, {"ModuleDockingNode", "nodeTransformName"}, {"ModuleDockingNode", "controlTransformName"},
    {"ModuleDockingNode", "rotationTransformName"}, {"ModuleGrappleNode", "nodeTransformName"}, {"ModuleGrappleNode", "controlTransformName"},
    {"ModuleControlSurface", "transformName"}, {"KerbalSeat", "seatPivotName"}, {"KerbalSeat", "controlTransformName"},
};

template <class T>
bool Bits(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}


bool Same(const ModelTransformChain& a, const ModelTransformChain& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].name != b[i].name || !Bits(a[i].localPosition, b[i].localPosition) || !Bits(a[i].localRotation, b[i].localRotation) || !Bits(a[i].localScale, b[i].localScale)) return false;
    return true;
}

std::string Path(const ModelTransformChain& c) {
    std::string s;
    for (const auto& n : c) s += "/" + n.name;
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: model_transforms <game_root> <data_dir> <scratch dir> [<reduced_model_dir>]\n");
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    host::GameConfig cfg;
    cfg.gameRoot = argv[1];
    cfg.dataDir = argv[2];
    cfg.savesDir = std::string(argv[3]) + "/ksp/saves";
    if (argc > 4) cfg.reducedModelDir = argv[4];
    std::string error;
    if (!host::GameProcess::Init(cfg, error) || !host::GameProcess::LoadDatabase(nullptr, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    int failed = 0;
    {
        host::PartModelHost models([](const Part& p) { return p.partInfo != nullptr ? host::GameProcess::Prototype(host::GameProcess::ModelId(p.partInfo->name)) : nullptr; }, nullptr);
        host::PartTransforms transforms(cfg.dataDir, models);
        const auto engines = wp17b::EngineThrustTransforms::Load(std::filesystem::path(argv[2]) / "engine_thrust_transforms.json");
        const auto thrusters = wp17b::EngineThrustTransforms::Load(std::filesystem::path(argv[2]) / "rcs_thruster_transforms.json", "thrusterTransformName");
        std::map<std::string, Kind> kinds, others;
        int listed = 0;
        for (const auto& up : host::ProcessGameData().parts.loadedParts) {
            if (!up->partPrefab) continue;
            Part& part = *up->partPrefab;
            const std::shared_ptr<const PartModelPrototype> prototype = host::GameProcess::Prototype(host::GameProcess::ModelId(up->name));
            const bool readable = prototype != nullptr && prototype->Valid();
            for (const PartModuleData& md : part.ModuleData) {
                if (!md.module) continue;
                for (const Named& o : kOthers) {
                    if (!md.module->IsA(o.module)) continue;
                    const std::string wanted = md.module->Get<std::string>(o.field);
                    if (wanted.empty()) continue;
                    Kind& k = others[std::string(o.module) + "." + o.field];
                    ++k.modules;
                    if (!readable) k.unreadable.push_back(up->name);
                    else if (prototype->rig.Find(wanted) >= 0) ++k.found;
                    else if (up->name == "Magnetometer" && wanted == "sunPivot") continue;  // KSP's default name, not in the cfg nor in its model: no pivot (ModuleDeployablePart.cs:547)
                    else k.without.push_back(up->name + "/" + wanted), ++failed;
                }
                std::string kind, name;
                if (dynamic_cast<ModuleEngines*>(md.module.get()) != nullptr) kind = "engines", name = md.module->Get<std::string>("thrustVectorTransformName");
                else if (dynamic_cast<ModuleGimbal*>(md.module.get()) != nullptr) kind = "gimbals", name = md.module->Get<std::string>("gimbalTransformName");
                else if (dynamic_cast<ModuleRCS*>(md.module.get()) != nullptr) kind = "RCS", name = md.module->Get<std::string>("thrusterTransformName");
                else if (dynamic_cast<ModuleResourceIntake*>(md.module.get()) != nullptr) kind = "intakes", name = md.module->Get<std::string>("intakeTransformName");
                else continue;
                Kind& k = kinds[kind];
                ++k.modules;
                const std::vector<ModelTransformChain> table = transforms.ListedChains(part, name);
                if (kind != "intakes" && table.empty()) {
                    std::printf("FAILED %s: no %s of its %s in the tables\n", up->name.c_str(), name.c_str(), kind.c_str());
                    ++failed;
                }
                if (!readable) {
                    k.unreadable.push_back(up->name);
                    continue;
                }
                const std::vector<ModelTransformChain> model = transforms.Chains(part, name);
                k.transforms += static_cast<int>(model.size());
                if (model.empty()) k.without.push_back(up->name + "/" + name);
                else ++k.found;
                if (kind == "intakes") continue;
                failed += model.empty();
                if (model.size() != table.size()) {
                    std::printf("FAILED %s: %zu transforms %s in the model, %zu in the table\n", up->name.c_str(), model.size(), name.c_str(), table.size());
                    ++failed;
                    continue;
                }
                for (size_t i = 0; i < model.size(); ++i) {
                    ++k.compared;
                    if (Same(model[i], table[i])) continue;
                    std::printf("FAILED %s %s %zu: %s in the model, %s in the table, or other bits\n", up->name.c_str(), name.c_str(), i, Path(model[i]).c_str(), Path(table[i]).c_str());
                    ++failed;
                }
            }
        }
        // the poses that the Python script computed for the tables, against the C++ composition of the same chains
        for (const auto* t : {&engines, &thrusters})
            for (const auto& [name, p] : t->Parts())
                for (const auto& e : p.transforms) {
                    ModelTransformChain c;
                    for (size_t i = 0; i < e.chainNames.size(); ++i) c.push_back({e.chainNames[i], e.chainPositions[i], e.chainRotations[i], e.chainScales[i]});
                    ++listed;
                    const PartTransform at = host::PartTransforms::Place(c);
                    if (Bits(at.position, e.partSpacePosition) && Bits(at.rotation, e.partSpaceRotation)) continue;
                    std::printf("FAILED %s %s: C++ and Python place it differently\n", name.c_str(), Path(c).c_str());
                    ++failed;
                }
        for (const auto& [kind, k] : kinds) {
            std::printf("%-8s %d modules; %d with a readable model that has the transforms (%d, %d compared with the table), %zu without, %zu with an unreadable model\n", kind.c_str(), k.modules,
                        k.found, k.transforms, k.compared, k.without.size(), k.unreadable.size());
            for (const std::string& n : k.without) std::printf("  without: %s\n", n.c_str());
        }
        for (const auto& [kind, k] : others) {
            std::printf("%-44s %3d on stock parts: %3d in the model, %zu not, %zu with an unreadable model\n", kind.c_str(), k.modules, k.found, k.without.size(), k.unreadable.size());
            for (const std::string& n : k.without) std::printf("  FAILED without: %s\n", n.c_str());
            if (k.found > 0)
                for (const std::string& n : k.unreadable) std::printf("  unreadable: %s\n", n.c_str());
        }
        std::printf("tables: %zu engines, %zu parts with RCS; %d poses computed twice\n", engines.Parts().size(), thrusters.Parts().size(), listed);
    }
    host::GameProcess::Shutdown();
    std::printf(failed == 0 ? "OK\n" : "%d FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
