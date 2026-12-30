// WP-48a: lights, colour changers and status lamps.
//   ModuleLight.cs, LightStruct.cs, ModuleColorChanger.cs, ModuleStatusLight.cs
// KSPFields live in the FieldStore (schema generated from the decompile). The Unity objects they write (Light components, material
// colours) are ksp::PartModel::Visuals() of the part, answered by `LightingEnvironment::modelOf` (PartModelHost::Install sets it).
// Without a model (the GameData mirror's .mu stubs, a unit test) the modules keep their state, events and electricity use and write
// nothing: KSP always has a model, so this is not a rule of the game. Not ported: GetInfo, the colour picker's window.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ksp/events/event_data.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/resources/resource_types.hpp"
#include "ksp/unity/color.hpp"
#include "ksp/wheels/wheel_modules.hpp"

namespace ksp {

class Part;
class PartResourceDefinition;

struct LightingEnvironment {
    static inline std::function<PartModel*(Part&)> modelOf;
};

// LightStruct.cs: a LIGHT node of a ModuleLight (no stock part has one)
struct LightStruct {
    std::string lightName, flareRendererName = "Flare";
    float lightR = 0.0f, lightG = 0.0f, lightB = 0.0f;
    int lightNode = -1;  // the Light's GameObject
    int flareRenderer = -1;
    int lightMeshRenderer = -1;  // never assigned in the C#
    Color currentColor;
    bool disableLightColorPicker = false;
    void Load(const ConfigNode& node);                              // LightStruct.cs:50
    void FindLightComponents(PartModel& model, bool disableColorPicker);  // LightStruct.cs:59
    void FixedUpdateLightsStatus(PartModel& model, bool isOn, float time, float fdt, float resourceFraction, float targetLight,
                                 float currentLight, float lightBrightenSpeed, float lightDimSpeed, bool castLight,
                                 const Color& lightColor);          // LightStruct.cs:77
    void UpdateLightStatusOnEditor(PartModel& model, bool isOn, const Color& lightColor);  // LightStruct.cs:131
};

class ModuleLight : public PartModule, public IResourceConsumer, public IScalarModule, public IWheelFlareLight {  // ModuleLight.cs:6
public:
    using PartModule::PartModule;
    void OnAwake() override;                                        // :647
    void OnStart(StartState state) override;                        // :673
    void OnLoad(const ConfigNode& node) override;                   // :908
    void OnInventoryModeDisable() override;                         // :800
    void CopySerializedFrom(const PartModule& from) override;
    void FixedUpdate();                                             // :989

    void ToggleLightAction(KSPActionType action);                   // :258
    void ToggleLights();                                            // :297
    void LightsOff();                                               // :310
    void LightsOn();                                                // :324
    void SetLightState(bool state, bool isCounterPart = false);     // :364
    void SetLightState(bool state, const Color& originalLightColor, bool isCounterPart);  // :369
    void UpdateLightColors();                                       // :444
    void ToggleBlink();                                             // :515
    void BlinkLightOn();                                            // :528
    void BlinkLightOff();                                           // :542
    void SetBlinkState(bool state);                                 // :555
    void SetFlareColor(const Color& c) override;                    // :980
    void OnColorChanged(const Color& color);                        // :1204
    Color GetCurrentColor() const;                                  // :1189
    void SetScalar(float t) override;                               // :1133

    bool IsOn() const override { return Get<bool>("isOn"); }
    std::string ScalarModuleID() const override { return Get<std::string>("moduleID"); }
    float GetScalar() const override { return Get<bool>("isOn") ? 1.0f : 0.0f; }
    bool CanMove() const override { return !Get<bool>("useResources") || resourceFraction > 0.5f; }
    void SetUIRead(bool) override {}
    void SetUIWrite(bool state) override;                           // :1151
    bool IsMoving() override { return false; }
    events::EventData<float, float>* OnMoving() override { return &onMove_; }
    events::EventData<float>* OnStop() override { return &onStop_; }
    IScalarModule* AsScalarModule() override { return this; }
    std::vector<const PartResourceDefinition*> GetConsumedResources() override { return consumedResources; }

    // AdjusterLightBase.ApplyIntensityAdjustment (:21) of the mission's adjusters on this module, in the order they were added
    std::vector<std::function<float(float)>> intensityAdjusters;

