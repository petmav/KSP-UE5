// WP-40d: EditorActionGroups.cs without its widgets (see the header). Line numbers are those of KSP/UI/Screens/EditorActionGroups.cs
// unless another file is named.
#include "ksp/editor/editor_action_groups.hpp"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

#include "ksp/career/upgradeables.hpp"
#include "ksp/editor/editor_geometry.hpp"
#include "ksp/editor/editor_logic.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/ship_construct.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {

namespace {

constexpr int64_t kMainThrottle = 0x40;      // KSPAxisGroup.MainThrottle
constexpr int64_t kControlActions = 0x19;    // Stage | RCS | SAS (:562)
constexpr int64_t kCustomAxes = 512;         // KSPAxisGroup.Custom01 (:562)

Part* PartOf(const BaseAction& a) {
    if (a.listParent->part != nullptr) return a.listParent->part;
    return dynamic_cast<Part*>(a.listParent->module->part);
}
int ModuleIndex(Part& p, const PartModule* m) {
    for (size_t i = 0; i < p.Modules().Count(); i++)
        if (p.Modules()[i] == m) return static_cast<int>(i);
    return -1;
}
BaseAxisField* FieldOf(Part& p, int moduleIndex, std::string_view name) {
    if (moduleIndex < 0 || moduleIndex >= static_cast<int>(p.Modules().Count())) return nullptr;
    return dynamic_cast<BaseAxisField*>(p.Modules()[static_cast<size_t>(moduleIndex)]->Fields()[name]);
}

}  // namespace

// EditorActionGroups.cs:110-148: every property reads the editor's ship, or in flight the active vessel
struct ActionGroupsCraft {
    virtual ~ActionGroupsCraft() = default;
    virtual std::vector<Part*>* Parts() = 0;  // null: nothing to edit
    virtual std::vector<bool>& OverrideDefault() = 0;
    virtual std::vector<KSPActionGroup>& OverrideActionControl() = 0;
    virtual std::vector<KSPAxisGroup>& OverrideAxisControl() = 0;
    virtual std::vector<std::optional<std::string>>& OverrideGroupNames() = 0;
    virtual void SetBackup() {}
    virtual SpaceCenterFacility Facility() = 0;  // whose level limits the action groups
    bool Contains(const Part* p) {
        std::vector<Part*>* parts = Parts();
        return parts != nullptr && std::find(parts->begin(), parts->end(), p) != parts->end();
    }
};

namespace {

struct EditorCraft final : ActionGroupsCraft {
    EditorLogic& editor;
    explicit EditorCraft(EditorLogic& e) : editor(e) {}
    std::vector<Part*>* Parts() override { return editor.ship != nullptr ? &editor.ship->liveParts : nullptr; }
    std::vector<bool>& OverrideDefault() override { return editor.ship->OverrideDefault; }
    std::vector<KSPActionGroup>& OverrideActionControl() override { return editor.ship->OverrideActionControl; }
    std::vector<KSPAxisGroup>& OverrideAxisControl() override { return editor.ship->OverrideAxisControl; }
    std::vector<std::optional<std::string>>& OverrideGroupNames() override { return editor.ship->OverrideGroupNames; }
    void SetBackup() override { editor.SetBackup(); }
    SpaceCenterFacility Facility() override { return EditorEnumExtensions::ToFacility(EditorDriver::editorFacility); }
};

struct VesselCraft final : ActionGroupsCraft {
    std::function<Vessel*()> vessel;
    explicit VesselCraft(std::function<Vessel*()> v) : vessel(std::move(v)) {}
    Vessel& V() {
        Vessel* v = vessel();
        if (v == nullptr) throw std::runtime_error("there is no vessel");
        v->OverrideDefault.resize(EditorActionGroups::NumSets);
        v->OverrideActionControl.resize(EditorActionGroups::NumSets);
        v->OverrideAxisControl.resize(EditorActionGroups::NumSets);
        v->OverrideGroupNames.resize(EditorActionGroups::NumSets);
        return *v;
    }
    std::vector<Part*>* Parts() override {
        Vessel* v = vessel();
        return v != nullptr ? &v->parts : nullptr;
    }
    std::vector<bool>& OverrideDefault() override { return V().OverrideDefault; }
    std::vector<KSPActionGroup>& OverrideActionControl() override { return V().OverrideActionControl; }
    std::vector<KSPAxisGroup>& OverrideAxisControl() override { return V().OverrideAxisControl; }
    std::vector<std::optional<std::string>>& OverrideGroupNames() override { return V().OverrideGroupNames; }
    SpaceCenterFacility Facility() override {  // :600-611
        Vessel* v = vessel();
        return v != nullptr && ScenarioUpgradeableFacilities::IsRunway(v->launchedFrom) ? SpaceCenterFacility::SpaceplaneHangar
                                                                                       : SpaceCenterFacility::VehicleAssemblyBuilding;
    }
};

}  // namespace

