// WP-UE-02d: include/ksp/host/part_window.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/host/part_window.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <variant>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/editor/editor_logic.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/modules/flag_decal_background.hpp"
#include "ksp/modules/base_event.hpp"
#include "ksp/modules/base_field.hpp"
#include "ksp/modules/cs_expr.hpp"
#include "ksp/modules/misc_modules.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/modules/module_structural.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {
namespace {

// the control of the window's scene (UIPartActionWindow.cs:591)
UI_Control* SceneControl(const BaseField& f) { return (HighLogic::LoadedSceneIsEditor ? f.uiControlEditor : f.uiControlFlight).get(); }

// (p.transform.position - FlightGlobals.ActiveVessel.transform.position).sqrMagnitude
float SqrDistanceFromActive(const Part& p, const Vessel& active) {
    return (p.partTransform.position - active.vesselTransform.position).sqrMagnitude();
}

}  // namespace

namespace {
// UI_ChooseOption's names (ModulePartFirework.cs:202-213 puts them into the control; the port keeps them in the module). Empty: none.
std::vector<std::string> ChooseOptions(const PartModule& m, std::string_view fieldName) {
    if (const auto* firework = dynamic_cast<const ModulePartFirework*>(&m)) {
        if (fieldName == "trailType") return firework->trailDisplay;
        if (fieldName == "burstType") return firework->burstDisplay;
    }
    if (const auto* flag = dynamic_cast<const FlagDecalBackground*>(&m)) {  // WP-FIX-27
        if (fieldName == "flagSize") return const_cast<FlagDecalBackground*>(flag)->SizeOptions();
    }
    return {};
}

// BaseField.GuiString's value part. A format of guiFormat that kspcore's number formatter does not have yet (Mono's other custom
// and N / P formats) must not fail the window: the value then shows unformatted.
std::string ValueText(const BaseField& f) {
    const UI_Control* control = SceneControl(f);
    // C# UIPartActionToggle.cs:44 (SetButtonState): a switch's status is its control's enabled / disabled text (UI_Toggle.cs:15-17)
    if (control != nullptr && control->Is("UI_Toggle")) {
        const auto value = f.GetValue();
        if (const bool* on = std::get_if<bool>(&value)) {
            const cs::CsValue* text = control->Param(*on ? "enabledText" : "disabledText");
            if (text != nullptr) return KSP::Localization::Localizer::Format(cs::AsString(*text, std::string()));
        }
    }
    // C# UIPartActionCycle.cs:39-43 (SetButtonState): a cycle button shows the name of its state
    if (control != nullptr && control->Is("UI_Cycle")) {
        const auto value = f.GetValue();
        const int32_t* state = std::get_if<int32_t>(&value);
        if (state != nullptr && *state >= 0 && static_cast<size_t>(*state) < control->stateNames.size())
            return KSP::Localization::Localizer::Format(control->stateNames[static_cast<size_t>(*state)]);
    }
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
            // C# UIPartActionChooseOption: the window shows the chosen name, not its number
            if (const std::vector<std::string> names = ChooseOptions(m, it.name); !names.empty()) {
                const auto value = f->GetValue();
                if (const int32_t* at = std::get_if<int32_t>(&value); at != nullptr && *at >= 0 && static_cast<size_t>(*at) < names.size())
                    it.valueText = KSP::Localization::Localizer::Format(names[static_cast<size_t>(*at)]);
            }
            const UI_Control* control = SceneControl(*f);
            it.control = control != nullptr ? control->typeName : "UI_Label";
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
            try {
                e->Invoke();  // :47
            } catch (const std::exception& ex) {  // Unity's EventSystem logs it; the frame goes on
                log::Error(m.ClassName() + "." + e->name() + " threw: " + ex.what());
            }
            return true;
        }
    }
    return false;
}

