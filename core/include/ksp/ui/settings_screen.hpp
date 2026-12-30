// WP-50b: the model of KSP's two settings screens over GameSettings, for a shell that only draws.
//   MAIN  the main menu's "Settings" (KSP/UI/Screens/Settings/): tabs, screens and rows from core/data/settings_screen.cfg (the
//         prefab data, tools/wp50b/extract_settings_screen.py), each row's value, range and text computed by the port of its
//         control class, the binding dialog, the keyboard layout page, Apply / Accept / Revert / Cancel / Reset.
//   MINI  the pause menu's "Settings" (MiniSettings.cs: volume, video, gameplay; the alarm clock part is left out on purpose).
// A session holds the values the screen shows (KSP's controls hold clones); GameSettings changes only on apply. The rows of a page
// are read from GameSettings when the page is first shown, as a control's Start runs when its window is first active; a page never
// shown writes nothing. The settings file written is the one the caller names (GameSettings::UseSettingsFile), never one of the game
// folder. Unity's uGUI Slider and Toggle are engine code: a slider clamps (and, for whole numbers, rounds) a value and reports it
// only when its position changes.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ksp/config/config_node.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_binding.hpp"
#include "ksp/input/input_device.hpp"

namespace ksp::ui {

enum class SettingsRowKind : int {
    Toggle = 0,          // SettingsBoolToggle / SettingsIntToggle
    BitToggle = 1,       // SettingsBoolToggleBitMask
    PpfxToggle = 2,      // SettingsBoolTogglePPFX (greyed out without anti-aliasing)
    TrackIRToggle = 3,   // SettingsTrackIRBool (greyed out without a TrackIR device)
    FloatSlider = 4,     // SettingsFloatRange
    IntSlider = 5,       // SettingsIntRange
    ChoiceSlider = 6,    // SettingsIntArrayRange and SettingsTerrainDetail: the position is the choice index
    ChoiceButtons = 7,   // SettingsIntArrayButtons and SettingsGraphicsResolution: "<" and ">"
    AxisScale = 8,       // SettingsAxisScale
    Label = 9,           // SettingsLabel
    GroupTitle = 10,     // SettingsInputGroupTitle
    KeyBinding = 11,     // SettingsInputKey
    AxisBinding = 12,    // SettingsInputAxis
    LayoutOs = 13,       // SettingsKeyboardLayoutOs
    LayoutSelect = 14,   // SettingsKeyboardLayoutInput
    LayoutApply = 15,    // SettingsKeyboardLayoutApply
    Button = 16          // the pause menu's "reset UI" buttons
};

struct SettingsRow {
    int page = 0, section = 0, column = 0;
    SettingsRowKind kind = SettingsRowKind::Label;
    std::string control;   // the C# class of the prefab
    std::string titleTag;  // the control's name as the data has it
    std::string setting;   // the GameSettings member path ("" for rows without one)

    // what the prefab / the data give (SettingsSetup.SetupReflectionValues)
    float minValue = 0.0f, maxValue = 1.0f, displayMultiply = 1.0f;
    std::string displayFormat = "F0", displayUnits;
    int roundToPlaces = -1;
    std::vector<int> values;
    std::vector<std::string> strings;
    bool displayString = false;
    std::string onText, offText;
    int bitMask = 0, intEnabled = 1, intDisabled = 0;
    std::string color;  // SettingsLabel
    int fontSize = 14;

    // the session
    bool initialised = false;
    bool enabled = true;
    float number = 0.0f;     // float rows: the value held
    int integer = 0;         // int rows
    bool flag = false;       // bool rows
    float sliderPos = 0.0f;  // the slider's own position
    int index = 0;           // choice rows
    std::shared_ptr<ksp::KeyBinding> key;
    std::shared_ptr<ksp::AxisBinding> axis;
    std::array<float, 2> sensitivityPos{}, deadzonePos{};  // the axis row's four sliders

