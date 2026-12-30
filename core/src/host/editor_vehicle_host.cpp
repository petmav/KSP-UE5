// WP-40d: the editor's action group panel, the part window's resources / variant / switches and subassemblies for the shell
// (include/kspcore/kspcore_editor.h). C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "editor_host_state.hpp"

#include <filesystem>
#include <stdexcept>

#include "host_internal.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/editor/editor_action_groups.hpp"
#include "ksp/host/part_window.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/save/upgrade_pipeline.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/ship/ship_template.hpp"
#include "action_panel.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using KSP::Localization::Localizer;

struct EditorHost::State::Vehicle {
    explicit Vehicle(EditorLogic& e) : groups(e), view(groups) {}
    EditorActionGroups groups;
    ActionPanelView view;
    const ShipConstruct* ship = nullptr;  // the ship the selection was made in

    std::deque<std::string> groupText, variantText, optionText;
    std::vector<kspcore_editor_variant> variantView;
    std::vector<kspcore_editor_part_option> optionView;
};

namespace {

constexpr int kRunning = 1, kAsks = 2;

// EditorLogic.cs:645: without the stock action groups the panel's tab button is hidden
bool PanelUnlocked() {
    const SpaceCenterFacility f = EditorEnumExtensions::ToFacility(EditorDriver::editorFacility);
    return GameVariables::Instance != nullptr &&
           GameVariables::Instance->UnlockedActionGroupsStock(ScenarioUpgradeableFacilities::GetFacilityLevel(f),
                                                              f == SpaceCenterFacility::VehicleAssemblyBuilding);
}

}  // namespace

EditorHost::State::Vehicle& EditorHost::State::Vehicles() {
    if (!vehicle) {
        vehicle = std::make_shared<Vehicle>(editor);
        ActionPanelView& view = vehicle->view;
        view.partById = [this](uint32_t id) { return PartById(id); };
        view.partId = [](const Part& p) { return static_cast<uint32_t>(p.instanceID); };
        view.unlocked = [] { return PanelUnlocked(); };
        view.present = [this] { return editor.ship != nullptr; };
    }
    if (vehicle->ship != editor.ship || editor.editorScreen != EditorScreen::Actions) {  // :ActivateInterface / DeactivateInterface
        vehicle->groups.ClearSelection();
        vehicle->ship = editor.ship;
    }
    return *vehicle;
}

Part* EditorHost::State::PartById(uint32_t id) {
    for (Part* p : alive)
        if (p != nullptr && static_cast<uint32_t>(p->instanceID) == id && !editor.IsDestroyed(p)) return p;
    return nullptr;
}


// =================================================================================================================================
// commands
// =================================================================================================================================

void EditorHost::VehicleCommand(const kspcore_command& c) {
    State& s = *s_;
    EditorLogic& e = s.editor;
    const std::string text = c.text != nullptr ? c.text : "";
    const bool window = c.kind == KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT || c.kind == KSPCORE_CMD_EDITOR_VARIANT ||
                        c.kind == KSPCORE_CMD_EDITOR_PART_OPTION;
    if (!window && (c.kind < KSPCORE_CMD_EDITOR_ACTION_PART || c.kind > KSPCORE_CMD_EDITOR_AXIS_OPTION))
        throw std::invalid_argument("unknown editor command " + std::to_string(c.kind));
    const auto part = [&](int id) -> Part& {
        Part* p = s.PartById(static_cast<uint32_t>(id));
        if (p == nullptr) throw std::invalid_argument("no such part: " + std::to_string(id));
        return *p;
    };
    if (window) {
        Part& p = part(c.i0);
        if (c.kind == KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT) SetPartResourceAmount(p, text, c.d0, c.i1 != 0);
        else if (c.kind == KSPCORE_CMD_EDITOR_VARIANT) SetPartVariant(p, c.i1);
        else SetPartOption(p, c.i1, text, static_cast<int>(c.d0));
        return;
    }
    State::Vehicle& v = s.Vehicles();
    if (e.editorScreen != EditorScreen::Actions) throw std::runtime_error("the action group panel is not open");
    v.view.Command(c);
}

// =================================================================================================================================
// queries
// =================================================================================================================================

int EditorHost::SelectedActionGroup() const {
    if (!s_->vehicle || s_->vehicle->groups.SelectedType() != EditorActionGroupType::Action) return 0;
    return s_->vehicle->groups.SelectedGroup();
}

size_t EditorHost::ActionGroups(const kspcore_editor_action_group** out) { return s_->Vehicles().view.Groups(out); }
bool EditorHost::ActionPanel(kspcore_editor_action_panel& out) { return s_->Vehicles().view.Panel(out); }
size_t EditorHost::GroupActions(int set, const kspcore_editor_action_item** out) { return s_->Vehicles().view.GroupActions(set, out); }
size_t EditorHost::PartActions(const kspcore_editor_action_item** out) { return s_->Vehicles().view.SelectedActions(out); }
size_t EditorHost::ActionsOfPart(uint32_t partId, const kspcore_editor_action_item** out) { return s_->Vehicles().view.ActionsOfPart(partId, out); }

