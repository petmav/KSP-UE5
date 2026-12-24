// WP-48a: see ksp/modules/lighting_modules.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/modules/lighting_modules.hpp"

#include <algorithm>
#include <cstdlib>

#include "ksp/core/exceptions.hpp"
#include "ksp/core/log.hpp"
#include "ksp/curves/float_curve.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/base_event.hpp"
#include "ksp/modules/base_field.hpp"
#include "ksp/modules/module_resource.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/util/misc_util.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {
namespace {

Part* AsPart(PartPrefab* p) { return dynamic_cast<Part*>(p); }

// UnityEngine.Color ==: Vector4 ==, a squared distance below 9.99999944E-11
bool SameColor(const Color& x, const Color& y) {
    const float r = f32store(fx(x.r) - fx(y.r)), g = f32store(fx(x.g) - fx(y.g)), b = f32store(fx(x.b) - fx(y.b)), a = f32store(fx(x.a) - fx(y.a));
    return f32store(fx(r) * fx(r) + fx(g) * fx(g) + fx(b) * fx(b) + fx(a) * fx(a)) < 9.99999944E-11f;
}

float Ratio(float a, float b) { return f32store(fx(a) / fx(b)); }

// XKCDColors.ColorTranslator.FromHtml (XKCDColors.cs:8)
Color FromHtml(const std::string& s) {
    if (s.size() != 7 && s.size() != 9) throw ArgumentException("Invalid Hex Format: " + s + " -- Acceptable formats are either #rrggbb or #rrggbbaa");
    const auto at = [&s](size_t i) {
        const std::string two = s.substr(i, 2);
        char* end = nullptr;
        const long v = std::strtol(two.c_str(), &end, 16);
        if (end != two.c_str() + 2) throw ArgumentException("Invalid Hex Format: " + s);
        return Ratio(static_cast<float>(v), 255.0f);
    };
    return Color{at(1), at(3), at(5), s.size() == 9 ? at(7) : 1.0f};
}

// UI_FloatRange minValue / maxValue of one control
void SetRange(UI_Control* c, float minValue, float maxValue) {
    if (c == nullptr || !c->Is("UI_FloatRange")) return;
    for (auto& [name, value] : c->params) {
        if (name != "minValue" && name != "maxValue") continue;
        value = cs::CsValue{};
        value.kind = cs::CsValue::Kind::Float;
        value.f = name == "minValue" ? minValue : maxValue;
    }
}

// ModuleLight.cs:475
Vector3f GetAngleVector(const std::string& axisName, float angle) {
    Vector3f result(0.0f, 0.0f, 0.0f);
    if (axisName.size() < 1) return result;
    if (axisName.size() > 1 && axisName[1] == '-') angle = 0.0f - angle;
    const char c = axisName[0];
    if (c == 'Z' || c == 'z') result = Vector3f(0.0f, 0.0f, angle);
    else if (c == 'Y' || c == 'y') result = Vector3f(0.0f, angle, 0.0f);
    else if (c == 'X' || c == 'x') result = Vector3f(angle, 0.0f, 0.0f);
    return result;
}

// PartResourceLibrary.Instance.GetDefinition (ModuleLight.cs:652)
const PartResourceDefinition* LookupDefinition(const std::string& name) {
    const PartResourceLibrary* lib = PartResourceLibrary::Instance();
    return lib != nullptr ? lib->GetDefinition(std::string_view(name)) : nullptr;
}

const char* const kEmissive = "_EmissiveColor";
const char* const kTint = "_TintColor";

}  // namespace

// ---- LightStruct ------------------------------------------------------------------------------------------------------------------------------------

// LightStruct.cs:48
void LightStruct::Load(const ConfigNode& node) {
    const auto text = [&node](const char* key) { return node.GetValue(key).value_or(""); };
    lightName = text("lightName");
    lightR = 0.0f, lightG = 0.0f, lightB = 0.0f;
    if (!node.TryGetValue("lightR", lightR) || !node.TryGetValue("lightG", lightG) || !node.TryGetValue("lightB", lightB))
        throw ArgumentException("LightStruct: lightR / lightG / lightB");  // float.Parse throws
    flareRendererName = text("flareRendererName");
}

// LightStruct.cs:57
void LightStruct::FindLightComponents(PartModel& model, bool disableColorPicker) {
    lightNode = -1;
    for (int n : model.ModelNodes())
        if (model.Rig().At(n).name == lightName && model.Lamp(n) != nullptr) {
            lightNode = n;
            break;
        }
    flareRenderer = model.FindMeshRenderer(flareRendererName);
    if (flareRenderer < 0) {
        const int t = model.FindLayer(1);  // TransparentFX
        if (t >= 0 && model.HasMeshRenderer(t)) flareRenderer = t;
    }
    disableLightColorPicker = disableColorPicker;
}

// LightStruct.cs:73
void LightStruct::FixedUpdateLightsStatus(PartModel& model, bool isOn, float time, float fdt, float resourceFraction, float targetLight,
                                          float currentLight, float lightBrightenSpeed, float lightDimSpeed, bool castLight,
                                          const Color& lightColor) {
    LampState* light = model.Lamp(lightNode);
    const Color own{lightR, lightG, lightB};
    const float t = Ratio(time, lightBrightenSpeed);
    if (t < 1.0f) {
        const Color lit = disableLightColorPicker ? own : lightColor;
        currentColor = isOn ? Color::Lerp(Color::black(), lit, t) : Color::Lerp(lit, Color::black(), t);
        if (lightMeshRenderer >= 0) model.Visuals().SetColor(lightMeshRenderer, false, kEmissive, currentColor);
        if (flareRenderer >= 0) {
            const Color white{1.0f, 1.0f, 1.0f, 1.0f};
            model.Visuals().SetColor(flareRenderer, false, kTint,
                                     isOn ? Color::Lerp(Color::black(), white, t) : Color::Lerp(white, Color::black(), t));
        }
    }
    targetLight = isOn ? resourceFraction : 0.0f;
    const float speed = !(currentLight < targetLight) ? lightDimSpeed : lightBrightenSpeed;
    currentLight = Mathf::Lerp(currentLight, targetLight, f32store(fx(speed) * fx(fdt)));
    if (light == nullptr) throw NullReferenceException();
    light->controlled = true;
    light->on = isOn;
    if (isOn) light->enabled = castLight;
    light->intensity = currentLight;
    light->color = currentColor;
}

