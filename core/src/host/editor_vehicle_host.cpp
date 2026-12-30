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
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using KSP::Localization::Localizer;

struct EditorHost::State::Vehicle {
    explicit Vehicle(EditorLogic& e) : groups(e) {}
    EditorActionGroups groups;
    const ShipConstruct* ship = nullptr;  // the ship the selection was made in

    std::deque<std::string> groupText, itemText, panelText, variantText, optionText;
    std::vector<kspcore_editor_action_group> groupView;
    std::vector<kspcore_editor_action_item> columnView, selectedView, partView;
    std::vector<uint32_t> selectedIds;
    std::vector<kspcore_editor_variant> variantView;
    std::vector<kspcore_editor_part_option> optionView;
};

namespace {

constexpr int kRunning = 1, kAsks = 2;

// KSPActionGroup.cs / KSPAxisGroup.cs: names and [Description] tags, flag = 1 << index
struct GroupName {
    const char* name;
    const char* tag;
};
constexpr GroupName kActionGroups[] = {
    {"Stage", "#autoLOC_6003001"},    {"Gear", "#autoLOC_6003002"},     {"Light", "#autoLOC_6003003"},    {"RCS", "#autoLOC_6003004"},
    {"SAS", "#autoLOC_6003005"},      {"Brakes", "#autoLOC_6003006"},   {"Abort", "#autoLOC_6003007"},    {"Custom01", "#autoLOC_6003008"},
    {"Custom02", "#autoLOC_6003009"}, {"Custom03", "#autoLOC_6003010"}, {"Custom04", "#autoLOC_6003011"}, {"Custom05", "#autoLOC_6003012"},
    {"Custom06", "#autoLOC_6003013"}, {"Custom07", "#autoLOC_6003014"}, {"Custom08", "#autoLOC_6003015"}, {"Custom09", "#autoLOC_6003016"},
    {"Custom10", "#autoLOC_6003017"}};
constexpr GroupName kAxisGroups[] = {
    {"Pitch", "#autoLOC_6013004"},        {"Yaw", "#autoLOC_6013005"},           {"Roll", "#autoLOC_6013006"},
    {"TranslateX", "#autoLOC_6013007"},   {"TranslateY", "#autoLOC_6013008"},    {"TranslateZ", "#autoLOC_6013009"},
    {"MainThrottle", "#autoLOC_6013010"}, {"WheelSteer", "#autoLOC_6013011"},    {"WheelThrottle", "#autoLOC_6013012"},
    {"Custom01", "#autoLOC_6013013"},     {"Custom02", "#autoLOC_6013014"},      {"Custom03", "#autoLOC_6013015"},
    {"Custom04", "#autoLOC_6013016"}};

// EditorLogic.cs:645: without the stock action groups the panel's tab button is hidden
bool PanelUnlocked() {
    const SpaceCenterFacility f = EditorEnumExtensions::ToFacility(EditorDriver::editorFacility);
    return GameVariables::Instance != nullptr &&
           GameVariables::Instance->UnlockedActionGroupsStock(ScenarioUpgradeableFacilities::GetFacilityLevel(f),
                                                              f == SpaceCenterFacility::VehicleAssemblyBuilding);
}

int ModuleIndexOf(Part& p, const PartModule* m) {
    for (size_t i = 0; m != nullptr && i < p.Modules().Count(); i++)
        if (p.Modules()[i] == m) return static_cast<int>(i);
    return -1;
}

}  // namespace

