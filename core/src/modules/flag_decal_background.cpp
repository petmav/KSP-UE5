// WP-FIX-27: FlagDecalBackground.cs. See ksp/modules/flag_decal_background.hpp.
#include "ksp/modules/flag_decal_background.hpp"

#include <algorithm>

#include "ksp/dotnet/text.hpp"
#include "ksp/editor/editor_types.hpp"
#include "ksp/events/event_data.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/parts/ksp_enums.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/resource_flow_host.hpp"

namespace ksp {

using GE = events::GameEvents;

namespace {
std::string Text(const ConfigNode& n, const char* name) {
    std::string v;
    n.TryGetValue(name, v);
    return v;
}
}  // namespace

std::vector<FlagMesh> FlagDecalBackground::ParseFlagMeshes(const ConfigNode& module) {
    std::vector<FlagMesh> out;
    for (const ConfigNode* n : module.GetNodes("MESH")) {
        FlagMesh m;
        m.name = Text(*n, "name");
        m.displayName = Text(*n, "displayName");
        m.meshName = Text(*n, "meshName");
        m.variantNames = Text(*n, "variantNames");
        m.flagOrientation = Text(*n, "orientation") == "PORTRAIT" ? FlagOrientation::PORTRAIT : FlagOrientation::LANDSCAPE;
        n->TryGetValue("mass", m.mass);
        n->TryGetValue("cost", m.cost);
        n->TryGetValue("indexOffset", m.indexOffset);
        if (m.name.empty() || m.displayName.empty() || m.meshName.empty()) continue;  // :590
        int highest = -1;  // :616 FlagMeshIndex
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

FlagDecalBackground::~FlagDecalBackground() {
    if (subscribed_) GE::onVariantApplied.Remove(this, &FlagDecalBackground::OnVariantApplied);
    if (editorSubscribed_) GE::onEditorPartEvent.Remove(this, &FlagDecalBackground::OnEditorPartEvent);
}

Part* FlagDecalBackground::PartOf() const { return dynamic_cast<Part*>(part); }

void FlagDecalBackground::CopySerializedFrom(const PartModule& from) {
    PartModule::CopySerializedFrom(from);
    if (const auto* m = dynamic_cast<const FlagDecalBackground*>(&from)) flagMeshes = m->flagMeshes;
}

// FlagDecalBackground.cs:57
void FlagDecalBackground::OnAwake() {
    PartModule::OnAwake();
    Set<std::string>("sizeLocked", Localizer::Format("#autoLOC_8003622"));
}

// FlagDecalBackground.cs:563
void FlagDecalBackground::OnLoad(const ConfigNode& node) {
    if (!flagMeshes.empty()) return;
    PartModule::OnLoad(node);
    flagMeshes = ParseFlagMeshes(node);
    if (std::none_of(flagMeshes.begin(), flagMeshes.end(), [](const FlagMesh& f) { return f.flagOrientation == FlagOrientation::PORTRAIT; }))
        Set<bool>("displayingPortrait", false);
}

// FlagDecalBackground.cs:67
void FlagDecalBackground::OnStart(StartState) {
    Part* p = PartOf();
    if (p == nullptr) return;
    const bool editor = ResourceFlowEnvironment::LoadedSceneIsEditor();
    if (!fieldsHooked_) {
        fieldsHooked_ = true;
        for (const char* name : {"flagSize", "displayingPortrait"})
            if (BaseField* f = Fields()[name]) f->OnValueModified.push_back([this](const ModuleValue&) { EnableCurrentFlagMesh(); });
    }
    if (p->variants != nullptr && !subscribed_) {
        GE::onVariantApplied.Add(this, &FlagDecalBackground::OnVariantApplied);
        subscribed_ = true;
    }
    if (editor || ResourceFlowEnvironment::LoadedSceneIsFlight()) EnableCurrentFlagMesh();  // updateFlag (:136)
    hasSurfaceAttachedParts_ = HasSurfaceAttachedParts();
    if (editor && !editorSubscribed_) {
        GE::onEditorPartEvent.Add(this, &FlagDecalBackground::OnEditorPartEvent);
        editorSubscribed_ = true;
    }
    UpdateUIChooseOptions();
}

// FlagDecalBackground.cs:417
void FlagDecalBackground::EnableCurrentFlagMesh() {
    Part* p = PartOf();
    if (p == nullptr) return;
    const int flagSize = Get<int32_t>("flagSize");
    const bool portrait = Get<bool>("displayingPortrait");
    const std::string* variant = p->variants != nullptr ? &p->variants->SelectedVariant()->name : nullptr;
    for (const FlagMesh& m : flagMeshes) {
        if (m.index != flagSize || variant == nullptr) continue;
        const std::vector<std::string> names = dotnet::Split(m.variantNames, ",", false);
        if (std::find(names.begin(), names.end(), *variant) == names.end()) continue;
        // every mesh of the size and variant writes the two, whichever way it faces: the last one of the list stands
        mass = m.mass;
        cost = m.cost;
        if ((m.flagOrientation == FlagOrientation::PORTRAIT) == portrait) flagSizeOffset = m.indexOffset;
    }
    UpdateUIChooseOptions();
}

// FlagDecalBackground.cs:455
void FlagDecalBackground::OnVariantApplied(Part* appliedPart, PartVariant*) {
    Part* p = PartOf();
    if (p == nullptr || p != appliedPart) return;
    EnableCurrentFlagMesh();
    if (flagSizeOffset == FlagNameManager::STRUCTURAL_PART) {
        p->fields.PhysicsSignificance = 0;
        p->fields.dragModel = static_cast<int32_t>(PartDragModel::CUBE);
        if (p->fields.physicalSignificance == static_cast<int32_t>(Part_PhysicalSignificance::NONE)) p->PromoteToPhysicalPart();
    } else {
        p->fields.PhysicsSignificance = 1;
        p->fields.dragModel = static_cast<int32_t>(PartDragModel::NONE);
        if (p->fields.physicalSignificance == static_cast<int32_t>(Part_PhysicalSignificance::FULL)) p->DemoteToPhysicslessPart();
    }
}

std::vector<std::string> FlagDecalBackground::SizeOptions() {
    const FlagNameManager names(flagMeshes);
    std::vector<std::string> out =
        names.DisplayNames(Get<bool>("displayingPortrait") ? FlagOrientation::PORTRAIT : FlagOrientation::LANDSCAPE, flagSizeOffset);
    return out;
}

// FlagDecalBackground.cs:387
bool FlagDecalBackground::IsFlagOrientationCounterPartAvailable() {
    int found = 0;
    FlagOrientation orientation = FlagOrientation::LANDSCAPE;
    const int flagSize = Get<int32_t>("flagSize");
    for (const FlagMesh& m : flagMeshes) {
        if (m.index + m.indexOffset != flagSize) continue;  // as the C#: panels (offset 1000) never count
        if (found == 0) {
            orientation = m.flagOrientation;
            ++found;
        } else if (orientation != m.flagOrientation) {
            return true;
        }
    }
    return false;
}

// FlagDecalBackground.cs:348
void FlagDecalBackground::UpdateUIChooseOptions() {
    const auto active = [this](const char* name, bool on) {
        if (BaseField* f = Fields()[name]) f->guiActiveEditor = on;
    };
    const bool locked = hasSurfaceAttachedParts_;
    active("flagSize", !locked);
    active("flagSizeLabel", locked);
    active("sizeLocked", locked);
    if (!locked) {
        active("displayingPortrait", IsFlagOrientationCounterPartAvailable());
        active("displayingPortraitLabel", false);
        return;
    }
    const bool portrait = Get<bool>("displayingPortrait");
    Set<std::string>("displayingPortraitLabel", Localizer::Format(portrait ? "#autoLOC_6006060" : "#autoLOC_6006061"));
    const std::vector<std::string> names = SizeOptions();
    const int flagSize = Get<int32_t>("flagSize");
    if (flagSize >= 0 && flagSize < static_cast<int>(names.size())) Set<std::string>("flagSizeLabel", names[static_cast<size_t>(flagSize)]);
    active("displayingPortrait", false);
    active("displayingPortraitLabel", IsFlagOrientationCounterPartAvailable());
}

// FlagDecalBackground.cs:507
bool FlagDecalBackground::HasSurfaceAttachedParts() {
    Part* p = PartOf();
    if (p == nullptr) return false;
    for (Part* c : p->children)
        if (c != nullptr && c->fields.attachMode == static_cast<int32_t>(AttachModes::SRF_ATTACH)) return true;
    return false;
}

// FlagDecalBackground.cs:527
void FlagDecalBackground::OnEditorPartEvent(ConstructionEventType evt, Part*) {
    if (evt != ConstructionEventType::PartAttached && evt != ConstructionEventType::PartDetached) return;
    hasSurfaceAttachedParts_ = HasSurfaceAttachedParts();
    UpdateUIChooseOptions();
}

}  // namespace ksp