    // MINI rows: the value lives in the screen's own fields
    std::function<double()> get;
    std::function<void(double)> set;
    std::function<std::string()> text;
    std::function<std::string()> label;
    double step = 0.0;
};

struct SettingsSection {
    std::string titleTag;
    int column = 0;
    bool useModes = false;
};

struct SettingsPage {
    std::string tabTag, subTabTag;  // subTabTag "" when the tab has no sub tabs
    int tab = 0, subTab = -1;
    std::string window;  // the window class
    int columns = 1;
    std::vector<SettingsSection> sections;
    std::vector<int> rows;  // indices into Rows()
    bool shown = false;
};

struct SettingsScreenOptions {
    bool mini = false;
    std::string dataDir;                             // the folder holding settings_screen.cfg (core/data)
    std::string settingsPath;                        // where settings.cfg is written
    std::vector<std::pair<int, int>> resolutions;    // Screen.resolutions, width x height, in the engine's order
    int screenWidth = 0, screenHeight = 0;           // Screen.width / height (0: not in the list)
    int uiCameraWidth = 0;                           // UIMasterController.uiCamera.pixelWidth (0: screenWidth)
    std::string localeNativeName;                    // CultureInfo.NativeName ("" : KeyboardLayout's LocaleName)
    std::vector<std::string> joystickNames;          // Input.GetJoystickNames()
    bool inFlight = false;                           // the pause menu of a flight scene: the flight UI scales
    bool makingHistory = false;                      // ExpansionsLoader.IsExpansionInstalled("MakingHistory")
};

// the binding dialog (SettingsInputBinding)
struct SettingsBindingDialog {
    bool active = false;
    bool axisType = false;
    bool secondary = false;
    bool modes = false;  // the three mode toggles are shown
    InputBindingModes mode = InputBindingModes::Any;
    std::string bindingName;
    std::string title, description, currentAssignment;  // as shown
    int row = -1;
    std::shared_ptr<ksp::KeyBinding> key;  // the dialog's own copy
    std::shared_ptr<ksp::AxisBinding> axis;
    std::shared_ptr<ksp::KeyBinding> targetKey;  // what Accept writes into
    std::shared_ptr<ksp::AxisBinding> targetAxis;
    std::vector<float> initialAxisValues;
    std::vector<std::string> joynames;
};

enum class SettingsPopup : int { None = 0, LayoutChange = 1, LayoutRebind = 2 };

// one frame of the raw input the binding dialog listens to
struct SettingsBindingInput {
    std::vector<KeyCode> keysDown, keysHeld;
    std::vector<std::pair<std::string, float>> axes;
    std::u16string inputString;
};

struct SettingsChange {
    std::string name;
    std::string value;   // the new value as settings.cfg writes it; "" for a node (a binding)
    bool engine = false;  // GameSettings.ApplySettings / ApplyEngineSettings hands it to the engine
};

class SettingsScreen {
public:
    // Throws std::runtime_error for a missing data file or an empty settings path, and when GameSettings has no instance.
    explicit SettingsScreen(const SettingsScreenOptions& options);
    ~SettingsScreen();
    SettingsScreen(const SettingsScreen&) = delete;
    SettingsScreen& operator=(const SettingsScreen&) = delete;

    const SettingsScreenOptions& Options() const { return options_; }
    const std::vector<SettingsPage>& Pages() const { return pages_; }
    const std::vector<SettingsRow>& Rows() const { return rows_; }
    bool Closed() const { return closed_; }

    void ShowPage(int page);

    // Localizer.Format of a data string (TMP localizes every text it is given), with the dictionary's escapes undone
    static std::string Localize(const std::string& tag);
    std::string Title(int row) const;      // what the player reads on the row (a toggle's value text replaces the title)
    std::string ValueText(int row) const;  // the value label; a key row's primary button; an axis row's primary button
    std::string SecondText(int row) const;  // a key or axis row's secondary button
    std::string SensitivityText(int row, int variant) const;
    std::string DeadzoneText(int row, int variant) const;
    float Sensitivity(int row, int variant) const { return rows_.at(static_cast<size_t>(row)).sensitivityPos.at(static_cast<size_t>(variant)); }
    float Deadzone(int row, int variant) const { return rows_.at(static_cast<size_t>(row)).deadzonePos.at(static_cast<size_t>(variant)); }
    bool Inverted(int row, int variant) const;
    // the value held, as a number: the float, the int, 0 / 1, the choice index
    double Value(int row) const;
    void SliderRange(int row, double& lo, double& hi, double& step) const;
    int ChoiceCount(int row) const;
    std::string ChoiceText(int row, int choice) const;
    bool Highlighted(int row) const;  // the UI scale above the suggested maximum (KSP colours it red)