size_t EditorHost::PartVariants(uint32_t partId, const kspcore_editor_variant** out) {
    State::Vehicle& v = s_->Vehicles();
    Part* p = s_->PartById(partId);
    if (p == nullptr) throw std::invalid_argument("no such part: " + std::to_string(partId));
    v.optionText.clear();
    v.variantView.clear();
    const auto keep = [&](std::string t) { return v.optionText.emplace_back(std::move(t)).c_str(); };
    for (size_t m = 0; m < p->Modules().Count(); m++) {
        auto* pv = dynamic_cast<ModulePartVariants*>(p->Modules()[m]);
        if (pv == nullptr || !pv->isEnabled) continue;
        const int selected = pv->Get<int32_t>("variantIndex");
        for (size_t i = 0; i < pv->variantList.size(); i++) {
            const PartVariant& pvr = *pv->variantList[i];
            kspcore_editor_variant o{};
            o.struct_size = sizeof(o);
            o.index = static_cast<int32_t>(i);
            o.name = keep(pvr.name);
            o.title = keep(Localizer::Format(pvr.displayName));
            o.primary_color = keep(pvr.primaryColor.value_or(""));
            o.secondary_color = keep(pvr.secondaryColor.value_or(""));
            o.mass = pvr.mass;
            o.cost = pvr.cost;
            o.selected = o.index == selected ? 1u : 0u;
            v.variantView.push_back(o);
        }
        break;
    }
    if (out != nullptr) *out = v.variantView.data();
    return v.variantView.size();
}

size_t EditorHost::PartOptions(uint32_t partId, const kspcore_editor_part_option** out) {
    State::Vehicle& v = s_->Vehicles();
    Part* p = s_->PartById(partId);
    if (p == nullptr) throw std::invalid_argument("no such part: " + std::to_string(partId));
    v.groupText.clear();
    v.optionView.clear();
    const auto keep = [&](std::string t) { return v.groupText.emplace_back(std::move(t)).c_str(); };
    for (const PartOptionRow& row : ListPartOptions(*p)) {
        kspcore_editor_part_option o{};
        o.struct_size = sizeof(o);
        o.module_index = row.moduleIndex;
        o.name = keep(row.name);
        o.label = keep(Localizer::Format(row.guiName));
        o.index = row.index;
        o.count = static_cast<uint32_t>(row.options.size());
        std::string joined;
        for (const std::string& n : row.options) joined += (joined.empty() ? "" : "\n") + n;
        o.options = keep(std::move(joined));
        v.optionView.push_back(o);
    }
    if (out != nullptr) *out = v.optionView.data();
    return v.optionView.size();
}

// =================================================================================================================================
// subassemblies
// =================================================================================================================================

namespace {
// SubassemblyDropZone.cs SaveSubassembly: the characters a subassembly's name and description lose
std::string Sanitise(std::string text) {
    for (char& c : text) {
        if (c == '{') c = '(';
        else if (c == '}') c = ')';
        else if (c == '?') c = '.';
        else if (c == '/' || c == '\\' || c == '*' || c == '<' || c == '>' || c == ':' || c == '\n' || c == '\r') c = ' ';
    }
    return text;
}
}  // namespace

// SubassemblyDropZone.cs OnSave / SaveSubassembly
int EditorHost::SubassemblySave(const std::string& name, const std::string& description, bool overwrite) {
    State& s = *s_;
    EditorLogic& e = s.editor;
    Part* root = e.SelectedPart();
    if (root == nullptr) throw std::runtime_error("no part is selected");
    if (!root->isAttachable()) throw std::runtime_error("the selected part is not attachable");
    if (e.RootPart() == nullptr) throw std::runtime_error("there is no root part");
    const std::string clean = Sanitise(name);
    if (clean.empty()) throw std::invalid_argument("a subassembly needs a name");
    if (!overwrite && ShipConstruction::SubassemblyExists(clean)) return kAsks;
    std::vector<std::pair<Part*, ShipConstruct*>> owners;  // the port keeps the construct only for the write: give the parts their ship back
    std::vector<Part*> branch{root};
    for (size_t i = 0; i < branch.size(); i++) {
        owners.emplace_back(branch[i], branch[i]->ship);
        branch.insert(branch.end(), branch[i]->children.begin(), branch[i]->children.end());
    }
    bool saved = false;
    {
        ShipConstruct construct(clean, Sanitise(description), root);
        const int inverseStage = e.RootPart()->fields.inverseStage;
        for (Part* p : construct.liveParts) p->fields.inverseStage -= inverseStage;  // sic: the held parts keep the shifted stages
        saved = !ShipConstruction::SaveSubassembly(construct, clean).empty();
    }
    for (auto& [p, ship] : owners) p->ship = ship;
    if (!saved) throw std::runtime_error("the subassembly was not saved (see the log)");
    return kRunning;
}

// EditorSubassemblyItem.cs MouseInput_Spawn (line 41) -> EditorLogic.cs:2855 OnPartListIconTap(ShipTemplate)
int EditorHost::SubassemblyLoad(const std::string& path) {
    State& s = *s_;
    EditorLogic& e = s.editor;
    if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_ICON_PICK)) throw std::runtime_error("picking from the part list is locked");
    if (Part* held = e.SelectedPart()) {
        if (!held->isAttachable()) throw std::runtime_error("the selected part is not attachable");
        return kAsks;
    }
    std::error_code ec;
    if (!fs::exists(fs::path(path), ec)) throw std::invalid_argument("no such subassembly: " + path);
    const auto tmpl = ShipConstruction::LoadTemplate(path);
    if (!tmpl || !tmpl->config) throw std::runtime_error("cannot read the subassembly: " + path);
    ConfigNode::NodePtr upgraded;
    KSPUpgradePipeline::Process(tmpl->config, fs::path(path).stem().string(), SaveUpgradePipeline::LoadContext::Craft,
                                [&](const ConfigNode::NodePtr& n) { upgraded = n; }, [](KSPUpgradePipeline::UpgradeFailOption, const ConfigNode::NodePtr&) {});
    if (!upgraded) throw std::runtime_error("the subassembly failed the upgrade pipeline: " + path);
    if (e.fsm.CurrentState() == &e.st_place) e.OnPartListBackgroundTap();
    else e.SpawnTemplate(*upgraded);
    return kRunning;
}

}  // namespace ksp::host
