// See action_panel.hpp.
#include "action_panel.hpp"

#include <stdexcept>

#include "ksp/input/game_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/base_event.hpp"
#include "ksp/modules/base_field.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "kspcore/kspcore_frame.h"

namespace ksp::host {

using KSP::Localization::Localizer;

namespace {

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

int ModuleIndexOf(Part& p, const PartModule* m) {
    for (size_t i = 0; m != nullptr && i < p.Modules().Count(); i++)
        if (p.Modules()[i] == m) return static_cast<int>(i);
    return -1;
}

}  // namespace

Part& ActionPanelView::Require(int id) {
    Part* p = partById(static_cast<uint32_t>(id));
    if (p == nullptr) throw std::invalid_argument("no such part: " + std::to_string(id));
    return *p;
}

kspcore_editor_action_item ActionPanelView::Item(std::deque<std::string>& pool, const EditorActionGroups::Item& in) {
    const auto keep = [&](std::string text) { return pool.emplace_back(std::move(text)).c_str(); };
    kspcore_editor_action_item o{};
    o.struct_size = sizeof(o);
    o.module_index = -1;
    o.name = o.label = "";
    if (in.part != nullptr) o.part_id = partId(*in.part);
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

size_t ActionPanelView::Hand(std::vector<kspcore_editor_action_item>& view, std::deque<std::string>& pool,
                             const std::vector<EditorActionGroups::Item>& items, const kspcore_editor_action_item** out) {
    view.clear();
    for (const auto& i : items) view.push_back(Item(pool, i));
    if (out != nullptr) *out = view.data();
    return view.size();
}

void ActionPanelView::Command(const kspcore_command& c) {
    const std::string text = c.text != nullptr ? c.text : "";
    EditorActionGroups& g = groups;
    const bool on = c.i1 != 0;
    switch (c.kind) {
        case KSPCORE_CMD_EDITOR_ACTION_PART:
            if (c.i0 == 0) return g.ClearSelection();
            return g.Select(Require(c.i0), on);
        case KSPCORE_CMD_EDITOR_ACTION_GROUP:
            if (c.i0 < 0 || c.i0 > 1) throw std::invalid_argument("unknown action type");
            return g.SelectGroup(static_cast<EditorActionGroupType>(c.i0), c.i1);
        case KSPCORE_CMD_EDITOR_ACTION_ADD: return g.Add(Require(c.i0), c.i1, text);
        case KSPCORE_CMD_EDITOR_ACTION_REMOVE: return g.Remove(Require(c.i0), c.i1, text);
        case KSPCORE_CMD_EDITOR_ACTION_RESET: return g.Reset(c.i0 == 0 ? nullptr : &Require(c.i0));
        case KSPCORE_CMD_EDITOR_ACTION_SET: return g.SetSet(c.i0);
        case KSPCORE_CMD_EDITOR_ACTION_SET_OVERRIDE: return g.SetOverrideDefault(c.i0, on);
        case KSPCORE_CMD_EDITOR_ACTION_SET_CONTROL: return g.SetControlOverride(c.i0, on);
        case KSPCORE_CMD_EDITOR_ACTION_SET_NAME: return g.SetSetName(c.i0, text);
        case KSPCORE_CMD_EDITOR_ACTION_ADDITIONAL: return g.SetAdditional(c.i0 != 0);
        default: {  // KSPCORE_CMD_EDITOR_AXIS_OPTION
            Part& p = Require(c.i0);
            const int option = static_cast<int>(c.d0);
            if (option == KSPCORE_AXIS_OPTION_INVERT) return g.SetAxisInverted(p, c.i1, text, c.d1 != 0.0);
            if (option == KSPCORE_AXIS_OPTION_INCREMENTAL) return g.SetAxisIncremental(p, c.i1, text, c.d1 != 0.0);
            if (option == KSPCORE_AXIS_OPTION_SPEED) return g.SetAxisSpeed(p, c.i1, text, static_cast<int>(c.d1));
            throw std::invalid_argument("unknown axis option");
        }
    }
}

size_t ActionPanelView::Groups(const kspcore_editor_action_group** out) {
    EditorActionGroups& g = groups;
    groupText_.clear();
    groupView_.clear();
    const auto add = [&](int type, const GroupName* names, const std::vector<bool>& used) {
        for (size_t i = 0; i < used.size(); i++) {
            kspcore_editor_action_group o{};
            o.struct_size = sizeof(o);
            o.type = type;
            o.group = 1 << i;
            o.name = names[i].name;
            o.title = groupText_.emplace_back(Localizer::Format(names[i].tag)).c_str();
            o.used = used[i] ? 1u : 0u;
            o.selected = static_cast<int>(g.SelectedType()) == type && g.SelectedGroup() == o.group ? 1u : 0u;
            groupView_.push_back(o);
        }
    };
    add(KSPCORE_ACTION_TYPE_ACTION, kActionGroups, g.ActionGroupFlags());
    add(KSPCORE_ACTION_TYPE_AXIS, kAxisGroups, g.AxisGroupFlags());
    if (out != nullptr) *out = groupView_.data();
    return groupView_.size();
}

bool ActionPanelView::Panel(kspcore_editor_action_panel& out) {
    EditorActionGroups& g = groups;
    if (!present()) return false;
    kspcore_editor_action_panel o{};
    o.struct_size = sizeof(o);
    o.unlocked = unlocked() ? 1u : 0u;
    o.additional = GameSettings::ADDITIONAL_ACTION_GROUPS ? 1u : 0u;
    o.control_offered = g.ControlOverrideOffered() ? 1u : 0u;
    o.type = static_cast<int32_t>(g.SelectedType());
    o.group = g.SelectedGroup();
    o.set = g.Set();
    panelText_.clear();
    for (size_t i = 0; i < 4; i++) {
        o.override_default[i] = g.OverrideDefaultOf(i) ? 1u : 0u;
        o.override_control[i] = g.SelectedType() == EditorActionGroupType::Action ? g.ActionControlOf(i)
                                                                                  : g.AxisControlOf(i);
        const std::optional<std::string> name = g.SetNameOf(i);
        o.set_names[i] = panelText_.emplace_back(name ? *name : Localizer::Format("#autoLOC_6013001", {std::to_string(i + 1)})).c_str();
    }
    selectedIds_.clear();
    for (const Part* p : g.SelectedParts()) selectedIds_.push_back(partId(*p));
    o.selected_count = static_cast<uint32_t>(selectedIds_.size());
    o.selected_ids = selectedIds_.data();
    out = o;
    return true;
}

size_t ActionPanelView::GroupActions(int set, const kspcore_editor_action_item** out) {
    itemText_.clear();
    return Hand(columnView_, itemText_, groups.GroupItems(set), out);
}

size_t ActionPanelView::SelectedActions(const kspcore_editor_action_item** out) {
    selectedText_.clear();
    return Hand(selectedView_, selectedText_, groups.SelectedItems(), out);
}

size_t ActionPanelView::ActionsOfPart(uint32_t id, const kspcore_editor_action_item** out) {
    Part* p = &Require(static_cast<int>(id));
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
    partText_.clear();
    return Hand(partView_, partText_, items, out);
}

}  // namespace ksp::host