namespace {

// the float of a control's attribute (UI_FloatRange minValue / maxValue / stepIncrement)
float Param(const UI_Control& c, std::string_view name) {
    const cs::CsValue* v = c.Param(name);
    if (v == nullptr) throw std::runtime_error("UI_Control without " + std::string(name));
    return cs::AsFloat(*v, 0.0f);
}

BaseField* ChangeableField(Part& p, int moduleIndex, std::string_view fieldName) {
    if (moduleIndex < 0 || moduleIndex >= static_cast<int>(p.Modules().Count())) return nullptr;
    PartModule& m = *p.Modules()[moduleIndex];
    BaseField* f = m.isEnabled ? m.Fields()[fieldName] : nullptr;
    if (f == nullptr || !CanActivateField(*f, p) || !f->guiInteractable || SceneControl(*f) == nullptr || !SceneControl(*f)->controlEnabled)
        return nullptr;
    const UI_Control& c = *SceneControl(*f);
    if (!InputLockManager::IsUnlocked(c.requireFullControl ? ControlTypes::TWEAKABLES_FULLONLY : ControlTypes::TWEAKABLES_ANYCONTROL))
        return nullptr;
    const bool toggle = c.Is("UI_Toggle") && std::holds_alternative<bool>(f->GetValue());
    const bool range = c.Is("UI_FloatRange") && std::holds_alternative<float>(f->GetValue());
    const bool cycle = c.Is("UI_Cycle") && std::holds_alternative<int32_t>(f->GetValue()) && !c.stateNames.empty();
    const bool choose = c.Is("UI_ChooseOption") && std::holds_alternative<int32_t>(f->GetValue()) && !ChooseOptions(m, fieldName).empty();
    // WP-FIX-27: the firework launcher's colour pickers (UIPartActionColorPicker.cs)
    const bool color = c.Is("UI_ColorPicker") && dynamic_cast<ModulePartFirework*>(&m) != nullptr;
    return toggle || range || cycle || choose || color ? f : nullptr;
}

// object.Equals for the value types these controls hold (bool, float, int, string)
bool SameValue(const ModuleValue& a, const ModuleValue& b) {
    if (const bool* x = std::get_if<bool>(&a)) return std::holds_alternative<bool>(b) && std::get<bool>(b) == *x;
    if (const int32_t* x = std::get_if<int32_t>(&a)) return std::holds_alternative<int32_t>(b) && std::get<int32_t>(b) == *x;
    if (const std::string* x = std::get_if<std::string>(&a)) return std::holds_alternative<std::string>(b) && std::get<std::string>(b) == *x;
    const float* x = std::get_if<float>(&a);
    return x != nullptr && std::holds_alternative<float>(b) && std::get<float>(b) == *x;
}

// C# UIPartActionFieldItem.cs:117 SetFieldValue with :58 SetSymCounterpartValue (the module branch)
void SetFieldValue(Part& p, int moduleIndex, BaseField& field, const ModuleValue& newValue) {
    const UI_Control& control = *SceneControl(field);
    const UI_Scene scene = HighLogic::LoadedSceneIsEditor ? UI_Scene::Editor : UI_Scene::Flight;
    const ModuleValue old = field.GetValue();
    bool changed = !SameValue(old, newValue);
    if ((static_cast<int>(control.affectSymCounterparts) & static_cast<int>(scene)) != 0) {
        const PartModule& own = *p.Modules()[moduleIndex];
        for (Part* other : p.symmetryCounterparts) {
            if (other == nullptr) continue;
            PartModule* m = nullptr;
            if (moduleIndex < static_cast<int>(other->Modules().Count()) && other->Modules()[moduleIndex]->moduleName == own.moduleName)
                m = other->Modules()[moduleIndex];
            for (size_t i = 0; m == nullptr && i < other->Modules().Count(); ++i)
                if (other->Modules().GetModule(i)->moduleName == own.moduleName) m = other->Modules().GetModule(i);
            BaseField* f = m != nullptr ? m->Fields()[field.name()] : nullptr;
            if (f == nullptr) continue;
            changed = changed || !SameValue(f->GetValue(), newValue);
            f->SetValue(newValue);
            // :90 FireSymmetryEvents
            if (f->uiControlEditor && f->uiControlEditor->onSymmetryFieldChanged) f->uiControlEditor->onSymmetryFieldChanged(field, newValue);
            if (f->uiControlFlight && f->uiControlFlight->onSymmetryFieldChanged) f->uiControlFlight->onSymmetryFieldChanged(field, newValue);
        }
    }
    if (!changed) return;
    field.SetValue(newValue);
    if (control.onFieldChanged) control.onFieldChanged(field, old);
    if (!control.suppressEditorShipModified && HighLogic::LoadedSceneIsEditor && EditorLogic::fetch != nullptr)
        GameEvents::onEditorShipModified.Fire(EditorLogic::fetch->ship);  // :134
}

}  // namespace

