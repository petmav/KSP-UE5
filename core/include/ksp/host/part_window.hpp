// WP-UE-02d: the view data and the button press of a part action window (UIPartActionWindow.cs, UIPartActionButton.cs): which module
// fields and events KSP's flight window shows for a part, and pressing one. No layout. Part's own [KSPField] / [KSPEvent] members
// (Part.cs:7713 AimCamera, :7926 ToggleAutoStrut, :8620 ToggleRigidAttachment, :8848 RemoveFromSymmetry, ...) are not modelled by
// kspcore's Part. The resource rows and their flow toggle are ListPartResources / SetPartResourceFlow (WP-UE-02e); the
// editor's amount sliders are SetPartResourceAmount (WP-40d).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace ksp {

class BaseEvent;
class BaseField;
class Part;

namespace host {

struct PartWindowItem {
    bool isEvent = false;
    int moduleIndex = 0;  // index in Part.Modules
    std::string moduleName, name, guiName, groupName, groupDisplayName, valueText, control;
    bool groupStartCollapsed = false;
};

// UIPartActionWindow.CanActivateEvent / CanActivateField in the flight scene (the part's vessel may be another than the active one)
bool CanActivateEvent(const BaseEvent& evt, const Part& p);
bool CanActivateField(const BaseField& fld, const Part& p);

// what the window of `p` shows: the modules' fields, then their events (UIPartActionWindow.cs:395-480 order)
std::vector<PartWindowItem> ListPartWindow(Part& p);

// a click on the button `eventName` of module `moduleIndex` (-1: the first module that shows one). False when the window has no such
// button now.
bool PressPartEvent(Part& p, std::string_view eventName, int moduleIndex);

// a control of the window the player can change now (WP-UE-04d): a UI_Toggle (value 0 / 1, step 1), a UI_FloatRange, or a UI_Cycle
// (value: the state's index, 0 to maxValue)
struct PartFieldControl {
    double value = 0.0, minValue = 0.0, maxValue = 1.0, step = 1.0;
    bool toggle = false, cycle = false, choose = false;  // choose: UI_ChooseOption, value = the name's number
    bool color = false;  // WP-FIX-27: UI_ColorPicker, value = 0xRRGGBB
};

// false when the window of `p` does not offer `fieldName` of module `moduleIndex` for change now: not listed, not interactable,
// its control disabled, another kind of control than these three, or locked (UIPartActionToggle.cs:66, UIPartActionFloatRange.cs:57,
// UIPartActionCycle.cs:47)
bool GetPartFieldControl(Part& p, int moduleIndex, std::string_view fieldName, PartFieldControl& out);
// the player's change: `value` is where the toggle or the slider is put (the slider snaps to its step); a cycle takes one click and
// ignores it. With the symmetry
// counterparts and onFieldChanged (UIPartActionFieldItem.cs:58-132). False as GetPartFieldControl.
bool SetPartField(Part& p, int moduleIndex, std::string_view fieldName, double value);

// WP-40d: a UI_Cycle control (UIPartActionCycle.cs): the button that steps through named states
struct PartOptionRow {
    int moduleIndex = 0;
    int index = 0;
    std::string name, guiName;
    std::vector<std::string> options;  // localised
};
std::vector<PartOptionRow> ListPartOptions(Part& p);
// UIPartActionCycle.cs:42 (the value is put; the symmetry counterparts follow as for the other controls). False when not offered.
bool SetPartOption(Part& p, int moduleIndex, std::string_view fieldName, int index);

// WP-40d: ModulePartVariants' selector (UIPartActionVariantSelector.cs:185 SelectVariant). False when the window has no selector now.
bool SetPartVariant(Part& p, int variantIndex);

struct PartResourceRow {
    int resourceId = 0;
    double amount = 0.0, maxAmount = 0.0;
    bool flowState = false, flowButton = false;
    std::string name, title;
};

// the window's resource rows of `p` in the flight scene (UIPartActionWindow.cs:980-1044, UIPartActionResource.cs:44)
std::vector<PartResourceRow> ListPartResources(Part& p);
// the flow toggle (UIPartActionResource.cs:96-108); false when the window has no such toggle or its lock is set
bool SetPartResourceFlow(Part& p, std::string_view resourceName, bool open);
// WP-40d, editor only (UIPartActionResourceEditor.cs): the amount slider (`typed` false: `value` is its position 0..1, which snaps to
// tenths) or the number field (`value` in units). The symmetry counterparts follow. False when the window has no such row now.
bool SetPartResourceAmount(Part& p, std::string_view resourceName, double value, bool typed);

}  // namespace host
}  // namespace ksp