// LightStruct.cs:128
void LightStruct::UpdateLightStatusOnEditor(PartModel& model, bool isOn, const Color& lightColor) {
    const Color own{lightR, lightG, lightB};
    if (lightMeshRenderer >= 0) model.Visuals().SetColor(lightMeshRenderer, false, kEmissive, isOn ? own : Color::black());
    if (flareRenderer >= 0) model.Visuals().SetColor(flareRenderer, false, kTint, isOn ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color::black());
    currentColor = !isOn ? Color::black() : (disableLightColorPicker ? own : lightColor);
    LampState* light = model.Lamp(lightNode);
    if (light == nullptr) throw NullReferenceException();
    light->controlled = true;
    light->on = isOn;
    light->intensity = 1.0f;
    light->enabled = isOn;
    light->color = currentColor;
}

// ---- ModuleLight ------------------------------------------------------------------------------------------------------------------------------------

PartModel* ModuleLight::Model() const {
    Part* p = AsPart(part);
    if (p == nullptr || !LightingEnvironment::modelOf) return nullptr;
    PartModel* m = LightingEnvironment::modelOf(*p);
    return m != nullptr && m->Valid() ? m : nullptr;
}

LampState* ModuleLight::Lamp(int node) const {
    PartModel* m = Model();
    return m != nullptr ? m->Lamp(node) : nullptr;
}

void ModuleLight::MaterialColorOf(int node, const char* property, const Color& c) const {
    PartModel* m = Model();
    if (m != nullptr && node >= 0) m->Visuals().SetColor(node, false, property, c);
}

// ModuleLight.cs:631
void ModuleLight::OnAwake() {
    PartModule::OnAwake();
    Actions().Bind("ToggleLightAction", [this](KSPActionParam& p) { ToggleLightAction(static_cast<KSPActionType>(p.type)); });  // :252
    Actions().Bind("LightOnAction", [this](KSPActionParam&) {  // :271
        if (!Get<bool>("uiWriteLock")) SetLightState(true);
    });
    Actions().Bind("LightOffAction", [this](KSPActionParam&) { SetLightState(false); });  // :280
    Events().Bind("ToggleLights", BaseEvent::Handler([this] { ToggleLights(); }));
    Events().Bind("LightsOn", BaseEvent::Handler([this] { LightsOn(); }));
    Events().Bind("LightsOff", BaseEvent::Handler([this] { LightsOff(); }));
    Events().Bind("ToggleBlink", BaseEvent::Handler([this] { ToggleBlink(); }));
    Events().Bind("BlinkLightOn", BaseEvent::Handler([this] { BlinkLightOn(); }));
    Events().Bind("BlinkLightOff", BaseEvent::Handler([this] { BlinkLightOff(); }));
    consumedResources.clear();
    if (Get<bool>("useResources"))
        for (const auto& r : resHandler.inputResources) consumedResources.push_back(LookupDefinition(r->name));
}

// ModuleLight.cs:920
void ModuleLight::OnLoad(const ConfigNode& node) {
    if (resHandler.inputResources.empty()) {
        const std::string name = Get<std::string>("resourceName");
        auto r = std::make_shared<ModuleResource>();
        r->name = name;
        r->title = KSPUtil::PrintModuleName(name);
        r->id = StringExtensions::GetHashCode_Net35(name);
        r->rate = static_cast<double>(Get<float>("resourceAmount"));
        resHandler.inputResources.push_back(r);
    }
    if (listLoaded_) return;
    for (ConfigNode* n : node.GetNodes("LIGHT")) {
        LightStruct s;
        s.Load(*n);
        lightsList.push_back(s);
        listLoaded_ = true;
    }
}

void ModuleLight::CopySerializedFrom(const PartModule& from) {
    PartModule::CopySerializedFrom(from);
    if (const auto* l = dynamic_cast<const ModuleLight*>(&from)) {
        lightsList = l->lightsList;  // public List<LightStruct>, serialized
        listLoaded_ = l->listLoaded_;
    }
}

