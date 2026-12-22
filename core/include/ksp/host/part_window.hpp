// WP-UE-02d: the view data and the button press of a part action window (UIPartActionWindow.cs, UIPartActionButton.cs): which module
// fields and events KSP's flight window shows for a part, and pressing one. No layout. Part's own [KSPField] / [KSPEvent] members
// (Part.cs:7713 AimCamera, :7926 ToggleAutoStrut, :8620 ToggleRigidAttachment, :8848 RemoveFromSymmetry, ...) are not modelled by
// kspcore's Part, and resource sliders are not listed.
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

}  // namespace host
}  // namespace ksp
