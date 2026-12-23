// WP-FIX-20: see part_transforms.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "part_transforms.hpp"

#include "ksp/core/log.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_resource_intake.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part_model.hpp"

namespace ksp::host {

using physics::ModelTransformChain;
using physics::ModelTransformNode;

PartTransforms::PartTransforms(const std::string& engineTablePath, PartModelHost& models)
    : table_(wp17b::EngineThrustTransforms::Load(engineTablePath)), models_(models) {}

PartTransforms::~PartTransforms() {
    if (!installed_) return;
    ModuleEngines::findModelTransforms = nullptr;
    ModuleGimbal::findModelTransforms = nullptr;
    ModuleGimbal::isThrustTransformInChildren = nullptr;
    ModuleRCS::findModelTransforms = nullptr;
    ModuleResourceIntake::findModelTransform = nullptr;
    Part::findReferenceTransform = nullptr;
}

std::shared_ptr<const PartModelPrototype> PartTransforms::Prototype(const Part& part) const {
    if (part.partInfo == nullptr) return nullptr;
    std::shared_ptr<const PartModelPrototype> p = GameProcess::Prototype(GameProcess::ModelId(part.partInfo->name));
    return p != nullptr && p->Valid() ? p : nullptr;
}

void PartTransforms::Unreadable(const Part& part, const char* what) {
    const std::string& name = part.partInfo != nullptr ? part.partInfo->name : part.gameObjectName;
    if (logged_.insert(name).second) log::Warning("[PartTransforms]: the model of " + name + " cannot be read: its " + what + " has no transforms and does nothing");
}

std::vector<ModelTransformChain> PartTransforms::Chains(const Part& part, const std::string& name) const {
    std::vector<ModelTransformChain> out;
    if (part.partInfo == nullptr) return out;
    if (const auto it = table_.Parts().find(part.partInfo->name); it != table_.Parts().end()) {
        // the table has the chains of the thrust transforms: a transform above one is found on them
        for (const auto& t : it->second.transforms) {
            ModelTransformChain c;
            for (size_t i = 0; i < t.chainNames.size(); ++i) {
                ModelTransformNode n;
                n.name = t.chainNames[i];
                n.localPosition = t.chainPositions[i];
                n.localRotation = t.chainRotations[i];
                n.localScale = t.chainScales[i];
                c.push_back(n);
                if (n.name != name) continue;
                bool seen = false;
                for (const ModelTransformChain& o : out) seen = seen || (o.size() == c.size() && physics::ChainIsAncestorOrSelf(o, c));
                if (!seen) out.push_back(c);
            }
        }
        return out;
    }
    const std::shared_ptr<const PartModelPrototype> prototype = Prototype(part);
    if (!prototype) return out;
    const mu::PartModelRig& rig = prototype->rig;
    for (int node : rig.FindAll(name)) {
        ModelTransformChain c;
        for (int i = node; i >= 0; i = rig.At(i).parent) {
            const mu::RigNode& r = rig.PrefabAt(i);
            ModelTransformNode n;
            n.name = r.name;
            n.localPosition = r.lp;
            n.localRotation = r.lr;
            n.localScale = r.ls;
            c.insert(c.begin(), std::move(n));
        }
        out.push_back(std::move(c));
    }
    return out;
}

const std::vector<PartTransform>& PartTransforms::Thrust(const Part& part, const std::string& name) {
    static const std::vector<PartTransform> none;
    if (part.partInfo == nullptr) return none;
    const Key key(part.partInfo, name);
    if (const auto it = thrust_.find(key); it != thrust_.end()) return it->second;
    std::vector<PartTransform> out;
    if (const auto it = table_.Parts().find(part.partInfo->name); it != table_.Parts().end()) {
        for (const auto& t : it->second.transforms) {
            if (t.name != name) continue;
            PartTransform l;
            l.position = t.partSpacePosition;
            l.rotation = wp17b::EngineThrustTransforms::ChainRotation(t);
            out.push_back(l);
        }
    } else {
        if (!Prototype(part)) Unreadable(part, "engine");
        for (const ModelTransformChain& c : Chains(part, name)) {
            PartTransform l;
            l.position = physics::ChainPartSpacePosition(c);
            l.rotation = physics::ChainPartSpaceRotation(c);
            out.push_back(l);
        }
    }
    return thrust_.emplace(key, std::move(out)).first->second;
}

std::vector<RCSThruster> PartTransforms::Nozzles(Part& part, const std::string& name) {
    std::vector<RCSThruster> out;
    const std::shared_ptr<mu::PartModelRig> rig = models_.LiveRig(part);
    if (!rig || !rig->Valid() || part.model == nullptr) return out;
    const Key key(part.model->Prototype().get(), name);
    auto it = nodes_.find(key);
    if (it == nodes_.end()) it = nodes_.emplace(key, rig->FindAll(name)).first;
    for (int node : it->second) {
        const mu::RigPose pose = rig->PartSpace(node);
        RCSThruster t;
        t.position = pose.position;
        t.up = mu::RotateNative(pose.rotation, Vector3f(0.0f, 1.0f, 0.0f));
        t.forward = mu::RotateNative(pose.rotation, Vector3f(0.0f, 0.0f, 1.0f));
        t.activeInHierarchy = rig->ActiveInHierarchy(node);
        out.push_back(t);
    }
    return out;
}

bool PartTransforms::Find(Part& part, const std::string& name, PartTransform& local, bool& readable) {
    local = PartTransform{};
    const std::shared_ptr<mu::PartModelRig> rig = models_.LiveRig(part);
    readable = rig != nullptr && rig->Valid();
    const int node = readable ? rig->Find(name) : -1;
    if (node < 0) return false;
    const mu::RigPose pose = rig->PartSpace(node);
    local.position = pose.position;
    local.rotation = pose.rotation;
    return true;
}

void PartTransforms::Install() {
    installed_ = true;
    ModuleEngines::findModelTransforms = [this](Part& p, const std::string& name) {  // ModuleEngines.cs:665
        std::vector<PartTransform> world;
        for (const PartTransform& l : Thrust(p, name)) world.push_back(physics::ChildTransform(p.partTransform, l));
        return world;
    };
    const physics::ModelTransformChains chains = [this](Part& p, const std::string& name) { return Chains(p, name); };
    ModuleGimbal::findModelTransforms = physics::GimbalFindModelTransformsHook(chains);  // ModuleGimbal.cs:249
    ModuleGimbal::isThrustTransformInChildren = physics::ThrustBelowGimbalHook(chains);
    ModuleRCS::findModelTransforms = [this](Part& p, const std::string& name) {  // ModuleRCS.cs:493
        if (!models_.LiveRig(p) || !models_.LiveRig(p)->Valid()) Unreadable(p, "RCS");
        std::vector<RCSThruster> world = Nozzles(p, name);
        for (RCSThruster& t : world) {
            t.position = p.partTransform.TransformPoint(t.position);
            t.up = p.partTransform.TransformDirection(t.up);
            t.forward = p.partTransform.TransformDirection(t.forward);
        }
        return world;
    };
    ModuleResourceIntake::findModelTransform = [this](Part& p, const std::string& name) {  // ModuleResourceIntake.cs:89
        PartTransform local;
        bool readable = false;
        const bool found = Find(p, name, local, readable);
        if (!readable) Unreadable(p, "air intake");
        return found;
    };
    Part::findReferenceTransform = [this](Part& p, const std::string& name, PartTransform& local) {  // Part.cs:1567: "Control from Here" on a docking port
        bool readable = false;
        return Find(p, name, local, readable);
    };
}

void PartTransforms::Install(physics::PartModuleForces& forces) {
    Install();
    forces.hooks.engineThrustTransforms = [this](Part& p, const ModuleEngines& e) { return Thrust(p, e.Get<std::string>("thrustVectorTransformName")); };
    forces.hooks.modelTransformChains = [this](Part& p, const std::string& name) { return Chains(p, name); };
    forces.hooks.rcsThrusters = [this](Part& p, const ModuleRCS& r) { return Nozzles(p, r.Get<std::string>("thrusterTransformName")); };
    // ModuleControlSurface.cs:294 and the intake's forward (ModuleResourceIntake.cs:209). A control surface of a part whose model cannot be read stays as before: present
    forces.hooks.modelTransform = [this](Part& p, const std::string& name, PartTransform& local) {
        bool readable = false;
        const bool found = Find(p, name, local, readable);
        return found || !readable;
    };
}

}  // namespace ksp::host