EditorHost::State::Vehicle& EditorHost::State::Vehicles() {
    if (!vehicle) vehicle = std::make_shared<Vehicle>(editor);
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

namespace {

kspcore_editor_action_item Item(std::deque<std::string>& pool, const EditorActionGroups& groups, const EditorActionGroups::Item& in) {
    const auto keep = [&](std::string text) { return pool.emplace_back(std::move(text)).c_str(); };
    kspcore_editor_action_item o{};
    o.struct_size = sizeof(o);
    o.module_index = -1;
    o.name = o.label = "";
    if (in.part != nullptr) o.part_id = static_cast<uint32_t>(in.part->instanceID);
    switch (in.kind) {
        case EditorActionGroups::Item::Kind::Title:
            o.kind = KSPCORE_ACTION_ITEM_TITLE;
            if (in.part->partInfo != nullptr) o.label = keep(Localizer::Format(in.part->partInfo->title));
            break;
        case EditorActionGroups::Item::Kind::Reset: o.kind = KSPCORE_ACTION_ITEM_RESET; break;
        case EditorActionGroups::Item::Kind::Action: {
            const BaseAction& a = *in.action;
            const int set = groups.Set();
            o.kind = KSPCORE_ACTION_ITEM_ACTION;
            o.module_index = ModuleIndexOf(*in.part, in.module);
            o.name = keep(a.name);
            o.label = keep(Localizer::Format(a.guiName()));
            o.groups = static_cast<int32_t>(set > 0 ? a.overrideGroups[static_cast<size_t>(set - 1)] : a.actionGroup);
            o.default_groups = static_cast<int32_t>(a.defaultActionGroup);
            break;
        }
        case EditorActionGroups::Item::Kind::Axis: {
            const BaseAxisField& f = *in.axis;
            const int set = groups.Set();
            o.kind = KSPCORE_ACTION_ITEM_AXIS;
            o.module_index = ModuleIndexOf(*in.part, in.module);
            o.name = keep(f.name());
            o.label = keep(Localizer::Format(f.guiName));
            o.groups = static_cast<int32_t>(set > 0 ? f.overrideGroups[static_cast<size_t>(set - 1)] : f.axisGroup);
            o.default_groups = static_cast<int32_t>(f.defaultAxisGroup);
            o.inverted = groups.AxisInverted(f) ? 1u : 0u;
            o.incremental = groups.AxisIncremental(f) ? 1u : 0u;
            o.speed = f.incrementalSpeedMultiplier;
            break;
        }
    }
    return o;
}

size_t Hand(std::vector<kspcore_editor_action_item>& view, std::deque<std::string>& pool, const EditorActionGroups& groups,
            const std::vector<EditorActionGroups::Item>& items, const kspcore_editor_action_item** out) {
    view.clear();
    for (const auto& i : items) view.push_back(Item(pool, groups, i));
    if (out != nullptr) *out = view.data();
    return view.size();
}

}  // namespace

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
    EditorActionGroups& g = v.groups;
    const bool on = c.i1 != 0;
    switch (c.kind) {
        case KSPCORE_CMD_EDITOR_ACTION_PART:
            if (c.i0 == 0) return g.ClearSelection();
            return g.Select(part(c.i0), on);
        case KSPCORE_CMD_EDITOR_ACTION_GROUP:
            if (c.i0 < 0 || c.i0 > 1) throw std::invalid_argument("unknown action type");
            return g.SelectGroup(static_cast<EditorActionGroupType>(c.i0), c.i1);
        case KSPCORE_CMD_EDITOR_ACTION_ADD: return g.Add(part(c.i0), c.i1, text);
        case KSPCORE_CMD_EDITOR_ACTION_REMOVE: return g.Remove(part(c.i0), c.i1, text);
        case KSPCORE_CMD_EDITOR_ACTION_RESET: return g.Reset(c.i0 == 0 ? nullptr : &part(c.i0));
        case KSPCORE_CMD_EDITOR_ACTION_SET: return g.SetSet(c.i0);
        case KSPCORE_CMD_EDITOR_ACTION_SET_OVERRIDE: return g.SetOverrideDefault(c.i0, on);
        case KSPCORE_CMD_EDITOR_ACTION_SET_CONTROL: return g.SetControlOverride(c.i0, on);
        case KSPCORE_CMD_EDITOR_ACTION_SET_NAME: return g.SetSetName(c.i0, text);
        case KSPCORE_CMD_EDITOR_ACTION_ADDITIONAL: return g.SetAdditional(c.i0 != 0);
        default: {  // KSPCORE_CMD_EDITOR_AXIS_OPTION
            Part& p = part(c.i0);
            const int option = static_cast<int>(c.d0);
            if (option == KSPCORE_AXIS_OPTION_INVERT) return g.SetAxisInverted(p, c.i1, text, c.d1 != 0.0);
            if (option == KSPCORE_AXIS_OPTION_INCREMENTAL) return g.SetAxisIncremental(p, c.i1, text, c.d1 != 0.0);
            if (option == KSPCORE_AXIS_OPTION_SPEED) return g.SetAxisSpeed(p, c.i1, text, static_cast<int>(c.d1));
            throw std::invalid_argument("unknown axis option");
        }
    }
}

// =================================================================================================================================
// queries
// =================================================================================================================================

