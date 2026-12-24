// WP-FIX-20: Part.FindModelTransform(s) (Part.cs:5079 / :5147) for the modules that push, steer and breathe: ModuleEngines, ModuleGimbal, ModuleRCS,
// ModuleResourceIntake and ModuleControlSurface. One source for the flight and the editor.
//
// Before, only the 19 engines of core/data/engine_thrust_transforms.json (WP-17b) had transforms; every other stock engine, every RCS block and every intake had none,
// and without one KSP's own code gives no thrust and takes in no air. Now the part's model answers. The 19 keep the values of the table: the same numbers as before,
// bit for bit, so no watched flight moves.
//
// Exact against the C#: which transforms are found, their order, activeInHierarchy (RCS nozzles that a part variant hides). Approximate: a pose is composed in part space
// and then placed on the part, where Unity composes the world pose in float32 down the whole chain (last bits). Engines and gimbals use the prefab's pose (a gimbal's own
// rotation is applied by PartModuleForces); an animation that moves a thrust transform is not followed.
//
// A part whose model cannot be read (the repository's GameData mirror has empty .mu files, a few parts have a reduced model) has no transforms, as a KSP part without
// them: no thrust, no RCS, an intake that reads "closed". That is logged once for each part type.
#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "engine_thrust_transforms.hpp"
#include "ksp/modules/module_rcs.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/parts/part_model_rig.hpp"
#include "ksp/physics/part_forces.hpp"

namespace ksp::host {

class PartModelHost;

class PartTransforms {
public:
    PartTransforms(const std::string& engineTablePath, PartModelHost& models);
    ~PartTransforms();
    PartTransforms(const PartTransforms&) = delete;
    PartTransforms& operator=(const PartTransforms&) = delete;

    // the statics the modules look their transforms up with (OnLoad / OnStart): flight and editor
    void Install();
    // what PartModuleForces asks every tick
    void Install(physics::PartModuleForces& forces);

    // Part.FindModelTransforms(name) with each transform's chain from "model" down, at the prefab's pose
    std::vector<physics::ModelTransformChain> Chains(const Part& part, const std::string& name) const;
    // the thrust transforms in part space at the prefab's pose
    const std::vector<PartTransform>& Thrust(const Part& part, const std::string& name);
    // RCS nozzles in part space at their current pose
    std::vector<RCSThruster> Nozzles(Part& part, const std::string& name);
    // Part.FindModelTransform(name) in part space at its current pose; false: the model has no such transform. `readable` false: there is no model to ask
    bool Find(Part& part, const std::string& name, PartTransform& local, bool& readable);

private:
    using Key = std::pair<const void*, std::string>;  // a part type (its AvailablePart, or its prototype) and a transform name
    std::shared_ptr<const PartModelPrototype> Prototype(const Part& part) const;
    void Unreadable(const Part& part, const char* what);

    wp17b::EngineThrustTransforms table_;
    PartModelHost& models_;
    std::map<Key, std::vector<PartTransform>> thrust_;
    std::map<Key, std::vector<int>> nodes_;  // of a rig: the copies of one prototype have the same nodes
    std::set<std::string> logged_;
    bool installed_ = false;
};

}  // namespace ksp::host