// ModuleLight.cs:659
void ModuleLight::OnStart(StartState) {
    PartModel* model = Model();
    Part* p = AsPart(part);
    lights.clear();
    lightMeshRenderer = flareRenderer = -1;
    movementTransform = movementTransformPitch = movementTransformRotate = -1;
    if (model != nullptr) {
        const std::string lightName = Get<std::string>("lightName");
        for (int n : model->ModelNodes())  // part.FindModelComponents<Light>(lightName)
            if ((lightName.empty() || model->Rig().At(n).name == lightName) && model->Lamp(n) != nullptr) lights.push_back(n);
        const std::string meshName = IsNull("lightMeshRendererName") ? std::string() : Get<std::string>("lightMeshRendererName");
        if (!meshName.empty()) lightMeshRenderer = model->FindMeshRenderer(meshName);
        if (lightMeshRenderer < 0)
            for (int n : model->ModelNodes(true))  // GetPartRenderers()[0]
                if (model->HasRenderer(n)) {
                    lightMeshRenderer = n;
                    break;
                }
        flareRenderer = model->FindMeshRenderer(Get<std::string>("flareRendererName"));
        if (flareRenderer < 0) {
            const int t = model->FindLayer(1);  // TransparentFX
            if (t >= 0 && model->HasMeshRenderer(t)) flareRenderer = t;
        }
    }
    // (without a model the game's prefab value of useAnimationDim is kept: the C# clears it for a part without any renderer)
    if (model != nullptr && lightMeshRenderer < 0) Set<bool>("useAnimationDim", false);
    brightnessLevels.clear();
    defaultColor = Color{0.875f, 0.875f, 0.875f};
    lightColor = Color{Get<float>("lightR"), Get<float>("lightG"), Get<float>("lightB")};
    tempOnLightColor = lightColor;
    if (model != nullptr) {
        const std::string rotate = Get<std::string>("movementRotateTransformName"), pitch = Get<std::string>("movementPitchTransformName");
        movementTransform = model->Find(Get<std::string>("movementTransformName"));
        if (rotate == pitch) movementTransform = model->Find(rotate);
        if (movementTransform < 0) {
            movementTransformRotate = model->Find(rotate);
            movementTransformPitch = model->Find(pitch);
        }
    }
    lastBlinkRate = Get<float>("blinkRate");
    for (int n : lights) {
        LampState* light = Lamp(n);
        brightnessLevels.push_back(light->intensity);
        light->color = lightColor;
        light->controlled = true;
    }
    if (Get<bool>("isOn")) {
        SetLightState(true);
    } else {
        SetLightState(false);
        currentTime = Get<float>("lightBrightenSpeed");
        MaterialColorOf(lightMeshRenderer, kEmissive, currentColor);
        MaterialColorOf(flareRenderer, kTint, currentColor);
    }
    if (HighLogic::LoadedSceneIsFlight) {
        isStarted = true;
        if (p != nullptr && p->vessel != nullptr && p->vessel->situation == Vessel::Situations::PRELAUNCH && Get<bool>("isOn"))
            p->vessel->ActionGroups().SetGroup(KSPActionGroup::Light, true);
    }
    for (const char* n : {"lightR", "lightG", "lightB"}) {
        BaseField* f = Fields()[n];
        f->guiActive = false;
        f->guiActiveEditor = false;
    }
    const bool picker = !Get<bool>("disableColorPicker");
    BaseField* changer = Fields()["colorChanger"];
    changer->guiActive = picker;
    changer->guiActiveEditor = picker;
    const bool canRotate = Get<bool>("canRotate"), canPitch = Get<bool>("canPitch"), canBlink = Get<bool>("canBlink");
    Fields()["rotationAngle"]->guiActive = canRotate;
    Fields()["rotationAngle"]->guiActiveEditor = canRotate;
    SetRotationLimits();
    // BaseAxisField.active (:745): hides an angle with no transform to turn
    if (movementTransform < 0 && movementTransformRotate < 0 && model != nullptr) {
        Fields()["rotationAngle"]->guiActive = false;
        Fields()["rotationAngle"]->guiActiveEditor = false;
    }
    Fields()["pitchAngle"]->guiActive = canPitch;
    Fields()["pitchAngle"]->guiActiveEditor = canPitch;
    SetPitchLimits();
    if (movementTransform < 0 && movementTransformPitch < 0 && model != nullptr) {
        Fields()["pitchAngle"]->guiActive = false;
        Fields()["pitchAngle"]->guiActiveEditor = false;
    }
    Fields()["blinkRate"]->guiActive = canBlink;
    Fields()["blinkRate"]->guiActiveEditor = canBlink;
    SetBlinkRateLimits();
    if (canBlink) {
        Events()["ToggleBlink"]->active = true;
    } else {
        Events()["ToggleBlink"]->active = false;
        Set<bool>("isBlinking", false);
    }
    const auto on = [this](const char* field, std::function<void()> f) {
        Fields()[field]->OnValueModified.push_back([f](const ModuleValue&) { f(); });
    };
    on("lightR", [this] { LightVarsModified(); });
    on("lightG", [this] { LightVarsModified(); });
    on("lightB", [this] { LightVarsModified(); });
    on("rotationAngle", [this] { ModifyLightVector(); });
    on("pitchAngle", [this] { ModifyLightVector(); });
    on("blinkRate", [this] { ModifyCurrentBlinkTime(); });
    on("castLight", [this] { SetLightState(Get<bool>("isOn")); });  // SetEmission (:868)
    // (rotateMin ... blinkMax have OnValueModified handlers in the C# too; nothing changes those fields after the load)
    ModifyLightVector();
    GetAnims();
    for (LightStruct& s : lightsList)
        if (model != nullptr) s.FindLightComponents(*model, Get<bool>("disableColorPicker"));
}

// ModuleLight.cs:948 (GetAnims) and :774: the first Animation with the clip is stopped
void ModuleLight::GetAnims() {
    PartModel* model = Model();
    if (model == nullptr) return;
    const std::string clip = Get<std::string>("animationName");
    for (const auto& a : model->Animations())
        if (a && a->GetClip(clip)) {
            a->Stop();
            return;
        }
}

// ModuleLight.cs:803
void ModuleLight::OnInventoryModeDisable() {
    PartModel* model = Model();
    if (model != nullptr) {
        for (LampState& l : model->Visuals().lamps)
            if (std::find(lights.begin(), lights.end(), l.node) != lights.end()) l.enabled = false;
        MaterialColorOf(lightMeshRenderer, kEmissive, Color::black());
        MaterialColorOf(flareRenderer, kTint, Color::black());
    }
    Set<bool>("isOn", false);
}