size_t EditorHost::ActionGroups(const kspcore_editor_action_group** out) {
    State::Vehicle& v = s_->Vehicles();
    EditorActionGroups& g = v.groups;
    v.groupText.clear();
    v.groupView.clear();
    const auto add = [&](int type, const GroupName* names, const std::vector<bool>& used) {
        for (size_t i = 0; i < used.size(); i++) {
            kspcore_editor_action_group o{};
            o.struct_size = sizeof(o);
            o.type = type;
            o.group = 1 << i;
            o.name = names[i].name;
            o.title = v.groupText.emplace_back(Localizer::Format(names[i].tag)).c_str();
            o.used = used[i] ? 1u : 0u;
            o.selected = static_cast<int>(g.SelectedType()) == type && g.SelectedGroup() == o.group ? 1u : 0u;
            v.groupView.push_back(o);
        }
    };
    add(KSPCORE_ACTION_TYPE_ACTION, kActionGroups, g.ActionGroupFlags());
    add(KSPCORE_ACTION_TYPE_AXIS, kAxisGroups, g.AxisGroupFlags());
    if (out != nullptr) *out = v.groupView.data();
    return v.groupView.size();
}

bool EditorHost::ActionPanel(kspcore_editor_action_panel& out) {
    State::Vehicle& v = s_->Vehicles();
    EditorActionGroups& g = v.groups;
    const ShipConstruct* ship = s_->editor.ship;
    if (ship == nullptr) return false;
    kspcore_editor_action_panel o{};
    o.struct_size = sizeof(o);
    o.unlocked = PanelUnlocked() ? 1u : 0u;
    o.additional = GameSettings::ADDITIONAL_ACTION_GROUPS ? 1u : 0u;
    o.control_offered = g.ControlOverrideOffered() ? 1u : 0u;
    o.type = static_cast<int32_t>(g.SelectedType());
    o.group = g.SelectedGroup();
    o.set = g.Set();
    v.panelText.clear();
    for (size_t i = 0; i < 4; i++) {
        o.override_default[i] = ship->OverrideDefault[i] ? 1u : 0u;
        o.override_control[i] = g.SelectedType() == EditorActionGroupType::Action ? static_cast<int32_t>(ship->OverrideActionControl[i])
                                                                                  : static_cast<int32_t>(ship->OverrideAxisControl[i]);
        const auto& name = ship->OverrideGroupNames[i];
        o.set_names[i] = v.panelText.emplace_back(name ? *name : Localizer::Format("#autoLOC_6013001", {std::to_string(i + 1)})).c_str();
    }
    v.selectedIds.clear();
    for (const Part* p : g.SelectedParts()) v.selectedIds.push_back(static_cast<uint32_t>(p->instanceID));
    o.selected_count = static_cast<uint32_t>(v.selectedIds.size());
    o.selected_ids = v.selectedIds.data();
    out = o;
    return true;
}

size_t EditorHost::GroupActions(int set, const kspcore_editor_action_item** out) {
    State::Vehicle& v = s_->Vehicles();
    v.itemText.clear();
    return Hand(v.columnView, v.itemText, v.groups, v.groups.GroupItems(set), out);
}

size_t EditorHost::PartActions(const kspcore_editor_action_item** out) {
    State::Vehicle& v = s_->Vehicles();
    v.panelText.clear();
    return Hand(v.selectedView, v.panelText, v.groups, v.groups.SelectedItems(), out);
}

size_t EditorHost::ActionsOfPart(uint32_t partId, const kspcore_editor_action_item** out) {
    State::Vehicle& v = s_->Vehicles();
    Part* p = s_->PartById(partId);
    if (p == nullptr) throw std::invalid_argument("no such part: " + std::to_string(partId));
    std::vector<EditorActionGroups::Item> items;
    for (size_t i = 0; i < p->Actions().Count(); i++) items.push_back({EditorActionGroups::Item::Kind::Action, p, nullptr, p->Actions()[i]});
    for (size_t m = 0; m < p->Modules().Count(); m++) {
        PartModule* pm = p->Modules()[m];
        for (size_t i = 0; i < pm->Actions().Count(); i++)
            if (pm->Actions()[i]->active) items.push_back({EditorActionGroups::Item::Kind::Action, p, pm, pm->Actions()[i]});
        for (size_t i = 0; i < pm->Fields().Count(); i++)
            if (auto* f = dynamic_cast<BaseAxisField*>(pm->Fields()[i]); f != nullptr && f->active)
                items.push_back({EditorActionGroups::Item::Kind::Axis, p, pm, nullptr, f});
    }
    v.variantText.clear();
    return Hand(v.partView, v.variantText, v.groups, items, out);
}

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