bool GetPartFieldControl(Part& p, int moduleIndex, std::string_view fieldName, PartFieldControl& out) {
    const BaseField* f = ChangeableField(p, moduleIndex, fieldName);
    if (f == nullptr) return false;
    out = PartFieldControl{};
    const UI_Control& c = *SceneControl(*f);
    out.toggle = c.Is("UI_Toggle");
    out.cycle = c.Is("UI_Cycle");
    out.choose = c.Is("UI_ChooseOption");
    out.color = c.Is("UI_ColorPicker");
    if (out.color) {
        auto* firework = static_cast<ModulePartFirework*>(p.Modules()[moduleIndex]);
        const Color now = firework->GetCurrentColor(std::string(fieldName));
        const auto byte = [](float v) { return static_cast<int>(std::min(1.0f, std::max(0.0f, v)) * 255.0f + 0.5f); };
        out.value = byte(now.r) * 65536 + byte(now.g) * 256 + byte(now.b);
        out.maxValue = 0xFFFFFF;
    } else if (out.choose) {
        out.value = std::get<int32_t>(f->GetValue());
        out.maxValue = static_cast<double>(ChooseOptions(*p.Modules()[moduleIndex], fieldName).size()) - 1.0;
    } else if (out.toggle) {
        out.value = std::get<bool>(f->GetValue()) ? 1.0 : 0.0;
    } else if (out.cycle) {
        out.value = std::get<int32_t>(f->GetValue());
        out.maxValue = static_cast<double>(c.stateNames.size()) - 1.0;
    } else {
        out.value = std::get<float>(f->GetValue());
        out.minValue = Param(c, "minValue");
        out.maxValue = Param(c, "maxValue");
        out.step = Param(c, "stepIncrement");
    }
    return true;
}