// ModuleLight.cs:248
void ModuleLight::ToggleLightAction(KSPActionType action) {
    const bool locked = Get<bool>("uiWriteLock");
    if ((action == KSPActionType::Activate && !locked) || (action == KSPActionType::Toggle && !Get<bool>("isOn") && !locked)) {
        SetLightState(true);
    } else {
        SetLightState(false);
    }
}

// ModuleLight.cs:276
void ModuleLight::ToggleLights() {
    if (Get<bool>("isOn")) LightsOff();
    else LightsOn();
}

namespace {
// ModuleLight.cs:314 / :328: the counterparts' first ModuleLight
template <class F>
void Counterparts(PartPrefab* own, F&& f) {
    Part* p = AsPart(own);
    if (p == nullptr) return;
    for (size_t count = p->symmetryCounterparts.size(); count-- > 0;) {
        Part* other = p->symmetryCounterparts[count];
        if (other == p || other == nullptr) continue;
        PartModule* m = other->FindModuleImplementing([](PartModule& x) { return dynamic_cast<ModuleLight*>(&x) != nullptr; });
        if (m == nullptr) throw NullReferenceException();
        f(static_cast<ModuleLight&>(*m));
    }
}
}  // namespace

// ModuleLight.cs:289
void ModuleLight::LightsOff() {
    SetLightState(false);
    Counterparts(part, [this](ModuleLight& m) { m.SetLightState(false, tempOnLightColor, true); });
}

// ModuleLight.cs:303
void ModuleLight::LightsOn() {
    SetLightState(true);
    Counterparts(part, [this](ModuleLight& m) { m.SetLightState(true, tempOnLightColor, true); });
}

// ModuleLight.cs:337
void ModuleLight::SetLightState(bool state, bool isCounterPart) { SetLightState(state, Color{}, isCounterPart); }

// ModuleLight.cs:337
void ModuleLight::SetLightState(bool state, const Color& originalLightColor, bool isCounterPart) {
    if (isCounterPart) {
        const Color color{Get<float>("lightR"), Get<float>("lightG"), Get<float>("lightB")};
        tempOnLightColor = !SameColor(color, Color::black()) && !SameColor(color, Color::clear()) ? color : originalLightColor;
    }
    if (state) {
        if (!Get<bool>("isOn")) currentTime = 0.0f;
        Set<bool>("isOn", true);
        currentBlinkTime = Get<float>("blinkRate");
        Set<std::string>("status", "Nominal");
        Set<std::string>("displayStatus", Localizer::Format("#autoLOC_219034"));
        Events()["ToggleLights"]->SetGuiName(Localizer::Format("#autoLOC_6001408"));
        if (SameColor(tempOnLightColor, Color::black())) tempOnLightColor = defaultColor;
        OnColorChanged(tempOnLightColor);
        events::GameEvents::onLightsOn.Fire(AsPart(part), this);
    } else {
        if (Get<bool>("isOn")) currentTime = 0.0f;
        if (!SameColor(lightColor, Color::black()) && !SameColor(lightColor, Color::clear())) tempOnLightColor = lightColor;
        OnColorChanged(Color::black());
        Set<bool>("isOn", false);
        Set<std::string>("status", "Off");
        Set<std::string>("displayStatus", Localizer::Format("#autoLOC_220477"));
        Events()["ToggleLights"]->SetGuiName(Localizer::Format("#autoLOC_6001409"));
        events::GameEvents::onLightsOff.Fire(AsPart(part), this);
    }
    for (int n : lights)
        if (LampState* l = Lamp(n)) l->on = state;
    if (!Get<bool>("useAnimationDim")) {
        for (int n : lights)
            if (LampState* l = Lamp(n)) l->enabled = state && Get<bool>("castLight");
    } else if (HighLogic::LoadedSceneIsEditor) {
        ProcessLightEditorScene(state);
    }
    Events()["LightsOn"]->active = !state;
    Events()["LightsOff"]->active = state;
}

// ModuleLight.cs:406
void ModuleLight::UpdateLightColors() {
    if (!SameColor(lightColor, Color::black()))
        for (int n : lights)
            if (LampState* l = Lamp(n)) l->color = lightColor;
    Set<bool>("useAutoDim", true);
}

// ModuleLight.cs:419
void ModuleLight::ModifyLightVector() {
    PartModel* model = Model();
    if (model == nullptr) return;
    const std::string rotateAxis = Get<std::string>("rotateAxisName"), pitchAxis = Get<std::string>("pitchAxisName");
    const float rotation = Get<float>("rotationAngle"), pitch = Get<float>("pitchAngle");
    if (movementTransform >= 0)
        model->Rig().SetLocalRotation(movementTransform,
                                      UnityNative::Euler(GetAngleVector(rotateAxis, rotation)) * UnityNative::Euler(GetAngleVector(pitchAxis, pitch)));
    if (movementTransformRotate >= 0) model->Rig().SetLocalRotation(movementTransformRotate, UnityNative::Euler(GetAngleVector(rotateAxis, rotation)));
    if (movementTransformPitch >= 0) model->Rig().SetLocalRotation(movementTransformPitch, UnityNative::Euler(GetAngleVector(pitchAxis, pitch)));
}

// ModuleLight.cs:461
void ModuleLight::ModifyCurrentBlinkTime() {
    const float rate = Get<float>("blinkRate");
    currentBlinkTime = f32store(fx(currentBlinkTime) + (fx(rate) - fx(lastBlinkRate)));
    lastBlinkRate = rate;
}

// ModuleLight.cs:468
void ModuleLight::ToggleBlink() {
    if (!Get<bool>("isBlinking")) BlinkLightOn();
    else BlinkLightOff();
}

// ModuleLight.cs:481
void ModuleLight::BlinkLightOn() {
    SetBlinkState(true);
    Counterparts(part, [](ModuleLight& m) { m.SetBlinkState(true); });
}