EditorActionGroups::EditorActionGroups(EditorLogic& editor) : craft_(std::make_unique<EditorCraft>(editor)) {}
EditorActionGroups::EditorActionGroups(std::function<Vessel*()> vessel) : craft_(std::make_unique<VesselCraft>(std::move(vessel))) {}
EditorActionGroups::~EditorActionGroups() = default;

bool EditorActionGroups::Mapped(const Part& p) const { return p.partInfo == nullptr || p.partInfo->mapActionsToSymmetryParts; }

Part& EditorActionGroups::InShip(Part& p) const {
    if (!craft_->Contains(&p)) throw std::invalid_argument("the part is not in the ship");
    return p;
}

std::vector<Part*> EditorActionGroups::SelectedParts() const {
    std::vector<Part*> list;
    for (Part* p : selected_)
        if (craft_->Contains(p)) list.push_back(p);
    return list;
}

bool EditorActionGroups::SelectionContains(const Part* p) const {
    const std::vector<Part*> sel = SelectedParts();
    for (size_t i = sel.size(); i-- > 0;) {
        if (sel[i] == p) return true;
        if (!Mapped(*sel[i])) continue;
        const std::vector<Part*>& sym = sel[i]->symmetryCounterparts;
        if (std::find(sym.begin(), sym.end(), p) != sym.end()) return true;
    }
    return false;
}

// EditorActionPartSelector.cs:94 Select (a click without GameSettings.MODIFIER_KEY drops the old selection; a kerbal cannot be selected)
void EditorActionGroups::Select(Part& p, bool keepSelection) {
    InShip(p);
    if (!keepSelection) ClearSelection();
    if (p.isKerbalEVA()) return;
    if (!SelectionContains(&p)) selected_.push_back(&p);
}

std::vector<bool> EditorActionGroups::ActionGroupFlags() const {
    const SpaceCenterFacility f = craft_->Facility();
    const int length = BaseAction::GetActionGroupsLength(ScenarioUpgradeableFacilities::GetFacilityLevel(f), f == SpaceCenterFacility::VehicleAssemblyBuilding);
    const std::vector<Part*> sel = SelectedParts();
    // EditorActionGroups.cs CreateGroups_Action, sic: with a selection the list has every group, whatever the building allows
    if (!sel.empty()) return BaseAction::CreateGroupList(sel, set_);
    return std::vector<bool>(static_cast<size_t>(length), false);
}

std::vector<bool> EditorActionGroups::AxisGroupFlags() const {
    const std::vector<Part*> sel = SelectedParts();
    if (!sel.empty()) return BaseAxisField::CreateGroupList(sel, set_);
    return std::vector<bool>(static_cast<size_t>(BaseAxisField::AxisGroupsLength()), false);
}

void EditorActionGroups::SelectGroup(EditorActionGroupType type, int group) {
    const size_t count = type == EditorActionGroupType::Action ? ActionGroupFlags().size() : AxisGroupFlags().size();
    bool listed = false;
    for (size_t i = 0; i < count; i++) listed = listed || group == (1 << i);
    if (!listed) throw std::invalid_argument("the list has no such group");
    type_ = type;
    group_ = group;
}

bool EditorActionGroups::OverrideDefaultNow() const {  // :150
    return set_ > 0 && craft_->OverrideDefault()[static_cast<size_t>(set_ - 1)];
}

