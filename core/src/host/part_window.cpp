// WP-UE-02d: include/ksp/host/part_window.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/host/part_window.hpp"

#include <stdexcept>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/modules/base_event.hpp"
#include "ksp/modules/base_field.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {
namespace {

// (p.transform.position - FlightGlobals.ActiveVessel.transform.position).sqrMagnitude
float SqrDistanceFromActive(const Part& p, const Vessel& active) {
    return (p.partTransform.position - active.vesselTransform.position).sqrMagnitude();
}

}  // namespace

namespace {
// BaseField.GuiString's value part. A format of guiFormat that kspcore's number formatter does not have yet (Mono's other custom
// and N / P formats) must not fail the window: the value then shows unformatted.
std::string ValueText(const BaseField& f) {
    try {
        return f.GetStringValue(true).value_or("") + f.guiUnits;
    } catch (const std::logic_error&) {
        return f.GetStringValue(false).value_or("") + f.guiUnits;
    }
}
}  // namespace

// C# UIPartActionWindow.cs:800 (CanActivateEvent, the flight branch; NumericInputModeAndFocusedItem is UI state: false)
bool CanActivateEvent(const BaseEvent& evt, const Part& p) {
    if (!GameSettings::ADVANCED_TWEAKABLES && evt.advancedTweakable) return false;
    if (HighLogic::LoadedSceneIsEditor) return evt.guiActiveEditor && evt.active && !evt.EventIsDisabledByVariant();  // UI_Scene.Editor (:825)
    Vessel* active = FlightGlobals::ActiveVessel;
    if (active == nullptr || p.vessel == nullptr) return false;
    if (active == p.vessel) {
        if (evt.guiActive && evt.active && !evt.EventIsDisabledByVariant()) {
            if (InputLockManager::IsUnlocked(ControlTypes::ACTIONS_SHIP) && p.vessel->IsControllable() &&
                (!evt.requireFullControl || InputLockManager::IsUnlocked(ControlTypes::TWEAKABLES_FULLONLY)))
                return true;
            return evt.guiActiveUncommand;
        }
        return false;
    }
    if (evt.guiActiveUnfocused && InputLockManager::IsUnlocked(ControlTypes::ACTIONS_EXTERNAL) && evt.active &&
        !evt.EventIsDisabledByVariant() && active->IsControllable() && (!evt.externalToEVAOnly || active->isEVA()))
        return fx(SqrDistanceFromActive(p, *active)) < fx(evt.unfocusedRange) * fx(evt.unfocusedRange);
    return false;
}

// C# UIPartActionWindow.cs:572 (CanActivateField, the flight branch)
bool CanActivateField(const BaseField& fld, const Part& p) {
    if (!GameSettings::ADVANCED_TWEAKABLES && fld.advancedTweakable) return false;
    if (HighLogic::LoadedSceneIsEditor) return fld.guiActiveEditor;  // UI_Scene.Editor (:586)
    Vessel* active = FlightGlobals::ActiveVessel;
    if (active == nullptr) return false;
    if (!(active == p.vessel) &&
        (!fld.guiActiveUnfocused || fx(SqrDistanceFromActive(p, *active)) >= fx(fld.guiUnfocusedRange) * fx(fld.guiUnfocusedRange)))
        return false;
    return fld.guiActive;
}

