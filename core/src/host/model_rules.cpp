// WP-FIX-19: see ksp/host/model_rules.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/host/model_rules.hpp"

#include <algorithm>

#include "ksp/config/config_node.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/compound_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_model_rig.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace {

std::string Value(const ConfigNode& n, const char* key) {
    const std::string* v = n.GetValuePtr(key);
    return v != nullptr ? *v : std::string();
}
std::string Str(const PartModule& m, const char* field) { return m.IsNull(field) ? std::string() : m.Get<std::string>(field); }

// string.Split(',') then IndexOf: whole, untrimmed entries
bool InList(const std::string& list, const std::string& entry) {
    size_t from = 0;
    while (true) {
        const size_t comma = list.find(',', from);
        if (list.substr(from, comma == std::string::npos ? std::string::npos : comma - from) == entry) return true;
        if (comma == std::string::npos) return false;
        from = comma + 1;
    }
}

// ModuleLight.cs:435 GetAngleVector ("Y-" turns the other way)
Quaternionf AngleRotation(const std::string& axis, float angle) {
    Vector3f v;
    if (axis.size() > 1 && axis[1] == '-') angle = 0.0f - angle;
    if (!axis.empty()) {
        const char c = axis[0];
        if (c == 'Z' || c == 'z') v.z = angle;
        else if (c == 'Y' || c == 'y') v.y = angle;
        else if (c == 'X' || c == 'x') v.x = angle;
    }
    return UnityNative::Euler(v);
}

}  // namespace

std::vector<FlagMesh> FlagMeshes(const ConfigNode& module) {
    std::vector<FlagMesh> out;
    for (const ConfigNode* n : module.GetNodes("MESH")) {
        FlagMesh m;
        m.name = Value(*n, "name");
        m.meshName = Value(*n, "meshName");
        m.variantNames = Value(*n, "variantNames");
        m.portrait = Value(*n, "orientation") == "PORTRAIT";
        if (m.name.empty() || m.meshName.empty() || Value(*n, "displayName").empty()) continue;  // :588
        int highest = -1;  // :623 FlagMeshIndex
        bool known = false;
        for (const FlagMesh& o : out) {
            if (o.name == m.name) {
                m.index = o.index;
                known = true;
                break;
            }
            highest = std::max(highest, o.index);
        }
        if (!known) m.index = highest + 1;
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<FlagMesh> FlagMeshesOf(const Part& part, const PartModule& module) {
    for (const PartModuleData& d : part.ModuleData)
        if (d.module.get() == &module && d.config) return FlagMeshes(*d.config);
    return {};
}

bool FlagMeshShown(const FlagMesh& mesh, int flagSize, bool portrait, const std::string& variant) {
    return flagSize == mesh.index && InList(mesh.variantNames, variant) && portrait == mesh.portrait;
}

LampPose LampPoseOf(const PartModule& light, const mu::PartModelRig& rig) {
    LampPose p;
    const std::string rotate = Str(light, "movementRotateTransformName"), pitch = Str(light, "movementPitchTransformName");
    p.both = rig.Find(Str(light, "movementTransformName"));  // :688
    if (rotate == pitch) p.both = rig.Find(rotate);
    if (p.both < 0) {
        p.rotate = rig.Find(rotate);
        p.pitch = rig.Find(pitch);
    }
    if (p.both < 0 && p.rotate < 0 && p.pitch < 0) return p;
    // ModuleLight.cs:841, ModuleLight.cs:847: OnStart puts the angles into their limits; the sliders have the same limits
    const float turned = Mathf::Clamp(light.Get<float>("rotationAngle"), light.Get<float>("rotateMin"), light.Get<float>("rotateMax"));
    const float tilted = Mathf::Clamp(light.Get<float>("pitchAngle"), light.Get<float>("pitchMin"), light.Get<float>("pitchMax"));
    p.rotateRotation = AngleRotation(Str(light, "rotateAxisName"), turned);
    p.pitchRotation = AngleRotation(Str(light, "pitchAxisName"), tilted);
    p.bothRotation = UnityNative::Multiply(p.rotateRotation, p.pitchRotation);
    return p;
}

bool PoseLinkedMesh(const Part& part, mu::PartModelRig& rig) {
    const auto* compound = dynamic_cast<const CompoundPart*>(&part);
    if (compound == nullptr || !part.fields.started || !rig.Valid()) return false;
    const PartModule* mesh = const_cast<Part&>(part).FindModuleOfClass("CModuleLinkedMesh");
    if (mesh == nullptr) return false;
    const int anchor = rig.Find(Str(*mesh, "targetAnchorName"));
    if (rig.Find(Str(*mesh, "lineObjName")) < 0 || anchor < 0) return false;  // CompoundParts/CModuleLinkedMesh.cs:107, :112
    // Only a target of the same vessel, looked for by its address: the link can outlive the target (or the joint) by a few calls, and an end that
    // is left at a part of another vessel would push that vessel away
    const Part* target = compound->attachState() == CompoundPart::AttachState::Attached ? compound->target : nullptr;
    const bool linked = target != nullptr && part.vessel != nullptr &&
                        std::find(part.vessel->parts.begin(), part.vessel->parts.end(), target) != part.vessel->parts.end();
    rig.SetActive(anchor, linked);
    if (const int collider = rig.Find(Str(*mesh, "targetColliderName")); collider >= 0) rig.SetActive(collider, linked);
    if (linked) {  // CompoundParts/CModuleLinkedMesh.cs:239 TrackAnchor: part.transform.TransformPoint(rPos), part.transform.rotation * rRot
        rig.SetPartSpacePosition(anchor, compound->compoundFields.targetPosition);
        rig.SetPartSpaceRotation(anchor, compound->compoundFields.targetRotation);
    }
    return true;
}

std::vector<std::string> SwitchedTransforms(Part& part) {
    std::vector<std::string> out;
    const auto add = [&](const std::string& name) {
        if (!name.empty()) out.push_back(name);
    };
    for (size_t i = 0; i < part.Modules().Count(); ++i) {
        const PartModule& m = *part.Modules().GetModule(i);
        if (const auto* v = dynamic_cast<const ModulePartVariants*>(&m)) {
            for (const auto& variant : v->variantList)
                for (const PartGameObjectInfo& g : variant->infoGameObjects) add(g.Name());
        } else if (m.IsA("FlagDecalBackground")) {
            for (const FlagMesh& f : FlagMeshesOf(part, m)) add(f.meshName);
        } else if (m.IsA("ModuleJettison")) {  // a list for the engines with a shroud per variant (ModuleJettison.cs:90)
            for (const std::string& name : dotnet::Split(Str(m, "jettisonName"), ",", false)) add(dotnet::Trim(name));
        } else if (m.IsA("ModuleAnchoredDecoupler")) {
            add(Str(m, "anchorName"));
        } else if (m.IsA("ModuleStructuralNode")) {
            add(Str(m, "rootObject"));
        } else if (m.IsA("ModuleServiceModule")) {
            add(Str(m, "ShellMeshName"));
            add(Str(m, "ExteriorColliderName"));
        } else if (m.IsA("ModuleParachute")) {
            add(Str(m, "canopyName"));
            add(Str(m, "capName"));
        }
    }
    return out;
}

}  // namespace ksp::host