// ModuleLight.cs:495
void ModuleLight::BlinkLightOff() {
    SetBlinkState(false);
    Counterparts(part, [](ModuleLight& m) { m.SetBlinkState(false); });
}

// ModuleLight.cs:508
void ModuleLight::SetBlinkState(bool state) {
    if (!Get<bool>("canBlink")) {
        Events()["BlinkLightOn"]->active = false;
        Events()["BlinkLightOff"]->active = false;
        Fields()["blinkRate"]->guiActive = false;
        Fields()["blinkRate"]->guiActiveEditor = false;
    } else if (state) {
        Set<bool>("isBlinking", true);
        Events()["BlinkLightOn"]->active = false;
        Events()["BlinkLightOff"]->active = true;
        Events()["ToggleBlink"]->SetGuiName(Localizer::Format("#autoLOC_6011168"));
    } else {
        Set<bool>("isBlinking", false);
        Events()["BlinkLightOn"]->active = true;
        Events()["BlinkLightOff"]->active = false;
        Events()["ToggleBlink"]->SetGuiName(Localizer::Format("#autoLOC_6011169"));
        SetLightState(Get<bool>("isOn"));
        blinkState = false;
    }
}

// ModuleLight.cs:535
void ModuleLight::Blink(bool state) {
    const bool castLight = Get<bool>("castLight");
    if (!Get<bool>("useAnimationDim")) {
        for (int n : lights)
            if (LampState* l = Lamp(n)) l->enabled = state && castLight;
    } else {
        if (state) {
            OnColorChanged(tempOnLightColor);
            MaterialColorOf(lightMeshRenderer, kEmissive, lightColor);
            for (int n : lights)
                if (LampState* l = Lamp(n)) l->intensity = 1.0f, l->enabled = castLight;
        } else {
            tempOnLightColor = lightColor;
            OnColorChanged(Color::black());
            MaterialColorOf(lightMeshRenderer, kEmissive, Color::black());
            for (int n : lights)
                if (LampState* l = Lamp(n)) l->intensity = 0.0f, l->enabled = false;
        }
        if (HighLogic::LoadedSceneIsEditor) ProcessLightEditorScene(state);
    }
    blinkState = !state;
}

// ModuleLight.cs:588
void ModuleLight::ProcessLightEditorScene(bool state) {
    if (!Get<bool>("useAutoDim")) return;
    targetLight = state ? 1.0f : 0.0f;
    MaterialColorOf(lightMeshRenderer, kEmissive, state ? lightColor : Color::black());
    MaterialColorOf(flareRenderer, kTint, state ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color::black());
    for (int n : lights)
        if (LampState* l = Lamp(n)) l->intensity = 1.0f, l->enabled = state && Get<bool>("castLight");
}

// ModuleLight.cs:856 / :849 / :855 / :861
void ModuleLight::SetLimits(const char* valueFieldName, float minValue, float maxValue) {
    BaseField* f = Fields()[valueFieldName];
    if (auto* axis = dynamic_cast<BaseAxisField*>(f)) {
        axis->minValue = minValue;
        axis->maxValue = maxValue;
    }
    SetRange(f->uiControlFlight.get(), minValue, maxValue);
    SetRange(f->uiControlEditor.get(), minValue, maxValue);
}

void ModuleLight::SetRotationLimits() {
    const float lo = Get<float>("rotateMin"), hi = Get<float>("rotateMax");
    SetLimits("rotationAngle", lo, hi);
    Set<float>("rotationAngle", Mathf::Clamp(Get<float>("rotationAngle"), lo, hi));
}

void ModuleLight::SetPitchLimits() {
    const float lo = Get<float>("pitchMin"), hi = Get<float>("pitchMax");
    SetLimits("pitchAngle", lo, hi);
    Set<float>("pitchAngle", Mathf::Clamp(Get<float>("pitchAngle"), lo, hi));
}

void ModuleLight::SetBlinkRateLimits() {
    const float lo = Get<float>("blinkMin"), hi = Get<float>("blinkMax");
    SetLimits("blinkRate", lo, hi);
    Set<float>("blinkRate", Mathf::Clamp(Get<float>("blinkRate"), lo, hi));
}

// ModuleLight.cs:876
void ModuleLight::LightVarsModified() {
    lightColor.r = Get<float>("lightR");
    lightColor.g = Get<float>("lightG");
    lightColor.b = Get<float>("lightB");
    lastColor = lightColor;
    UpdateLightColors();
    if (!SameColor(lightColor, Color::black())) tempOnLightColor = lightColor;
    lastColor = lightColor;
    if (!Get<bool>("isOn")) return;
    const bool lit = Ratio(currentTime, Get<float>("lightBrightenSpeed")) > 1.0f;
    if (lit || HighLogic::LoadedSceneIsEditor) {
        MaterialColorOf(lightMeshRenderer, kEmissive, lightColor);
        MaterialColorOf(flareRenderer, kTint, Color{1.0f, 1.0f, 1.0f, 1.0f});
    }
}

// ModuleLight.cs:981
void ModuleLight::SetFlareColor(const Color& c) { MaterialColorOf(flareRenderer, kTint, c); }

