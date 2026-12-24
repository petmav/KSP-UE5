// WP-FIX-20, by hand (not a test): do the models of a game install have the transforms that its engines, RCS blocks and air intakes push and breathe with?
//
//   model_transforms <game_root> <data_dir> <scratch dir>
//
// For every part with a ModuleEngines, ModuleRCS or ModuleResourceIntake: how many transforms of the name in its cfg (thrustVectorTransformName, thrusterTransformName,
// intakeTransformName) the part's model has, as the hosted flight looks them up (src/host/part_transforms.cpp). A part without one gives no thrust and takes in no air.
// For the engines of core/data/engine_thrust_transforms.json, whose values the host keeps: how far the model's own transforms are from the table's.
// It reads the install and prints names, counts and differences; the numbers in core/STATUS.md (WP-FIX-20) are from it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../../src/host/host_internal.hpp"
#include "../support/engine_thrust_transforms.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_rcs.hpp"
#include "ksp/modules/module_resource_intake.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/parts/part_module_data.hpp"
#include "ksp/physics/part_forces.hpp"

namespace {

using namespace ksp;

struct Kind {
    int modules = 0, found = 0, transforms = 0;
    std::vector<std::string> without, unreadable;
};

physics::ModelTransformChain ChainTo(const mu::PartModelRig& rig, int node) {
    physics::ModelTransformChain c;
    for (int i = node; i >= 0; i = rig.At(i).parent) {
        const mu::RigNode& r = rig.PrefabAt(i);
        physics::ModelTransformNode n;
        n.name = r.name;
        n.localPosition = r.lp;
        n.localRotation = r.lr;
        n.localScale = r.ls;
        c.insert(c.begin(), std::move(n));
    }
    return c;
}

double Degrees(const Quaternionf& a, const Quaternionf& b) {
    // from the difference and not from the arc cosine, which cannot tell small angles
    const double s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0f ? -1.0 : 1.0;
    const double dx = a.x - s * b.x, dy = a.y - s * b.y, dz = a.z - s * b.z, dw = a.w - s * b.w;
    return 4.0 * std::asin(std::min(1.0, 0.5 * std::sqrt(dx * dx + dy * dy + dz * dz + dw * dw))) * 180.0 / 3.14159265358979323846;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: model_transforms <game_root> <data_dir> <scratch dir>\n");
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    host::GameConfig cfg;
    cfg.gameRoot = argv[1];
    cfg.dataDir = argv[2];
    cfg.savesDir = std::string(argv[3]) + "/ksp/saves";
    std::string error;
    if (!host::GameProcess::Init(cfg, error) || !host::GameProcess::LoadDatabase(nullptr, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    const wp17b::EngineThrustTransforms table = wp17b::EngineThrustTransforms::Load(std::filesystem::path(argv[2]) / "engine_thrust_transforms.json");
    std::map<std::string, Kind> kinds;
    double worstPlace = 0.0, worstAngle = 0.0;
    int compared = 0, tableParts = 0;
    for (const auto& up : host::ProcessGameData().parts.loadedParts) {
        if (!up->partPrefab) continue;
        const std::shared_ptr<const PartModelPrototype> prototype = host::GameProcess::Prototype(host::GameProcess::ModelId(up->name));
        const bool readable = prototype != nullptr && prototype->Valid();
        for (const PartModuleData& md : up->partPrefab->ModuleData) {
            if (!md.module) continue;
            std::string kind, name;
            if (dynamic_cast<ModuleEngines*>(md.module.get()) != nullptr) kind = "engines", name = md.module->Get<std::string>("thrustVectorTransformName");
            else if (dynamic_cast<ModuleRCS*>(md.module.get()) != nullptr) kind = "RCS", name = md.module->Get<std::string>("thrusterTransformName");
            else if (dynamic_cast<ModuleResourceIntake*>(md.module.get()) != nullptr) kind = "intakes", name = md.module->Get<std::string>("intakeTransformName");
            else continue;
            Kind& k = kinds[kind];
            ++k.modules;
            if (!readable) {
                k.unreadable.push_back(up->name);
                continue;
            }
            const std::vector<int> nodes = prototype->rig.FindAll(name);
            k.transforms += static_cast<int>(nodes.size());
            if (nodes.empty()) k.without.push_back(up->name + "/" + name);
            else ++k.found;
            const auto it = kind == "engines" ? table.Parts().find(up->name) : table.Parts().end();
            if (it == table.Parts().end()) continue;
            ++tableParts;
            std::vector<const wp17b::EngineThrustTransform*> want;
            for (const auto& t : it->second.transforms)
                if (t.name == name) want.push_back(&t);
            if (want.size() != nodes.size()) {
                std::printf("%s: %zu transforms %s in the table, %zu in the model\n", up->name.c_str(), want.size(), name.c_str(), nodes.size());
                continue;
            }
            for (size_t i = 0; i < want.size(); ++i) {
                const physics::ModelTransformChain c = ChainTo(prototype->rig, nodes[i]);
                const double place = (physics::ChainPartSpacePosition(c) - want[i]->partSpacePosition).magnitude();
                const double angle = Degrees(physics::ChainPartSpaceRotation(c), wp17b::EngineThrustTransforms::ChainRotation(*want[i]));
                worstPlace = std::max(worstPlace, place);
                worstAngle = std::max(worstAngle, angle);
                if (place > 1e-5 || angle > 1e-3) std::printf("%s %s %zu: %.6f m, %.5f degrees from the table\n", up->name.c_str(), name.c_str(), i, place, angle);
                ++compared;
            }
        }
    }
    for (const auto& [kind, k] : kinds) {
        std::printf("%-8s %d modules, %d with transforms (%d), %zu without, %zu with an unreadable model\n", kind.c_str(), k.modules, k.found, k.transforms, k.without.size(), k.unreadable.size());
        for (const std::string& n : k.without) std::printf("  without: %s\n", n.c_str());
    }
    std::printf("table: %d engines, %d transforms compared, at most %.3g m and %.3g degrees apart\n", tableParts, compared, worstPlace, worstAngle);
    host::GameProcess::Shutdown();
    return 0;
}