std::vector<EditorActionGroups::Item> EditorActionGroups::GroupItems(int set) const {
    std::vector<Item> out;
    if (craft_->Parts() == nullptr) return out;
    if (!GameSettings::ADDITIONAL_ACTION_GROUPS) set = 0;  // :496-501
    if (set < 0 || set > NumSets) throw std::invalid_argument("no such action set");
    std::unordered_set<const Part*> skip;
    Part* part = nullptr;
    if (type_ == EditorActionGroupType::Action) {
        for (BaseAction* a : BaseAction::CreateActionList(*craft_->Parts(), group_, set, true, true)) {
            Part* p = PartOf(*a);
            if (p != part) {
                if (skip.count(p) != 0) continue;
                part = p;
                if (Mapped(*p))
                    for (Part* s : p->symmetryCounterparts) skip.insert(s);
                out.push_back({Item::Kind::Title, p});
            }
            out.push_back({Item::Kind::Action, p, a->listParent->module, a});
        }
        return out;
    }
    for (BaseAxisField* f : BaseAxisField::CreateAxisList(*craft_->Parts(), group_, set, true, true)) {
        PartModule* m = dynamic_cast<PartModule*>(f->host());
        Part* p = dynamic_cast<Part*>(m->part);
        if (p != part) {
            part = p;
            if (Mapped(*p))
                for (Part* s : p->symmetryCounterparts)
                    if (skip.count(p) == 0) skip.insert(s);
            if (skip.count(p) == 0) out.push_back({Item::Kind::Title, p});
        }
        if (skip.count(p) == 0) out.push_back({Item::Kind::Axis, p, m, nullptr, f});
    }
    return out;
}

std::vector<EditorActionGroups::Item> EditorActionGroups::SelectedItems() const {
    std::vector<Item> out;
    const std::vector<Part*> sel = SelectedParts();
    if (sel.empty()) return out;
    const bool actions = type_ == EditorActionGroupType::Action;
    std::unordered_set<const Part*> done;
    Part* part = nullptr;
    int resets = 0;
    const auto changed = [actions](Part& p) { return actions ? BaseAction::ContainsNonDefaultActions(p) : BaseAxisField::ContainsNonDefaultAxes(p); };
    const auto endPart = [&] {
        if (part != nullptr && changed(*part)) out.push_back({Item::Kind::Reset, part}), resets++;
    };
    const auto row = [&](Part* p, Item item) {
        if (p != part) {
            if (done.count(p) != 0) return;
            endPart();
            part = p;
            done.insert(p);
            if (Mapped(*p))
                for (Part* s : p->symmetryCounterparts) done.insert(s);
            out.push_back({Item::Kind::Title, p});
        }
        out.push_back(item);
    };
    if (actions) {
        for (BaseAction* a : BaseAction::CreateActionList(sel, group_, set_, OverrideDefaultNow(), false)) {
            if (a->noLongerAssignable) continue;
            row(PartOf(*a), {Item::Kind::Action, PartOf(*a), a->listParent->module, a});
        }
    } else {
        for (BaseAxisField* f : BaseAxisField::CreateAxisList(sel, group_, set_, OverrideDefaultNow(), false)) {
            PartModule* m = dynamic_cast<PartModule*>(f->host());
            Part* p = dynamic_cast<Part*>(m->part);
            row(p, {Item::Kind::Axis, p, m, nullptr, f});
        }
    }
    endPart();
    for (Part* p : sel) {  // :1068 the selected parts that had no row
        if (done.count(p) != 0) continue;
        out.push_back({Item::Kind::Title, p});
        if (changed(*p)) out.push_back({Item::Kind::Reset, p}), resets++;
    }
    if (resets > 1) out.push_back({Item::Kind::Reset, nullptr});
    return out;
}

BaseActionList& EditorActionGroups::ActionsOf(Part& p, int moduleIndex) const {
    if (moduleIndex < 0) return p.Actions();
    if (moduleIndex >= static_cast<int>(p.Modules().Count())) throw std::invalid_argument("no such module");
    return p.Modules()[static_cast<size_t>(moduleIndex)]->Actions();
}

BaseAxisField& EditorActionGroups::AxisOf(Part& p, int moduleIndex, std::string_view name) const {
    BaseAxisField* f = FieldOf(p, moduleIndex, name);
    if (f == nullptr) throw std::invalid_argument("the module has no such axis: " + std::string(name));
    return *f;
}

void EditorActionGroups::ChangeAction(BaseAction& a, bool add) const {  // :1234 / :1346
    int64_t& mask = set_ > 0 ? a.overrideGroups[static_cast<size_t>(set_ - 1)] : a.actionGroup;
    mask = add ? mask | group_ : mask & ~static_cast<int64_t>(group_);
}

void EditorActionGroups::ChangeAxis(BaseAxisField& f, bool add) const {  // :1282 / :1394
    int64_t& mask = set_ > 0 ? f.overrideGroups[static_cast<size_t>(set_ - 1)] : f.axisGroup;
    mask = add ? mask | group_ : mask & ~static_cast<int64_t>(group_);
}