// ModuleLight.cs:989
void ModuleLight::FixedUpdate() {
    const bool isOn = Get<bool>("isOn"), isBlinking = Get<bool>("isBlinking");
    const float dt = TimeWarp::fixedDeltaTime();
    if (isBlinking && isOn) {
        currentBlinkTime = f32store(fx(currentBlinkTime) - fx(dt));
        if (currentBlinkTime <= 0.0f) {
            Blink(blinkState);
            currentBlinkTime = Get<float>("blinkRate");
        }
    }
    if (HighLogic::LoadedSceneIsEditor) {
        if (Get<bool>("isOn")) MaterialColorOf(lightMeshRenderer, kEmissive, lightColor);
        return;
    }
    if (!isStarted) return;
    currentTime = f32store(fx(currentTime) + fx(dt));
    const float brighten = Get<float>("lightBrightenSpeed"), dim = Get<float>("lightDimSpeed");
    const bool castLight = Get<bool>("castLight");
    const Color white{1.0f, 1.0f, 1.0f, 1.0f};
    const auto fade = [this, brighten, dim, dt] {
        const float speed = currentLight < targetLight ? brighten : dim;
        currentLight = Mathf::Lerp(currentLight, targetLight, f32store(fx(speed) * fx(dt)));
    };
    if (Get<bool>("isOn") && (!isBlinking || !blinkState)) {
        if (Get<bool>("useResources")) {
            std::string status = Get<std::string>("status");
            const double fraction = resHandler.UpdateModuleResourceInputs(status, 1.0, 0.99, false, false, true);
            Set<std::string>("status", status);
            resourceFraction = f32store(fraction);
            if (resourceFraction >= 0.99f) {
                if (status != "Nominal") {
                    Set<std::string>("status", "Nominal");
                    Set<std::string>("displayStatus", Localizer::Format("#autoLOC_219034"));
                }
            } else {
                SetLightState(false);
            }
            resourceFraction = ApplyIntensityAdjustments(resourceFraction);
        } else {
            resourceFraction = 1.0f;
        }
        if (Get<bool>("useAutoDim") && !isBlinking) {
            const float t = Ratio(currentTime, brighten);
            for (int n : lights) {
                targetLight = resourceFraction;
                fade();
                if (LampState* l = Lamp(n)) l->enabled = castLight, l->intensity = currentLight;
            }
            // (the C# nests this in the loop over the lights; a part model always has one)
            if (t < 1.0f && !lights.empty()) {
                currentColor = Color::Lerp(Color::black(), lightColor, t);
                MaterialColorOf(lightMeshRenderer, kEmissive, currentColor);
                MaterialColorOf(flareRenderer, kTint, Color::Lerp(Color::black(), white, t));
            }
        }
    } else if (Get<bool>("useAutoDim")) {
        for (int n : lights) {
            targetLight = 0.0f;
            fade();
            if (LampState* l = Lamp(n)) l->intensity = currentLight;
        }
        const float t = Ratio(currentTime, brighten);
        if (t < 1.0f) {
            currentColor = Color::Lerp(tempOnLightColor, Color::black(), t);
            MaterialColorOf(lightMeshRenderer, kEmissive, currentColor);
            MaterialColorOf(flareRenderer, kTint, Color::Lerp(white, Color::black(), t));
        }
    }
    if (PartModel* model = Model())
        for (LightStruct& s : lightsList)
            s.FixedUpdateLightsStatus(*model, Get<bool>("isOn"), currentTime, dt, resourceFraction, targetLight, currentLight, brighten, dim, castLight,
                                      lightColor);
}

// ModuleLight.cs:1126
void ModuleLight::SetScalar(float t) {
    if (t > 0.5f) {
        if (!Get<bool>("isOn")) LightsOn();
    } else if (t <= 0.5f && Get<bool>("isOn")) {
        LightsOff();
    }
}

// ModuleLight.cs:1145
void ModuleLight::SetUIWrite(bool state) {
    Set<bool>("uiWriteLock", !state);
    const bool isOn = Get<bool>("isOn");
    Events()["LightsOn"]->active = state && !isOn;
    Events()["LightsOff"]->active = state && isOn;
}

// ModuleLight.cs:1181
float ModuleLight::ApplyIntensityAdjustments(float intensity) const {
    for (const auto& adjust : intensityAdjusters) intensity = adjust(intensity);
    return intensity;
}

// ModuleLight.cs:1190
Color ModuleLight::GetCurrentColor() const { return Color{Get<float>("lightR"), Get<float>("lightG"), Get<float>("lightB")}; }

// ModuleLight.cs:1205
void ModuleLight::OnColorChanged(const Color& color) {
    if (!SameColor(color, Color::black())) {
        Set<float>("lightR", color.r);
        Set<float>("lightG", color.g);
        Set<float>("lightB", color.b);
        lightColor = color;
    }
    UpdateLightColors();
    if (!SameColor(lightColor, Color::black())) tempOnLightColor = lightColor;
    lastColor = lightColor;
    if (Get<bool>("isOn")) {
        const bool lit = Ratio(currentTime, Get<float>("lightBrightenSpeed")) > 1.0f;
        if (lit || HighLogic::LoadedSceneIsEditor) {
            MaterialColorOf(lightMeshRenderer, kEmissive, lightColor);
            MaterialColorOf(flareRenderer, kTint, Color{1.0f, 1.0f, 1.0f, 1.0f});
        }
    }
    if (PartModel* model = Model())
        for (LightStruct& s : lightsList) s.UpdateLightStatusOnEditor(*model, Get<bool>("isOn"), lightColor);
}

// ---- ModuleColorChanger ------------------------------------------------------------------------------------------------------------------------------

// ModuleColorChanger.cs:150
void ModuleColorChanger::OnAwake() {
    PartModule::OnAwake();
    Actions().Bind("ToggleAction", [this](KSPActionParam& p) { ToggleAction(p); });
    Events().Bind("ToggleEvent", BaseEvent::Handler([this] { ToggleEvent(); }));
    BaseAction* a = Actions()["ToggleAction"];
    const int group = Get<EnumValue>("defaultActionGroup").value;
    if (a->actionGroup == static_cast<int64_t>(KSPActionGroup::REPLACEWITHDEFAULT)) a->actionGroup = group;
    if (a->defaultActionGroup == static_cast<int64_t>(KSPActionGroup::REPLACEWITHDEFAULT)) a->defaultActionGroup = group;
    isValid = false;
    for (const char* curve : {"redCurve", "greenCurve", "blueCurve", "alphaCurve"})
        if (IsNull(curve)) Set<FloatCurve>(curve, FloatCurve{});
}

