// WP-50b: the binding dialog, SettingsInputBinding (KSP/UI/Screens/Settings/Controls/SettingsInputBinding.cs).
#include <algorithm>

#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/utf16.hpp"
#include "ksp/input/extended_input.hpp"
#include "ksp/input/input_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/ui/settings_screen.hpp"
#include "settings_screen_internal.hpp"

namespace ksp::ui {

namespace {

constexpr int kDeviceCount = 11;  // SettingsInputBinding.deviceCount / axisCount
constexpr int kAxisCount = 20;

// UnityEngine.Input for one frame of the dialog: the keys, axes and typed characters the shell reports
class BindDevice final : public IInputDevice {
public:
    explicit BindDevice(const SettingsBindingInput& in) : in_(in) {}
    bool GetKey(KeyCode key) const override { return Has(in_.keysHeld, key) || Has(in_.keysDown, key); }
    bool GetKeyDown(KeyCode key) const override { return Has(in_.keysDown, key); }
    bool GetKeyUp(KeyCode) const override { return false; }
    float GetAxis(const std::string& name) const override {
        for (const auto& a : in_.axes)
            if (a.first == name) return a.second;
        return 0.0f;
    }
    bool GetMouseButton(int) const override { return false; }
    bool GetMouseButtonDown(int) const override { return false; }
    bool GetMouseButtonUp(int) const override { return false; }
    Vector3f mousePosition() const override { return Vector3f(0.0f, 0.0f, 0.0f); }
    std::u16string inputString() const override { return in_.inputString; }
    std::vector<std::string> GetJoystickNames() const override { return {}; }

private:
    static bool Has(const std::vector<KeyCode>& keys, KeyCode key) { return std::find(keys.begin(), keys.end(), key) != keys.end(); }
    const SettingsBindingInput& in_;
};

std::string Format(const char* tag, const std::string& argument) {
    if (KSP::Localization::Localizer::Instance() == nullptr) return argument;
    return KSP::Localization::Localizer::Format(tag, {argument});
}

std::string Axis(int device, int axis) { return "joy" + std::to_string(device) + "." + std::to_string(axis); }

class NamedDevice final : public IInputDevice {
public:
    explicit NamedDevice(const std::vector<std::string>& names) : names_(names) {}
    bool GetKey(KeyCode) const override { return false; }
    bool GetKeyDown(KeyCode) const override { return false; }
    bool GetKeyUp(KeyCode) const override { return false; }
    float GetAxis(const std::string&) const override { return 0.0f; }
    bool GetMouseButton(int) const override { return false; }
    bool GetMouseButtonDown(int) const override { return false; }
    bool GetMouseButtonUp(int) const override { return false; }
    Vector3f mousePosition() const override { return Vector3f(0.0f, 0.0f, 0.0f); }
    std::u16string inputString() const override { return {}; }
    std::vector<std::string> GetJoystickNames() const override { return names_; }

private:
    const std::vector<std::string>& names_;
};

}  // namespace

// GameSettings.INPUT_DEVICES over the shell's joysticks: an axis binding finds its device there by name when it is loaded
void detail::ListJoysticks(const std::vector<std::string>& names) {
    if (names.empty() || !GameSettings::INPUT_DEVICES) return;
    const NamedDevice device(names);
    const IInputDevice* before = InputEnvironment::device;
    InputEnvironment::device = &device;
    GameSettings::INPUT_DEVICES->InitializeDevices();
    InputEnvironment::device = before;
}

// SettingsInputKey.OnClickPrimary / SettingsInputAxis.OnClickPrimary -> SettingsInput.OnBindingRequest(Modes) -> the dialog's Start
// (KSP/UI/Screens/Settings/Controls/SettingsInputBinding.cs:85; SetupKey :125, SetupAxis :201)
bool SettingsScreen::BindBegin(int row, int variant) {
    if (Blocked() || !Valid(row) || variant < 0 || variant > 1) return false;
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    const SettingsPage& page = pages_[static_cast<size_t>(r.page)];
    // only SettingsInput listens to the click: the key rows of the 6-DOF window open nothing
    if (!r.initialised || page.window != "SettingsInput") return false;
    SettingsBindingDialog d;
    d.row = row;
    d.secondary = variant == 1;
    d.axisType = r.kind == SettingsRowKind::AxisBinding;
    d.modes = page.sections[static_cast<size_t>(r.section)].useModes;
    d.bindingName = Localize(r.titleTag);
    d.title = d.bindingName + " (" + Localize(d.secondary ? "#autoLOC_900751" : "#autoLOC_472265") + ")";
    if (r.kind == SettingsRowKind::KeyBinding && r.key) {
        // SetupKey: the dialog edits a copy
        ConfigNode node;
        r.key->Save(node);
        d.key = std::make_shared<ksp::KeyBinding>();
        d.key->Load(node);
        d.targetKey = r.key;
        d.mode = d.secondary ? d.key->switchStateSecondary : d.key->switchState;
        const std::string current = KeyMapped((d.secondary ? d.key->secondary : d.key->primary).ToString());
        d.currentAssignment = Format(d.secondary ? "#autoLOC_472329" : "#autoLOC_472324", current == "None" ? "" : current);
        d.description = Format("#autoLOC_472332", d.bindingName);
    } else if (d.axisType && r.axis) {
        ConfigNode node;
        r.axis->Save(node);
        d.axis = std::make_shared<ksp::AxisBinding>();
        d.axis->Load(node);
        d.targetAxis = r.axis;
        d.initialAxisValues.assign(kDeviceCount * kAxisCount, 0.0f);  // what Input.GetAxis reads when nothing moves
        d.joynames = options_.joystickNames;
        for (size_t i = 0; i < d.joynames.size(); ++i)
            d.joynames[i] = !d.joynames[i].empty() ? InputDevices::TrimDeviceName(d.joynames[i]) : "Joystick " + std::to_string(i);
        const AxisBinding_Single& a = d.secondary ? d.axis->secondary : d.axis->primary;
        d.currentAssignment = Format(d.secondary ? "#autoLOC_472396" : "#autoLOC_472391", a.idTag == "None" ? "" : a.idTag);
        d.mode = a.switchState;
        d.description = Format("#autoLOC_148446", d.bindingName);
    } else {
        return false;
    }
    d.active = true;
    binding_ = std::move(d);
    ExtendedInput::Reset();
    return true;
}

// OnModeStaging / OnModeDockingTranslation / OnModeDockingRotation
bool SettingsScreen::BindToggleMode(InputBindingModes mode) {
    if (!binding_.active || !binding_.modes) return false;
    if (mode != InputBindingModes::Staging && mode != InputBindingModes::Docking_Translation && mode != InputBindingModes::Docking_Rotation)
        return false;
    const int bits = static_cast<int>(binding_.mode), bit = static_cast<int>(mode);
    binding_.mode = static_cast<InputBindingModes>((bits & bit) != 0 ? bits & ~bit : bits | bit);
    return true;
}

namespace {
void SetKey(SettingsBindingDialog& d, const KeyCodeExtended& key, const std::string& shown) {
    if (d.secondary) {
        d.key->secondary = key;
        d.key->switchStateSecondary = d.mode;
        d.currentAssignment = Format("#autoLOC_472347", shown == "None" ? "" : shown);
    } else {
        d.key->primary = key;
        d.key->switchState = d.mode;
        d.currentAssignment = Format("#autoLOC_472341", shown == "None" ? "" : shown);
    }
}

void SetAxis(SettingsBindingDialog& d, const std::string& id, const std::string& name, int axisIdx, int deviceIdx,
             const SettingsBindingInput* input) {
    AxisBinding_Single& a = d.secondary ? d.axis->secondary : d.axis->primary;
    a.idTag = id;
    a.name = name;
    a.title = axisIdx != -1 && KSP::Localization::Localizer::Instance() != nullptr
                  ? KSP::Localization::Localizer::Format("#autoLOC_6001495", {name, std::to_string(axisIdx)})
                  : name;
    a.deviceIdx = deviceIdx;
    a.axisIdx = axisIdx;
    a.switchState = d.mode;
    d.currentAssignment = Format("#autoLOC_472347", a.idTag);
    // ResetAxisValues
    if (input != nullptr) {
        const BindDevice device(*input);
        for (int i = 0; i < static_cast<int>(d.initialAxisValues.size()); ++i)
            d.initialAxisValues[static_cast<size_t>(i)] = device.GetAxis(Axis(i / kAxisCount, i % kAxisCount));
    }
}
}  // namespace

// SettingsInputBinding.Update (KSP/UI/Screens/Settings/Controls/SettingsInputBinding.cs:317), then ExtendedInput.LateUpdate
bool SettingsScreen::BindUpdate(const SettingsBindingInput& input) {
    if (!binding_.active) return false;
    bool changed = false;
    const BindDevice device(input);
    const IInputDevice* before = InputEnvironment::device;
    InputEnvironment::device = &device;
    if (binding_.axisType) {
        for (int i = 0; i < kDeviceCount; ++i)
            for (int j = 0; j < kAxisCount; ++j) {
                const float moved = f32store(fx(device.GetAxis(Axis(i, j))) - fx(binding_.initialAxisValues[static_cast<size_t>(i * kAxisCount + j)]));
                // an axis of a joystick without a name: the C# indexes past its name array and the frame ends there
                if (dotnet::Math::Abs(static_cast<double>(moved)) > 0.5 && i < static_cast<int>(binding_.joynames.size())) {
                    SetAxis(binding_, Axis(i, j), binding_.joynames[static_cast<size_t>(i)], j, i, &input);
                    changed = true;
                }
            }
    } else {
        KeyCodeExtended key;
        if (ExtendedInput::DetectKeyDown(&InputSettings::keyValues(), key)) {
            SetKey(binding_, key, KeyMapped(key.ToString()));
            changed = true;
        }
    }
    ExtendedInput().LateUpdate();
    InputEnvironment::device = before;
    return changed;
}

bool SettingsScreen::BindClear() {
    if (!binding_.active) return false;
    if (binding_.axisType) SetAxis(binding_, "None", "None", -1, -1, nullptr);
    else SetKey(binding_, KeyCodeExtended(), KeyMapped("None"));
    return true;
}

bool SettingsScreen::BindAccept() {
    if (!binding_.active) return false;
    ConfigNode node;
    if (binding_.axisType) {
        (binding_.secondary ? binding_.axis->secondary : binding_.axis->primary).switchState = binding_.mode;
        binding_.axis->Save(node);
        binding_.targetAxis->Load(node);
    } else {
        if (binding_.secondary) binding_.key->switchStateSecondary = binding_.mode;
        else binding_.key->switchState = binding_.mode;
        binding_.key->Save(node);
        binding_.targetKey->Load(node);
    }
    binding_ = SettingsBindingDialog();
    // SettingsInput.OnBindingRequestFinished: the rows of the input window write their sliders again
    for (SettingsRow& r : rows_)
        if (r.kind == SettingsRowKind::AxisBinding && r.initialised && r.axis && pages_[static_cast<size_t>(r.page)].window == "SettingsInput")
            AxisUpdated(r);
    return true;
}

bool SettingsScreen::BindCancel() {
    if (!binding_.active) return false;
    binding_ = SettingsBindingDialog();
    return true;
}

}  // namespace ksp::ui