// EditorActionGroups.cs AddToGroup / RemoveFromGroup (lines 1246, 1358; axes 1294, 1406): the item's own, then its symmetry counterparts'
void EditorActionGroups::Change(Part& p, int moduleIndex, std::string_view name, bool add) {
    InShip(p);
    if (add && !SelectionContains(&p)) throw std::invalid_argument("the part is not selected");
    if (type_ == EditorActionGroupType::Action) {
        BaseAction* a = ActionsOf(p, moduleIndex)[name];
        if (a == nullptr) throw std::invalid_argument("the part has no such action: " + std::string(name));
        if (add && (!a->active || a->noLongerAssignable || (a->advancedTweakable && !GameSettings::ADVANCED_TWEAKABLES)))
            throw std::invalid_argument("the panel does not offer this action: " + std::string(name));
        ChangeAction(*a, add);
        if (Mapped(p))
            for (Part* s : p.symmetryCounterparts)
                if (BaseAction* b = ActionsOf(*s, moduleIndex)[name]) ChangeAction(*b, add);
    } else {
        BaseAxisField& f = AxisOf(p, moduleIndex, name);
        ChangeAxis(f, add);
        if (Mapped(p))
            for (Part* s : p.symmetryCounterparts)
                if (BaseAxisField* g = FieldOf(*s, moduleIndex, name)) ChangeAxis(*g, add);
    }
    craft_->SetBackup();  // :1340 / :1452
}

void EditorActionGroups::Add(Part& p, int moduleIndex, std::string_view name) { Change(p, moduleIndex, name, true); }
void EditorActionGroups::Remove(Part& p, int moduleIndex, std::string_view name) { Change(p, moduleIndex, name, false); }

// EditorActionGroups.cs ResetPart (line 401)
void EditorActionGroups::ResetOne(Part& p, bool resetSym) const {
    if (type_ == EditorActionGroupType::Action) {
        for (size_t i = p.Actions().Count(); i-- > 0;) p.Actions()[i]->actionGroup = p.Actions()[i]->defaultActionGroup;  // sic: not the sets
        for (size_t i = p.Modules().Count(); i-- > 0;) {
            PartModule* m = p.Modules()[i];
            if (!m->isEnabled) continue;
            for (size_t k = m->Actions().Count(); k-- > 0;) {
                BaseAction* a = m->Actions()[k];
                a->actionGroup = a->defaultActionGroup;
                std::fill(a->overrideGroups.begin(), a->overrideGroups.end(), 0);
            }
        }
    } else {
        for (size_t i = p.Modules().Count(); i-- > 0;) {
            PartModule* m = p.Modules()[i];
            if (!m->isEnabled) continue;
            for (size_t k = m->Fields().Count(); k-- > 0;) {
                if (auto* f = dynamic_cast<BaseAxisField*>(m->Fields()[k])) {
                    f->axisGroup = f->defaultAxisGroup;
                    std::fill(f->overrideGroups.begin(), f->overrideGroups.end(), 0);
                }
            }
        }
    }
    if (resetSym && Mapped(p))
        for (size_t i = p.symmetryCounterparts.size(); i-- > 0;) ResetOne(*p.symmetryCounterparts[i], false);
}

void EditorActionGroups::Reset(Part* p) {
    if (p == nullptr) {
        const std::vector<Part*> sel = SelectedParts();
        for (size_t i = sel.size(); i-- > 0;) ResetOne(*sel[i], true);
    } else {
        ResetOne(InShip(*p), true);
    }
    craft_->SetBackup();  // :396
}

void EditorActionGroups::SetSet(int set) {
    if (set < 0 || set > NumSets) set = 0;  // :1473
    if (set > 0 && !GameSettings::ADDITIONAL_ACTION_GROUPS) throw std::invalid_argument("additional action groups are off");
    set_ = set;
}

void EditorActionGroups::SetOverrideDefault(int set, bool on) {
    if (set < 1 || set > NumSets) throw std::invalid_argument("no such action set");
    SetSet(set);
    craft_->OverrideDefault()[static_cast<size_t>(set - 1)] = on;
}

bool EditorActionGroups::ControlOverrideOffered() const {
    return type_ == EditorActionGroupType::Action ? (group_ & kControlActions) != 0 : group_ < kCustomAxes;
}

