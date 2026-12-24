// WP-FIX-20 / WP-FIX-21: Part.FindModelTransform(s) (Part.cs:5079 / :5147) for the modules that push, steer and breathe: ModuleEngines, ModuleGimbal,
// ModuleRCS, ModuleResourceIntake and ModuleControlSurface. One source for the flight and the editor.
//
// The part's own model answers (stock, new parts and mods alike). Where there is no model file to read (the repository's GameData mirror has empty .mu files)
// two tables of the stock parts stand in for engines, gimbals and RCS thrusters: core/data/engine_thrust_transforms.json (39 engines) and
// rcs_thruster_transforms.json (6 parts), made from the models by tools/wp17/mu_transforms.py. Both ways give the same bits
// (tools/wpfix20/model_transforms.cpp: a test over the repository's reduced models, by hand over a whole install).
//
// Exact against the C#: which transforms are found, their order, activeInHierarchy (RCS nozzles that a part variant hides). Approximate: a pose is composed in part space
// and then placed on the part, where Unity composes the world pose in float32 down the whole chain (last bits). Engines and gimbals use the prefab's pose (a gimbal's own
// rotation is applied by PartModuleForces); an animation that moves a thrust transform is not followed.
//
// An engine without a thrust transform burns and pushes nothing, as in KSP: ModuleEngines.cs:1552 goes over an empty list, and says nothing about it. An RCS block without
// a thruster transform does nothing (ModuleRCS.cs:491 writes a line to the log). Here each such part type gets one warning with its name.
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
    // dataDir: the folder with the two tables
    PartTransforms(const std::string& dataDir, PartModelHost& models);
    ~PartTransforms();
    PartTransforms(const PartTransforms&) = delete;
    PartTransforms& operator=(const PartTransforms&) = delete;

    // the statics the modules look their transforms up with (OnLoad / OnStart): flight and editor
    void Install();
    // what PartModuleForces asks every tick
    void Install(physics::PartModuleForces& forces);

    // Part.FindModelTransforms(name) with each transform's chain from "model" down, at the prefab's pose
    std::vector<physics::ModelTransformChain> Chains(const Part& part, const std::string& name) const;
    // a chain's last transform in part space
    static PartTransform Place(const physics::ModelTransformChain& chain);
    // the thrust transforms in part space at the prefab's pose
    const std::vector<PartTransform>& Thrust(const Part& part, const std::string& name);
    // the chains from the tables alone, whether there is a model or not (tests compare them with the model's)
    std::vector<physics::ModelTransformChain> ListedChains(const Part& part, const std::string& name) const;
    // RCS nozzles in part space at their current pose; from the table: at the prefab's pose, the ones that the part's variant hides inactive
    std::vector<RCSThruster> Nozzles(Part& part, const std::string& name);
    // Part.FindModelTransform(name) in part space at its current pose; false: the model has no such transform. `readable` false: there is no model to ask
    bool Find(Part& part, const std::string& name, PartTransform& local, bool& readable);

private:
    using Key = std::pair<const void*, std::string>;  // a part type (its AvailablePart, or its prototype) and a transform name
    std::shared_ptr<const PartModelPrototype> Prototype(const Part& part) const;
    static void Warn(const Part& part, const char* what, const std::string& text);
    void Unreadable(const Part& part, const char* what);
    void Without(const Part& part, const char* what, const std::string& name);

    wp17b::EngineThrustTransforms engines_, thrusters_;
    PartModelHost& models_;
    std::map<Key, std::vector<PartTransform>> thrust_;
    std::map<Key, std::vector<int>> nodes_;  // of a rig: the copies of one prototype have the same nodes
    bool installed_ = false;
};

}  // namespace ksp::host
