// WP-FIX-20 / WP-FIX-21: see part_transforms.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "part_transforms.hpp"

#include "ksp/core/log.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/modules/module_resource_intake.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/unity/quaternion_native.hpp"

namespace ksp::host {

using physics::ModelTransformChain;
using physics::ModelTransformNode;

PartTransforms::PartTransforms(const std::string& dataDir, PartModelHost& models)
    : engines_(wp17b::EngineThrustTransforms::Load(dataDir + "/engine_thrust_transforms.json")),
      thrusters_(wp17b::EngineThrustTransforms::Load(dataDir + "/rcs_thruster_transforms.json", "thrusterTransformName")),
      models_(models) {}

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

// one line for each part type and transform, once in a run of the game: flight and editor, however often the scene changes
void PartTransforms::Warn(const Part& part, const char* what, const std::string& text) {
    static std::set<std::string> logged;
    const std::string& type = part.partInfo != nullptr ? part.partInfo->name : part.gameObjectName;
    if (logged.insert(type + "/" + what).second) log::Warning("[PartTransforms]: the model of " + type + text);
}

void PartTransforms::Unreadable(const Part& part, const char* what) {
    Warn(part, what, std::string(" cannot be read: its ") + what + " has no transforms and does nothing");
}

void PartTransforms::Without(const Part& part, const char* what, const std::string& name) {
    if (!Prototype(part)) return Unreadable(part, what);
    Warn(part, what, " has no transform '" + name + "': its " + what + " runs and pushes nothing");
}

namespace {

ModelTransformChain ListedChain(const wp17b::EngineThrustTransform& t, size_t count) {
    ModelTransformChain c;
    for (size_t i = 0; i < count; ++i) {
        ModelTransformNode n;
        n.name = t.chainNames[i];
        n.localPosition = t.chainPositions[i];
        n.localRotation = t.chainRotations[i];
        n.localScale = t.chainScales[i];
        c.push_back(std::move(n));
    }
    return c;
}

// The listed transforms called `name`: the thrust transforms themselves, the gimbals listed on their own, else those above a thrust transform, each once
std::vector<ModelTransformChain> ListedNamed(const wp17b::EngineThrustPart& p, const std::string& name) {
    std::vector<ModelTransformChain> out;
    for (const auto* list : {&p.transforms, &p.gimbals})
        if (out.empty())
            for (const auto& t : *list)
                if (t.name == name) out.push_back(ListedChain(t, t.chainNames.size()));
    if (!out.empty()) return out;
    for (const auto& t : p.transforms)
        for (size_t i = 0; i < t.chainNames.size(); ++i) {
            if (t.chainNames[i] != name) continue;
            ModelTransformChain c = ListedChain(t, i + 1);
            bool seen = false;
            for (const ModelTransformChain& o : out) seen = seen || (o.size() == c.size() && physics::ChainIsAncestorOrSelf(o, c));
            if (!seen) out.push_back(std::move(c));
        }
    return out;
}

// PartModelRig::PartSpace over a listed chain: Transform.position / .rotation as the native code composes them, root first
mu::RigPose ListedPose(const ModelTransformChain& chain) {
    mu::RigPose w;
    for (const ModelTransformNode& n : chain) {
        const Vector3f r = mu::RotateNative(w.rotation, Vector3f(w.scale.x * n.localPosition.x, w.scale.y * n.localPosition.y, w.scale.z * n.localPosition.z));
        w.position = Vector3f(w.position.x + r.x, w.position.y + r.y, w.position.z + r.z);
        w.rotation = UnityNative::Multiply(w.rotation, n.localRotation);
        w.scale = Vector3f(w.scale.x * n.localScale.x, w.scale.y * n.localScale.y, w.scale.z * n.localScale.z);
    }
    return w;
}

// PartVariant.cs:471 UpdateModel, for a part whose model is not here: is a transform with these ancestors switched off by the part's variant?
bool HiddenByVariant(Part& part, const ModelTransformChain& chain) {
    ModulePartVariants* m = nullptr;
    for (size_t i = 0; m == nullptr && i < part.Modules().Count(); ++i) m = dynamic_cast<ModulePartVariants*>(part.Modules().GetModule(i));
    if (m == nullptr || m->variantListNull) return false;
    const size_t index = static_cast<size_t>(m->GetCurrentVariantIndex());
    if (index >= m->variantList.size()) return false;
    for (const ModelTransformNode& n : chain) {
        bool active = true;
        for (const PartGameObjectInfo& g : m->variantList[index]->infoGameObjects)
            if (g.Name() == n.name) active = g.Status();
        if (!active) return true;
    }
    return false;
}

}  // namespace

std::vector<ModelTransformChain> PartTransforms::ListedChains(const Part& part, const std::string& name) const {
    if (part.partInfo == nullptr) return {};
    for (const wp17b::EngineThrustTransforms* table : {&engines_, &thrusters_}) {
        const auto it = table->Parts().find(part.partInfo->name);
        if (it == table->Parts().end()) continue;
        std::vector<ModelTransformChain> out = ListedNamed(it->second, name);
        if (!out.empty()) return out;
    }
    return {};
}

std::vector<ModelTransformChain> PartTransforms::Chains(const Part& part, const std::string& name) const {
    const std::shared_ptr<const PartModelPrototype> prototype = Prototype(part);
    if (!prototype) return ListedChains(part, name);
    std::vector<ModelTransformChain> out;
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

// The position with the native code's rounding (one float32 per operation), as PartSpace and tools/wp17/mu_transforms.py have it; ChainPartSpacePosition composes the
// same steps with Mono's rounding and differs in the last bit for some parts. The rotation from the leaf up, as Transform.rotation does.
PartTransform PartTransforms::Place(const ModelTransformChain& chain) {
    PartTransform l;
    l.position = ListedPose(chain).position;
    l.rotation = physics::ChainPartSpaceRotation(chain);
    return l;
}

const std::vector<PartTransform>& PartTransforms::Thrust(const Part& part, const std::string& name) {
    static const std::vector<PartTransform> none;
    if (part.partInfo == nullptr) return none;
    const Key key(part.partInfo, name);
    if (const auto it = thrust_.find(key); it != thrust_.end()) return it->second;
    std::vector<PartTransform> out;
    for (const ModelTransformChain& c : Chains(part, name)) out.push_back(Place(c));
    if (out.empty()) Without(part, "engine", name);
    return thrust_.emplace(key, std::move(out)).first->second;
}

std::vector<RCSThruster> PartTransforms::Nozzles(Part& part, const std::string& name) {
    std::vector<RCSThruster> out;
    const auto add = [&out](const Vector3f& position, const Quaternionf& rotation, bool active) {
        RCSThruster t;
        t.position = position;
        t.up = mu::RotateNative(rotation, Vector3f(0.0f, 1.0f, 0.0f));
        t.forward = mu::RotateNative(rotation, Vector3f(0.0f, 0.0f, 1.0f));
        t.activeInHierarchy = active;
        out.push_back(t);
    };
    const std::shared_ptr<mu::PartModelRig> rig = models_.LiveRig(part);
    if (!rig || !rig->Valid() || part.model == nullptr) {
        for (const ModelTransformChain& c : ListedChains(part, name)) {
            const mu::RigPose pose = ListedPose(c);
            add(pose.position, pose.rotation, !HiddenByVariant(part, c));
        }
        return out;
    }
    const Key key(part.model->Prototype().get(), name);
    auto it = nodes_.find(key);
    if (it == nodes_.end()) it = nodes_.emplace(key, rig->FindAll(name)).first;
    for (int node : it->second) {
        const mu::RigPose pose = rig->PartSpace(node);
        add(pose.position, pose.rotation, rig->ActiveInHierarchy(node));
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
        std::vector<RCSThruster> world = Nozzles(p, name);
        if (world.empty()) Without(p, "RCS", name);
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
