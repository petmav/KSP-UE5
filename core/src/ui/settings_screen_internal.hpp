// WP-50b: what settings_screen.cpp, settings_screen_binding.cpp and mini_settings.cpp share. Not installed.
#pragma once

#include <memory>
#include <string>

#include "ksp/input/game_settings.hpp"
#include "ksp/ui/settings_screen.hpp"

namespace ksp::ui::detail {

// AccessorBase.Create over typeof(GameSettings) (AccessorBase.cs:76): a static field, or "NAME[i].member" of an AxisKeyBindingList.
// The member is looked up at each use: ResetSettings and a loaded file replace the objects.
struct SettingRef {
    const SettingsField* field = nullptr;
    std::shared_ptr<KeyBinding>* key = nullptr;
    std::shared_ptr<AxisBinding>* axis = nullptr;
    bool ok() const { return field != nullptr || key != nullptr || axis != nullptr; }
    bool isBool() const { return field != nullptr && field->kind == SettingsField::Kind::Bool; }
    bool isInt() const { return field != nullptr && field->kind == SettingsField::Kind::Int; }
    bool isFloat() const { return field != nullptr && field->kind == SettingsField::Kind::Float; }
    bool& Bool() const { return *static_cast<bool*>(field->address); }
    int& Int() const { return *static_cast<int*>(field->address); }
    float& Float() const { return *static_cast<float*>(field->address); }
};
SettingRef Resolve(const std::string& path);

// UnityEngine.Mathf on Mono
float MathfRound(float v);
float MathfClamp(float v, float lo, float hi);
float MathfInverseLerp(float a, float b, float v);
float MathfLerp(float a, float b, float t);

// float.ToString(format) for the formats the screens use: "F0" "F1" "F2" "0" "0.0" "P0" "0%" (culture "en", HighLogic.cs:125)
std::string FormatFloat(float v, const std::string& format);

void ListJoysticks(const std::vector<std::string>& names);

}  // namespace ksp::ui::detail