// C# UIPartActionWindow.cs:395-480 (CreatePartList: the modules' fields, then their events; a disabled module has neither)
std::vector<PartWindowItem> ListPartWindow(Part& p) {
    std::vector<PartWindowItem> out;
    const int count = static_cast<int>(p.Modules().Count());
    for (int i = 0; i < count; ++i) {
        PartModule& m = *p.Modules()[i];
        if (!m.isEnabled) continue;
        for (const auto& f : m.Fields()) {
            if (!CanActivateField(*f, p)) continue;
            PartWindowItem it;
            it.moduleIndex = i;
            it.moduleName = m.moduleName;
            it.name = f->name();
            it.guiName = f->guiName.empty() ? f->name() : f->guiName;
            it.groupName = f->group.name;
            it.groupDisplayName = f->group.displayName;
            it.groupStartCollapsed = f->group.startCollapsed;
            // UIPartActionLabel: BaseField.GuiString (BaseField.cs:705) without the name in front
            it.valueText = ValueText(*f);
            const auto& control = HighLogic::LoadedSceneIsEditor ? f->uiControlEditor : f->uiControlFlight;
            it.control = control ? control->typeName : "UI_Label";
            out.push_back(std::move(it));
        }
    }
    for (int i = 0; i < count; ++i) {
        PartModule& m = *p.Modules()[i];
        if (!m.isEnabled) continue;
        for (const auto& e : m.Events()) {
            if (!CanActivateEvent(*e, p)) continue;
            PartWindowItem it;
            it.isEvent = true;
            it.moduleIndex = i;
            it.moduleName = m.moduleName;
            it.name = e->name();
            it.guiName = e->GUIName();
            it.groupName = e->group.name;
            it.groupDisplayName = e->group.displayName;
            it.groupStartCollapsed = e->group.startCollapsed;
            it.control = "Button";
            out.push_back(std::move(it));
        }
    }
    return out;
}

// C# UIPartActionButton.cs:30-47 (OnClick, the module branch). The symmetry counterparts get `Part.Events.Send(evt.id)`: that is the
// Part's own event list, which a module's event is not in, so nothing happens to them here either.
bool PressPartEvent(Part& p, std::string_view eventName, int moduleIndex) {
    const int count = static_cast<int>(p.Modules().Count());
    for (int i = 0; i < count; ++i) {
        if (moduleIndex >= 0 && i != moduleIndex) continue;
        PartModule& m = *p.Modules()[i];
        if (!m.isEnabled) continue;
        for (const auto& e : m.Events()) {
            if (e->name() != eventName || !CanActivateEvent(*e, p)) continue;
            e->Invoke();  // :47
            return true;
        }
    }
    return false;
}

// C# UIPartActionWindow.cs:1025 (CanActivateResource, flight) and UIPartActionResource.cs:44 (which rows carry the toggle)
std::vector<PartResourceRow> ListPartResources(Part& p) {
    std::vector<PartResourceRow> out;
    const bool inEditor = HighLogic::LoadedSceneIsEditor;
    if (!inEditor && (FlightGlobals::ActiveVessel == nullptr || FlightGlobals::ActiveVessel != p.vessel)) return out;
    const int count = static_cast<int>(p.Resources.Count());
    for (int i = 0; i < count; ++i) {
        const PartResource& r = p.Resources.At(i);
        if (r.maxAmount == 0.0 || !r.isVisible || (inEditor && !r.isTweakable)) continue;  // :1015
        PartResourceRow row;
        row.name = r.resourceName;
        row.title = r.info != nullptr ? KSP::Localization::Localizer::Format(r.info->displayName()) : r.resourceName;
        row.resourceId = r.info != nullptr ? r.info->id() : 0;
        row.amount = r.amount;
        row.maxAmount = r.maxAmount;
        row.flowState = r.flowState;
        row.flowButton = r.info != nullptr && r.info->resourceFlowMode() != 0 /* ResourceFlowMode.NO_FLOW */ && !r.hideFlow;
        out.push_back(std::move(row));
    }
    return out;
}

// C# UIPartActionResource.cs:96-108 (FlowBtnToggled -> SetButtonState: resource.flowState, this part only)
bool SetPartResourceFlow(Part& p, std::string_view resourceName, bool open) {
    if (!InputLockManager::IsUnlocked(ControlTypes::TWEAKABLES_ANYCONTROL)) return false;
    bool shown = false;
    for (const PartResourceRow& row : ListPartResources(p)) shown = shown || (row.flowButton && row.name == resourceName);
    if (!shown) return false;
    const int count = static_cast<int>(p.Resources.Count());
    for (int i = 0; i < count; ++i) {
        PartResource& r = p.Resources.At(i);
        if (r.resourceName == resourceName) {
            r.SetFlowState(open);
            return true;
        }
    }
    return false;
}

}  // namespace ksp::host