// ModuleColorChanger.cs:181
void ModuleColorChanger::OnLoad(const ConfigNode& node) {
    for (const std::string& v : node.GetValues("includedRenderer")) includedRenderers.push_back(v);
    for (const std::string& v : node.GetValues("excludedRenderer")) excludedRenderers.push_back(v);
    if (!excludedRenderers.empty() && !includedRenderers.empty()) {
        log::Info("[ModuleColorChanger] You can not have both includedRenderer and excludedRenderer. Using excludedRenderer only");
        includedRenderers.clear();
    }
}

void ModuleColorChanger::CopySerializedFrom(const PartModule& from) {
    PartModule::CopySerializedFrom(from);
    if (const auto* c = dynamic_cast<const ModuleColorChanger*>(&from)) {
        includedRenderers = c->includedRenderers;  // public lists, serialized
        excludedRenderers = c->excludedRenderers;
    }
}

// ModuleColorChanger.cs:257
void ModuleColorChanger::OnStart(StartState) {
    BaseEvent* e = Events()["ToggleEvent"];
    BaseAction* a = Actions()["ToggleAction"];
    e->guiActive = Get<bool>("toggleInFlight");
    e->guiActiveEditor = Get<bool>("toggleInEditor");
    e->guiActiveUnfocused = Get<bool>("toggleUnfocused");
    e->unfocusedRange = Get<float>("unfocusedRange");
    const std::string name = Get<std::string>("toggleName");
    e->SetGuiName(name);
    a->SetGuiName(name);
    a->active = Get<bool>("toggleAction");
}

// ModuleColorChanger.cs:270
void ModuleColorChanger::Start() {
    isValid = !(IsNull("shaderProperty") || Get<std::string>("shaderProperty").empty());
    currentRateState = Get<bool>("animState") ? 1.0f : 0.0f;
    renderers.clear();
    Part* p = AsPart(part);
    PartModel* model = p != nullptr && LightingEnvironment::modelOf ? LightingEnvironment::modelOf(*p) : nullptr;
    if (model != nullptr && model->Valid())
        for (int n : model->ModelNodes())  // part.FindModelComponents<Renderer>()
            if (model->HasRenderer(n)) renderers.push_back(n);
    if (renderers.empty()) {
        // (the C# is invalid without renderers; without a model the state ramps on and nothing is written)
        if (model != nullptr && model->Valid()) isValid = false;
    } else {
        if (Get<bool>("useMaterialsList")) ProcessMaterialsList(*model);
        EditRenderers(*model);
    }
    SetEventName();
}

// ModuleColorChanger.cs:198
void ModuleColorChanger::EditRenderers(PartModel& model) {
    const auto drop = [&](const std::vector<std::string>& names, bool whenListed) {
        for (size_t count = renderers.size(); count-- > 0;) {
            const bool listed = std::find(names.begin(), names.end(), model.Rig().At(renderers[count]).name) != names.end();
            if (listed == whenListed) renderers.erase(renderers.begin() + static_cast<std::ptrdiff_t>(count));
        }
    };
    if (!excludedRenderers.empty()) drop(excludedRenderers, true);
    if (!includedRenderers.empty()) drop(includedRenderers, false);
}