bool SetPartField(Part& p, int moduleIndex, std::string_view fieldName, double value) {
    BaseField* f = ChangeableField(p, moduleIndex, fieldName);
    if (f == nullptr || std::isnan(value)) return false;
    const UI_Control& c = *SceneControl(*f);
    if (c.Is("UI_ColorPicker")) {
        if (value < 0.0 || value > 0xFFFFFF) return false;
        const int rgb = static_cast<int>(value);
        const Color color(static_cast<float>(rgb >> 16 & 255) / 255.0f, static_cast<float>(rgb >> 8 & 255) / 255.0f, static_cast<float>(rgb & 255) / 255.0f, 1.0f);
        // the colour picker (UIPartActionColorPicker, OnColorChange): the module, then every firework module of the symmetry counterparts
        static_cast<ModulePartFirework*>(p.Modules()[moduleIndex])->OnColorChanged(color, std::string(fieldName));
        for (Part* other : p.symmetryCounterparts)
            for (size_t i = 0; other != nullptr && i < other->Modules().Count(); ++i)
                if (auto* m = dynamic_cast<ModulePartFirework*>(other->Modules().GetModule(i))) m->OnColorChanged(color, std::string(fieldName));
        if (HighLogic::LoadedSceneIsEditor && EditorLogic::fetch != nullptr) GameEvents::onEditorShipModified.Fire(EditorLogic::fetch->ship);
        return true;
    }
    if (c.Is("UI_Toggle")) {
        SetFieldValue(p, moduleIndex, *f, ModuleValue(value != 0.0));  // UIPartActionToggle.cs:64 OnTap
        return true;
    }
    if (c.Is("UI_Cycle")) {
        // C# UIPartActionCycle.cs:45-53 (OnTap): one click, the next state and after the last the first; `value` has no part in it
        const int32_t count = static_cast<int32_t>(c.stateNames.size());
        SetFieldValue(p, moduleIndex, *f, ModuleValue(static_cast<int32_t>((std::get<int32_t>(f->GetValue()) + 1) % count)));
        return true;
    }
    if (c.Is("UI_ChooseOption")) {  // the arrows of UIPartActionChooseOption: `value` is the name's number
        const int count = static_cast<int>(ChooseOptions(*p.Modules()[moduleIndex], fieldName).size());
        const int at = static_cast<int>(value);
        if (at < 0 || at >= count) return false;
        SetFieldValue(p, moduleIndex, *f, ModuleValue(static_cast<int32_t>(at)));
        return true;
    }
    // C# UIPartActionFloatRange.cs:50 OnValueChanged: the slider's position, snapped to a step counted from minValue
    const float min = Param(c, "minValue"), max = Param(c, "maxValue");
    const float step = Param(c, "stepIncrement");
    const float slider = Mathf::InverseLerp(min, max, static_cast<float>(value));
    const float lerped = Mathf::Lerp(0.0f, f32store(fx(max) - fx(min)), slider);
    const float modded = f32store(std::fmod(fx(lerped), fx(step)));  // std-math-ok: C# float %, exact in IEEE (no rounding)
    float next = lerped;
    if (modded != 0.0f)
        next = fx(modded) < fx(step) * fx(0.5f) ? f32store(fx(lerped) - fx(modded)) : f32store(fx(lerped) + (fx(step) - fx(modded)));
    next = f32store(fx(next) + fx(min));
    next = static_cast<float>(dotnet::Math::Round(static_cast<double>(next), 5, dotnet::MidpointRounding::ToEven));
    // only a move of a whole step counts (:81): the class's own value is the one it last showed
    const float current = std::get<float>(f->GetValue());
    if (fx(Mathf::Abs(f32store(fx(next) - fx(current)))) > fx(step) * fx(0.98f)) SetFieldValue(p, moduleIndex, *f, ModuleValue(next));
    return true;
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

namespace {
PartResource* ResourceOf(Part& p, std::string_view name) {
    for (int i = 0; i < static_cast<int>(p.Resources.Count()); ++i)
        if (p.Resources.At(i).resourceName == name) return &p.Resources.At(i);
    return nullptr;
}
}  // namespace

// C# UIPartActionResourceEditor.cs:123 OnSliderChanged / :129 onSliderChangeProcess, :184 OnFieldInput with :90 UpdateItem
bool SetPartResourceAmount(Part& p, std::string_view resourceName, double value, bool typed) {
    if (!HighLogic::LoadedSceneIsEditor || !std::isfinite(value)) return false;
    if (!InputLockManager::IsUnlocked(ControlTypes::TWEAKABLES_ANYCONTROL)) return false;
    bool shown = false;
    for (const PartResourceRow& row : ListPartResources(p)) shown = shown || row.name == resourceName;
    PartResource* r = ResourceOf(p, resourceName);
    if (!shown || r == nullptr) return false;
    const double max = r->maxAmount;
    const auto position = [](float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; };  // Slider.value clamps to 0..1
    bool moved = true;
    if (typed) {
        float result = static_cast<float>(value);
        const float top = static_cast<float>(max);
        result = result < 0.0f ? 0.0f : result > top ? top : result;  // Mathf.Clamp
        const float before = position(static_cast<float>(r->amount / max));
        r->amount = result;
        // UpdateItem puts the slider there; only a slider that moved runs its handler (no rounding after a typed number)
        const float now = position(static_cast<float>(r->amount / max));
        moved = now != before;
        if (moved) r->amount = static_cast<double>(now) * max;
    } else {
        const float at = position(static_cast<float>(value));
        // Mathf.Round(slider.value * 10f) / 10f (Math.Round is to even; the product is stored into Round's float argument)
        const float tenths = f32store(dotnet::Math::Round(static_cast<double>(f32store(fx(at) * 10.0))));
        const float num = f32store(fx(tenths) / 10.0);
        r->amount = static_cast<double>(num) * max;
    }
    if (moved) {
        for (Part* other : p.symmetryCounterparts)  // UIPartActionResourceItem.cs SetSymCounterpartsAmount
            if (PartResource* o = ResourceOf(*other, resourceName)) o->amount = r->amount;
        if (EditorLogic::fetch != nullptr) GameEvents::onEditorShipModified.Fire(EditorLogic::fetch->ship);  // :126
    }
    return true;
}

bool SetPartVariant(Part& p, int variantIndex) {
    for (int m = 0; m < static_cast<int>(p.Modules().Count()); ++m) {
        auto* v = dynamic_cast<ModulePartVariants*>(p.Modules()[m]);
        if (v == nullptr || !v->isEnabled) continue;
        BaseField* f = v->Fields()["variantIndex"];
        if (f == nullptr || !CanActivateField(*f, p) || !f->guiInteractable || SceneControl(*f) == nullptr || !SceneControl(*f)->controlEnabled)
            return false;
        if (!InputLockManager::IsUnlocked(ControlTypes::TWEAKABLES_ANYCONTROL)) return false;
        if (variantIndex < 0 || variantIndex >= static_cast<int>(v->variantList.size())) return false;
        SetFieldValue(p, m, *f, ModuleValue(static_cast<int32_t>(variantIndex)));
        return true;
    }
    return false;
}

std::vector<PartOptionRow> ListPartOptions(Part& p) {
    std::vector<PartOptionRow> out;
    for (int m = 0; m < static_cast<int>(p.Modules().Count()); ++m) {
        PartModule& pm = *p.Modules()[m];
        if (!pm.isEnabled) continue;
        for (size_t j = 0; j < pm.Fields().Count(); ++j) {
            BaseField* f = pm.Fields()[j];
            if (!CanActivateField(*f, p) || !f->guiInteractable || SceneControl(*f) == nullptr) continue;
            const UI_Control& c = *SceneControl(*f);
            const std::vector<std::string> names = ChooseOptions(pm, f->name());
            const bool choose = c.Is("UI_ChooseOption") && !names.empty();
            if (!c.controlEnabled || !(c.Is("UI_Cycle") || choose) || !std::holds_alternative<int32_t>(f->GetValue())) continue;
            if (!InputLockManager::IsUnlocked(c.requireFullControl ? ControlTypes::TWEAKABLES_FULLONLY : ControlTypes::TWEAKABLES_ANYCONTROL))
                continue;
            PartOptionRow row;
            row.moduleIndex = m;
            row.name = f->name();
            row.guiName = f->guiName;
            row.index = std::get<int32_t>(f->GetValue());
            if (choose) {
                for (const std::string& tag : names) row.options.push_back(KSP::Localization::Localizer::Format(tag));
            } else if (auto* nodes = dynamic_cast<ModuleDynamicNodes*>(&pm); nodes != nullptr && row.name == "setIndex") {
                row.options = nodes->stateNames;  // ModuleDynamicNodes.cs sets the control's stateNames from its node sets
            } else {
                for (const std::string& tag : c.stateNames) row.options.push_back(KSP::Localization::Localizer::Format(tag));
            }
            if (!row.options.empty()) out.push_back(std::move(row));
        }
    }
    return out;
}

bool SetPartOption(Part& p, int moduleIndex, std::string_view fieldName, int index) {
    for (const PartOptionRow& row : ListPartOptions(p)) {
        if (row.moduleIndex != moduleIndex || row.name != fieldName) continue;
        if (index < 0 || index >= static_cast<int>(row.options.size())) return false;
        SetFieldValue(p, moduleIndex, *p.Modules()[moduleIndex]->Fields()[fieldName], ModuleValue(static_cast<int32_t>(index)));
        return true;
    }
    return false;
}

// C# UIPartActionResource.cs:96-108 (flight: this part only); UIPartActionResourceEditor.cs:178 (editor: the counterparts too)
bool SetPartResourceFlow(Part& p, std::string_view resourceName, bool open) {
    if (!InputLockManager::IsUnlocked(ControlTypes::TWEAKABLES_ANYCONTROL)) return false;
    bool shown = false;
    for (const PartResourceRow& row : ListPartResources(p)) shown = shown || (row.flowButton && row.name == resourceName);
    if (!shown) return false;
    const int count = static_cast<int>(p.Resources.Count());
    for (int i = 0; i < count; ++i) {
        PartResource& r = p.Resources.At(i);
        if (r.resourceName == resourceName) {
            if (r.flowState != open && HighLogic::LoadedSceneIsEditor) {
                r.SetFlowState(open);
                for (Part* other : p.symmetryCounterparts)  // UIPartActionResourceItem.cs SetSymCounterpartsFlowState
                    if (PartResource* o = ResourceOf(*other, resourceName)) o->SetFlowState(open);
                return true;
            }
            r.SetFlowState(open);
            return true;
        }
    }
    return false;
}

}  // namespace ksp::host