    // ---- the state the C# keeps in private members (read by tests)
    std::vector<int> lights;  // rig nodes of the Light components (List<Light>)
    std::vector<float> brightnessLevels;
    std::vector<LightStruct> lightsList;
    int movementTransform = -1, movementTransformPitch = -1, movementTransformRotate = -1;
    int lightMeshRenderer = -1, flareRenderer = -1;
    bool isStarted = false, blinkState = false;
    float currentLight = 0.0f, targetLight = 0.0f, resourceFraction = 0.0f;
    float currentBlinkTime = 0.0f, currentTime = 0.0f, lastBlinkRate = 0.0f;
    Color lightColor, lastColor, defaultColor, currentColor;
    Color tempOnLightColor{1.0f, 1.0f, 1.0f, 1.0f};  // Color.white

private:
    PartModel* Model() const;
    LampState* Lamp(int node) const;
    void MaterialColorOf(int node, const char* property, const Color& c) const;
    void Blink(bool state);                                         // :587
    void ProcessLightEditorScene(bool state);                       // :647
    void ModifyLightVector();                                       // :456
    void ModifyCurrentBlinkTime();                                  // :502
    void LightVarsModified();                                       // :873
    void SetRotationLimits();                                       // :843
    void SetPitchLimits();                                          // :849
    void SetBlinkRateLimits();                                      // :855
    void SetLimits(const char* valueFieldName, float minValue, float maxValue);  // :861
    void GetAnims();                                                // :949
    float ApplyIntensityAdjustments(float intensity) const;         // :1180

    std::vector<const PartResourceDefinition*> consumedResources;
    bool listLoaded_ = false;  // lightsList != null
    events::EventData<float, float> onMove_{"OnMove"};
    events::EventData<float> onStop_{"OnStop"};
};

class ModuleColorChanger : public PartModule, public IScalarModule {  // ModuleColorChanger.cs:6
public:
    using PartModule::PartModule;
    void OnAwake() override;                                        // :145
    void OnLoad(const ConfigNode& node) override;                   // :185
    void OnStart(StartState state) override;                        // :277
    void CopySerializedFrom(const PartModule& from) override;
    void Start();                                                   // :289
    void FixedUpdate();                                             // :298
    void Update();                                                  // :328

    void ToggleEvent();                                             // :122
    void ToggleAction(KSPActionParam& param);                       // :132
    void SetState(bool val);                                        // :336
    void SetState(float val);                                       // :342
    void SetState(const Color& val);                                // :366
    void SetScalar(float t) override;                               // :404

    float CurrentRateState() const { return currentRateState; }
    std::string ScalarModuleID() const override { return Get<std::string>("moduleID"); }
    float GetScalar() const override { return !Get<bool>("useRate") ? (Get<bool>("animState") ? 1.0f : 0.0f) : currentRateState; }
    bool CanMove() const override { return true; }
    void SetUIRead(bool) override {}
    void SetUIWrite(bool state) override;                           // :428
    bool IsMoving() override { return Get<bool>("useRate") && currentRateState != 0.0f && currentRateState != 1.0f; }
    events::EventData<float, float>* OnMoving() override { return &onMove_; }
    events::EventData<float>* OnStop() override { return &onStop_; }
    IScalarModule* AsScalarModule() override { return this; }

    std::vector<std::string> includedRenderers, excludedRenderers;
    std::vector<int> renderers;  // rig nodes
    float currentRateState = 0.0f;
    Color color;
    bool isValid = false;

private:
    void EditRenderers(PartModel& model);                           // :202
    void ProcessMaterialsList(PartModel& model);                    // :231
    void UpdateColor();                                             // :375
    void SetEventName();                                            // :389
    events::EventData<float, float> onMove_{"OnMove"};
    events::EventData<float> onStop_{"OnStop"};
};

class ModuleStatusLight : public PartModule, public IWheelStatusLight {  // ModuleStatusLight.cs:3
public:
    using PartModule::PartModule;
    void OnStart(StartState state) override;                        // :31
    void OnInventoryModeDisable() override;                         // :67
    void SetStatus(bool status) override;                           // :83
    bool IsOn() const override { return isOn; }

    int lightObj = -1;   // rig node of the Light
    int lightMat = -1;   // rig node of the MeshRenderer whose material is coloured
    Color cOn, cOff;
    bool isOn = false;

private:
    PartModel* Model() const;
};

namespace detail {
void RegisterLightingModules();
}

}  // namespace ksp