    // the player's actions; false when the row does not take it (wrong kind, greyed out, a dialog or popup is open)
    bool SetValue(int row, double value);  // drag a slider; 0 / 1 for a toggle
    bool Press(int row, int direction);    // "<" (-1), ">" (+1), a toggle's click, a button
    bool SetInverted(int row, int variant, bool inverted);
    bool SetSensitivity(int row, int variant, float position);
    bool SetDeadzone(int row, int variant, float position);

    // ---- the binding dialog
    bool BindBegin(int row, int variant);  // variant 0 primary, 1 secondary
    const SettingsBindingDialog& Binding() const { return binding_; }
    bool BindToggleMode(InputBindingModes mode);
    bool BindUpdate(const SettingsBindingInput& input);  // true when the frame changed the assignment
    bool BindClear();
    bool BindAccept();
    bool BindCancel();

    // ---- the layout page's popups
    SettingsPopup Popup() const { return popup_; }
    std::string PopupText() const;
    bool PopupAnswer(bool yes);

    // ---- the buttons
    bool Apply();
    bool Accept();  // Apply, then close
    bool Cancel();  // close
    bool Revert();  // MAIN only
    bool Reset();   // MAIN only, the reset popup confirmed: GameSettings.ResetSettings, then close

    // what the last Apply / Accept / Reset changed in GameSettings, against the values before it
    const std::vector<SettingsChange>& Changes() const { return changes_; }

    // the labels of the screen and of its popups: (group, object, localized text)
    struct Text {
        std::string group, object, text;
    };
    std::vector<Text> Texts() const;

    // SettingsKeyboardLayoutInput.layoutChangeWarning is a static of the C# class: it outlives the screen. Tests reset it.
    static void ResetStatics();

private:
    void LoadData();
    void BuildMini();
    void MiniApply();                         // MiniSettings.ApplySettings
    void Initialise(int row);                 // SettingsControlReflection.Start
    void Revert(SettingsRow& r);              // the control's OnRevert
    void ApplyRow(SettingsRow& r);            // the control's OnApply
    void AxisUpdated(SettingsRow& r);         // SettingsInputAxis.ValueUpdated
    bool SliderSet(SettingsRow& r, float x) const;  // UnityEngine.UI.Slider.Set
    void SliderChanged(SettingsRow& r);       // the control's onValueChanged listener
    void ChangeLayout();                      // SettingsKeyboardLayoutInput.ChangeLayout
    void StepLayout(int direction);           // its OnNext / OnPrev
    void GetResolutions(SettingsRow& r);
    std::string KeyMapped(const std::string& key) const;  // SettingsScreen.GetKeyLayoutMap
    void Snapshot();
    void Changed();
    bool Blocked() const { return closed_ || binding_.active || popup_ != SettingsPopup::None; }
    bool Valid(int row) const;

    SettingsScreenOptions options_;
    ConfigNode::NodePtr data_;
    std::vector<SettingsPage> pages_;
    std::vector<SettingsRow> rows_;
    SettingsBindingDialog binding_;
    SettingsPopup popup_ = SettingsPopup::None;
    int popupDirection_ = 0;
    bool closed_ = false;

    // the keyboard layout state: SettingsScreen.keysMapConfig and SettingsKeyboardLayoutInput
    ConfigNode::NodePtr keysMap_;
    std::vector<std::string> layoutNames_;
    int currentLayout_ = 0;
    std::string selectedLayout_;
    ConfigNode::NodePtr layoutConfig_;
    bool layoutStarted_ = false;

    ConfigNode::NodePtr before_;
    std::vector<SettingsChange> changes_;

    struct Mini;
    std::shared_ptr<Mini> mini_;  // shared: complete only in mini_settings.cpp
};

// GameSettings.host's preset hooks over PQSCache (GameSettings.cs writes and reads the TERRAIN node through it); only where unset
void WireTerrainPresets();

}  // namespace ksp::ui