void EditorActionGroups::SetControlOverride(int set, bool on) {
    if (set < 1 || set > NumSets) throw std::invalid_argument("no such action set");
    if (!ControlOverrideOffered()) throw std::invalid_argument("this group has no control override");
    SetSet(set);
    const size_t i = static_cast<size_t>(set - 1);
    if (type_ == EditorActionGroupType::Action) {
        const int m = static_cast<int>(craft_->OverrideActionControl()[i]);
        craft_->OverrideActionControl()[i] = static_cast<KSPActionGroup>(on ? m | group_ : m & ~group_);
    } else {
        const int m = static_cast<int>(craft_->OverrideAxisControl()[i]);
        craft_->OverrideAxisControl()[i] = static_cast<KSPAxisGroup>(on ? m | group_ : m & ~group_);
    }
}

bool EditorActionGroups::OverrideDefaultOf(size_t i) const { return craft_->OverrideDefault()[i]; }
int EditorActionGroups::ActionControlOf(size_t i) const { return static_cast<int>(craft_->OverrideActionControl()[i]); }
int EditorActionGroups::AxisControlOf(size_t i) const { return static_cast<int>(craft_->OverrideAxisControl()[i]); }
std::optional<std::string> EditorActionGroups::SetNameOf(size_t i) const { return craft_->OverrideGroupNames()[i]; }

void EditorActionGroups::SetAdditional(bool on) {
    GameSettings::ADDITIONAL_ACTION_GROUPS = on;
    if (!on) set_ = 0;
}

void EditorActionGroups::SetSetName(int set, const std::string& name) {
    if (set < 1 || set > NumSets) throw std::invalid_argument("no such action set");
    auto& slot = craft_->OverrideGroupNames()[static_cast<size_t>(set - 1)];
    if (name.empty()) slot.reset();
    else slot = name;
}

bool EditorActionGroups::AxisInverted(const BaseAxisField& f) const {
    return ((set_ > 0 ? f.overrideInverted[static_cast<size_t>(set_ - 1)] : f.axisInverted) & group_) != 0;
}
bool EditorActionGroups::AxisIncremental(const BaseAxisField& f) const {
    return ((set_ > 0 ? f.overrideIncremental[static_cast<size_t>(set_ - 1)] : f.axisIncremental) & group_) != 0;
}

// EditorActionPartItem.cs ToggleInvert / ToggleMode: the row's mask gets or loses the selected group, and every counterpart takes the
// whole mask (sic: without asking mapActionsToSymmetryParts)
void EditorActionGroups::SetAxisInverted(Part& p, int moduleIndex, std::string_view name, bool on) {
    InShip(p);
    if (type_ != EditorActionGroupType::Axis) throw std::invalid_argument("an axis group has to be selected");
    const auto mask = [&](BaseAxisField& f) -> int64_t& { return set_ > 0 ? f.overrideInverted[static_cast<size_t>(set_ - 1)] : f.axisInverted; };
    int64_t& own = mask(AxisOf(p, moduleIndex, name));
    own = on ? own | group_ : own & ~static_cast<int64_t>(group_);
    for (Part* s : p.symmetryCounterparts)
        if (BaseAxisField* g = FieldOf(*s, moduleIndex, name)) mask(*g) = own;
}

void EditorActionGroups::SetAxisIncremental(Part& p, int moduleIndex, std::string_view name, bool on) {
    InShip(p);
    if (type_ != EditorActionGroupType::Axis) throw std::invalid_argument("an axis group has to be selected");
    if (group_ == kMainThrottle) throw std::invalid_argument("the main throttle axis has no mode button");
    const auto mask = [&](BaseAxisField& f) -> int64_t& { return set_ > 0 ? f.overrideIncremental[static_cast<size_t>(set_ - 1)] : f.axisIncremental; };
    int64_t& own = mask(AxisOf(p, moduleIndex, name));
    own = on ? own | group_ : own & ~static_cast<int64_t>(group_);
    for (Part* s : p.symmetryCounterparts)
        if (BaseAxisField* g = FieldOf(*s, moduleIndex, name)) mask(*g) = own;
}

// EditorActionPartItem.cs OnSpeedSliderValueChanged
void EditorActionGroups::SetAxisSpeed(Part& p, int moduleIndex, std::string_view name, int speedIndex) {
    InShip(p);
    const float value = GameSettings::GetAxisSpeedMultiplier(speedIndex < 0 ? 0 : speedIndex);
    AxisOf(p, moduleIndex, name).incrementalSpeedMultiplier = value;
    for (Part* s : p.symmetryCounterparts)
        if (BaseAxisField* g = FieldOf(*s, moduleIndex, name)) g->incrementalSpeedMultiplier = value;
}

}  // namespace ksp
