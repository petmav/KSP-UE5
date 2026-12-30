// WP-40d: the data side of the editor's action group panel (KSP/UI/Screens/EditorActionGroups.cs, EditorActionPartSelector.cs,
// EditorActionPartItem.cs, EditorActionOverrideGroup.cs): which part is selected, what the two action columns list, and what a click
// on a row does. No layout, no highlighting (the shell draws `SelectionContains`).
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ksp/modules/base_event.hpp"
#include "ksp/modules/base_field.hpp"

namespace ksp {

class EditorLogic;
class Part;
class PartModule;

// EditorActionGroupType.cs (Controller: the Breaking Ground robotic controllers, not ported)
enum class EditorActionGroupType : int { Action = 0, Axis = 1 };

class Vessel;
struct ActionGroupsCraft;  // what the panel reads and changes: the editor's ship, or in flight the active vessel (editor_action_groups.cpp)

class EditorActionGroups {
public:
    static constexpr int NumSets = 4;  // Vessel.NumOverrideGroups

    // one row of a column
    struct Item {
        enum class Kind { Title, Action, Axis, Reset };
        Kind kind = Kind::Title;
        Part* part = nullptr;            // Reset: nullptr = "reset all selected"
        PartModule* module = nullptr;    // nullptr: the Part's own action
        BaseAction* action = nullptr;
        BaseAxisField* axis = nullptr;
    };

    explicit EditorActionGroups(EditorLogic& editor);
    // WP-43d: the flight's panel (ActionGroupsFlightController): the same columns over the vessel `vessel()` returns
    explicit EditorActionGroups(std::function<Vessel*()> vessel);
    ~EditorActionGroups();

    // the group list (ConstructGroupList :661)
    std::vector<bool> ActionGroupFlags() const;  // CreateGroups_Action :591: one per listed action group (flag 1 << i)
    std::vector<bool> AxisGroupFlags() const;    // CreateGroups_Axis :630
    void SelectGroup(EditorActionGroupType type, int group);  // :282; `group` is the flag value
    EditorActionGroupType SelectedType() const { return type_; }
    int SelectedGroup() const { return group_; }

    // the selected parts (EditorActionPartSelector.Select :83, AddToSelection :355, ClearSelection :303)
    void Select(Part& p, bool keepSelection);
    void ClearSelection() { selected_.clear(); }
    bool SelectionContains(const Part* p) const;  // :324
    std::vector<Part*> SelectedParts() const;     // :364

    // the middle column: what the selected group holds in override set `set` (0: the default set)
    std::vector<Item> GroupItems(int set) const;     // ConstructGroupActionList :779 / ConstructGroupAxisList :866
    // the right column: what of the selected parts is not in the selected group
    std::vector<Item> SelectedItems() const;         // ConstructPartActionList :961 / ConstructPartAxisList :1104

    void Add(Part& p, int moduleIndex, std::string_view name);     // AddActionToGroup :1325
    void Remove(Part& p, int moduleIndex, std::string_view name);  // RemoveActionFromGroup :1437
    void Reset(Part* p);                                           // ResetPart :379 (nullptr: every selected part)

    // what the override sets hold, i 0..3
    bool OverrideDefaultOf(size_t i) const;
    int ActionControlOf(size_t i) const;
    int AxisControlOf(size_t i) const;
    std::optional<std::string> SetNameOf(size_t i) const;

    // the override sets (GameSettings.ADDITIONAL_ACTION_GROUPS)
    int Set() const { return set_; }
    void SetSet(int set);                          // SetGroupOverride :1468
    void SetOverrideDefault(int set, bool on);     // SetGroupOverrideState :1483
    void SetControlOverride(int set, bool on);     // SetControlActionOverrideState :1493 / SetControlAxisOverrideState :1511
    bool ControlOverrideOffered() const;           // :561-565
    void SetAdditional(bool on);                   // ToggleAdditionalActions :1591
    void SetSetName(int set, const std::string& name);  // EditorActionOverrideGroup.InputFieldDone

    // the buttons of an axis row (EditorActionPartItem ToggleInvert / ToggleMode / OnSpeedSliderValueChanged)
    bool AxisInverted(const BaseAxisField& f) const;
    bool AxisIncremental(const BaseAxisField& f) const;
    void SetAxisInverted(Part& p, int moduleIndex, std::string_view name, bool on);
    void SetAxisIncremental(Part& p, int moduleIndex, std::string_view name, bool on);
    void SetAxisSpeed(Part& p, int moduleIndex, std::string_view name, int speedIndex);

    // the panel closes or an undo replaces the parts (DeactivateInterface :1544, OnEditorUndoRedo :1586)
    void Deactivate() { ClearSelection(); }

private:
    BaseActionList& ActionsOf(Part& p, int moduleIndex) const;
    BaseAxisField& AxisOf(Part& p, int moduleIndex, std::string_view name) const;
    void Change(Part& p, int moduleIndex, std::string_view name, bool add);
    void ChangeAction(BaseAction& a, bool add) const;
    void ChangeAxis(BaseAxisField& f, bool add) const;
    void ResetOne(Part& p, bool resetSym) const;
    bool OverrideDefaultNow() const;
    bool Mapped(const Part& p) const;  // partInfo.mapActionsToSymmetryParts
    Part& InShip(Part& p) const;

    std::unique_ptr<ActionGroupsCraft> craft_;
    EditorActionGroupType type_ = EditorActionGroupType::Action;  // :84
    int group_ = 1;                                               // :82
    int set_ = 0;                                                 // :76
    std::vector<Part*> selected_;
};

}  // namespace ksp