// ModuleColorChanger.cs:227
void ModuleColorChanger::ProcessMaterialsList(PartModel& model) {
    std::vector<std::string> array;
    const std::string list = Get<std::string>("materialsNames");
    for (size_t from = 0;;) {
        const size_t comma = list.find(',', from);
        array.push_back(list.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
        if (comma == std::string::npos) break;
        from = comma + 1;
    }
    for (size_t count = renderers.size(); count-- > 0;) {
        bool flag = false;
        for (const std::string& m : model.MaterialNames(renderers[count]))
            for (const std::string& n : array)
                if (m.find(n) != std::string::npos) flag = true;
        if (!flag) renderers.erase(renderers.begin() + static_cast<std::ptrdiff_t>(count));
    }
}

// ModuleColorChanger.cs:126
void ModuleColorChanger::ToggleEvent() {
    Set<bool>("animState", !Get<bool>("animState"));
    if (!Get<bool>("useRate")) SetState(Get<bool>("animState"));
    SetEventName();
}

// ModuleColorChanger.cs:137
void ModuleColorChanger::ToggleAction(KSPActionParam& param) {
    Set<bool>("animState",
              param.type != 0 && (param.type != static_cast<int>(KSPActionType::Toggle) || Get<bool>("animState")));
    ToggleEvent();
}

// ModuleColorChanger.cs:298
void ModuleColorChanger::FixedUpdate() {
    if (!Get<bool>("useRate") || !isValid) return;
    const float step = f32store(fx(Get<float>("animRate")) * fx(TimeWarp::fixedDeltaTime()));
    if (Get<bool>("animState")) {
        if (currentRateState < 1.0f) currentRateState = f32store(fx(currentRateState) + fx(step));
        if (currentRateState > 1.0f) currentRateState = 1.0f;
    } else {
        if (currentRateState > 0.0f) currentRateState = f32store(fx(currentRateState) - fx(step));
        if (currentRateState < 0.0f) currentRateState = 0.0f;
    }
}

// ModuleColorChanger.cs:328 (the editor's `base.part.frozen` is not modelled: a part held by the cursor keeps updating)
void ModuleColorChanger::Update() {
    if (Get<bool>("useRate") && isValid) SetState(currentRateState);
}

// ModuleColorChanger.cs:336
void ModuleColorChanger::SetState(bool val) {
    currentRateState = val ? 1.0f : 0.0f;
    SetState(currentRateState);
}

// ModuleColorChanger.cs:342
void ModuleColorChanger::SetState(float val) {
    if (!isValid) return;
    if (Get<bool>("alphaOnly")) {
        color.r = Get<float>("redColor");
        color.g = Get<float>("greenColor");
        color.b = Get<float>("blueColor");
    } else {
        color.r = Get<FloatCurve>("redCurve").Evaluate(val);
        color.g = Get<FloatCurve>("greenCurve").Evaluate(val);
        color.b = Get<FloatCurve>("blueCurve").Evaluate(val);
    }
    color.a = Get<FloatCurve>("alphaCurve").Evaluate(val);
    UpdateColor();
}

// ModuleColorChanger.cs:363
void ModuleColorChanger::SetState(const Color& val) {
    if (!isValid) return;
    color = val;
    UpdateColor();
}

// ModuleColorChanger.cs:372 (part.mpb on every renderer)
void ModuleColorChanger::UpdateColor() {
    Part* p = AsPart(part);
    PartModel* model = p != nullptr && LightingEnvironment::modelOf ? LightingEnvironment::modelOf(*p) : nullptr;
    if (model == nullptr) return;
    const std::string property = Get<std::string>("shaderProperty");
    for (int n : renderers) model->Visuals().SetColor(n, true, property, color);
}

// ModuleColorChanger.cs:389
void ModuleColorChanger::SetEventName() {
    const char* field = Get<bool>("animState") ? "eventOffName" : "eventOnName";
    if (!IsNull(field) && !Get<std::string>(field).empty()) Events()["ToggleEvent"]->SetGuiName(Get<std::string>(field));
}

// ModuleColorChanger.cs:404
void ModuleColorChanger::SetScalar(float t) {
    if (!Get<bool>("useRate")) {
        t = Mathf::Clamp01(t);
        currentRateState = 0.0f;
        Set<bool>("animState", false);
    } else {
        Set<bool>("animState", t >= 0.5f);
    }
    SetState(t);
    SetEventName();
}

// ModuleColorChanger.cs:428
void ModuleColorChanger::SetUIWrite(bool state) {
    BaseEvent* e = Events()["ToggleEvent"];
    e->guiActive = Get<bool>("toggleInFlight") && state;
    e->guiActiveEditor = Get<bool>("toggleInEditor") && state;
    e->guiActiveUnfocused = Get<bool>("toggleUnfocused") && state;
    Actions()["ToggleAction"]->active = Get<bool>("toggleAction") && state;
}

// ---- ModuleStatusLight -------------------------------------------------------------------------------------------------------------------------------

PartModel* ModuleStatusLight::Model() const {
    Part* p = AsPart(part);
    if (p == nullptr || !LightingEnvironment::modelOf) return nullptr;
    PartModel* m = LightingEnvironment::modelOf(*p);
    return m != nullptr && m->Valid() ? m : nullptr;
}

// ModuleStatusLight.cs:30
void ModuleStatusLight::OnStart(StartState) {
    PartModel* model = Model();
    Part* p = AsPart(part);
    const auto text = [this](const char* f) { return IsNull(f) ? std::string() : Get<std::string>(f); };
    lightObj = lightMat = -1;
    if (model != nullptr) {
        const std::string obj = text("lightObjName");
        if (!obj.empty()) {
            for (int n : model->ModelNodes())
                if (model->Rig().At(n).name == obj && model->Lamp(n) != nullptr) {
                    lightObj = n;
                    break;
                }
            if (lightObj < 0) log::Error("[ModuleStatusLight]: No Light object called " + obj + " found in " + p->gameObjectName + "!");
        }
        const std::string mesh = text("lightMeshRendererName");
        if (!mesh.empty()) {
            lightMat = model->FindMeshRenderer(mesh);
            if (lightMat < 0) log::Error("[ModuleStatusLight]: No MeshRenderer object called " + mesh + " found in " + p->gameObjectName + "!");
        }
    }
    const std::string on = text("colorOn"), off = text("colorOff");
    if (!on.empty() && on[0] == '#') cOn = FromHtml(on);
    if (!off.empty() && off[0] == '#') cOff = FromHtml(off);
    SetStatus(false);
}

// ModuleStatusLight.cs:67
void ModuleStatusLight::OnInventoryModeDisable() {
    PartModel* model = Model();
    if (model == nullptr) return;
    if (LampState* l = model->Lamp(lightObj)) l->enabled = false;
}

// ModuleStatusLight.cs:83
void ModuleStatusLight::SetStatus(bool status) {
    if (PartModel* model = Model()) {
        if (LampState* l = model->Lamp(lightObj)) {
            l->color = status ? cOn : cOff;
            l->controlled = true;
            l->on = status;
        }
        if (lightMat >= 0) model->Visuals().SetColor(lightMat, false, Get<std::string>("lightMatPropertyName"), status ? cOn : cOff);
    }
    isOn = status;
}

namespace detail {
void RegisterLightingModules() {
    ModuleFactory::Register("ModuleLight", [](const ModuleClassInfo& c) { return std::static_pointer_cast<PartModule>(std::make_shared<ModuleLight>(c)); });
    ModuleFactory::Register("ModuleColorChanger",
                            [](const ModuleClassInfo& c) { return std::static_pointer_cast<PartModule>(std::make_shared<ModuleColorChanger>(c)); });
    ModuleFactory::Register("ModuleStatusLight",
                            [](const ModuleClassInfo& c) { return std::static_pointer_cast<PartModule>(std::make_shared<ModuleStatusLight>(c)); });
}
}  // namespace detail

}  // namespace ksp
