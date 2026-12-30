// WP-50b: the settings screen over the C ABI (include/kspcore/kspcore_settings_screen.h) on ksp::ui::SettingsScreen.
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "capi_internal.hpp"
#include "kspcore/kspcore_settings_screen.h"
#include "ksp/dotnet/utf16.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/ui/settings_screen.hpp"

using kspcore_capi::Guard;
using ksp::ui::SettingsScreen;

namespace {

// the strings the last answers point at
struct Strings {
    std::string page[3], section, row[9], choice, binding[3], popup, change[2], text[3];
};
Strings& Keep() {
    static thread_local Strings s;
    return s;
}
const char* Put(std::string& slot, std::string value) {
    slot = std::move(value);
    return slot.c_str();
}

SettingsScreen& Screen(kspcore_sim* sim) {
    if (sim == nullptr || !sim->settings) throw std::logic_error("no settings screen is open");
    return *sim->settings;
}

template <class F>
int Call(const char* where, kspcore_sim* sim, F&& f) {
    return Guard(where, 0, [&]() -> int { return f(Screen(sim)) ? 1 : 0; });
}

// copies what fits the caller's version of the struct
template <class T>
void Out(T* out, T& value) {
    if (out == nullptr || out->struct_size < sizeof(uint32_t)) throw std::invalid_argument("out struct has no struct_size");
    const size_t n = out->struct_size < sizeof(T) ? out->struct_size : sizeof(T);
    value.struct_size = out->struct_size;
    std::memcpy(out, &value, n);
}

const ksp::ui::SettingsPage& Page(SettingsScreen& s, uint32_t page) {
    if (page >= s.Pages().size()) throw std::out_of_range("no such page");
    return s.Pages()[page];
}

int Row(SettingsScreen& s, uint32_t row) {
    if (row >= s.Rows().size()) throw std::out_of_range("no such row");
    return static_cast<int>(row);
}

}  // namespace

extern "C" {

int kspcore_settings_use_file(const char* settings_cfg_path) {
    return Guard("kspcore_settings_use_file", 0, [&]() -> int {
        if (settings_cfg_path == nullptr || settings_cfg_path[0] == '\0') throw std::invalid_argument("path is empty");
        ksp::ui::WireTerrainPresets();
        ksp::GameSettings::UseSettingsFile(settings_cfg_path, true);
        return 1;
    });
}

int kspcore_settings_screen_open(kspcore_sim* sim, const kspcore_settings_screen_params* params) {
    return Guard("kspcore_settings_screen_open", 0, [&]() -> int {
        if (sim == nullptr || params == nullptr) throw std::invalid_argument("sim or params is NULL");
        kspcore_settings_screen_params p{};
        std::memcpy(&p, params, params->struct_size < sizeof p ? params->struct_size : sizeof p);
        if (p.settings_cfg_path == nullptr) throw std::invalid_argument("settings_cfg_path is NULL");
        if (sim->settings && !sim->settings->Closed()) throw std::logic_error("a settings screen is already open");
        if (!sim->host) {
            if (!ksp::host::GameProcess::DatabaseLoaded()) throw std::logic_error("the game database is not loaded");
            sim->host = std::make_unique<ksp::host::GameHost>();
        }
        ksp::ui::SettingsScreenOptions o;
        o.mini = p.kind == KSPCORE_SETTINGS_SCREEN_MINI;
        o.dataDir = p.data_dir != nullptr ? p.data_dir : ksp::host::GameProcess::Config().dataDir;
        o.settingsPath = p.settings_cfg_path;
        for (uint32_t i = 0; p.resolutions != nullptr && i < p.resolution_count; ++i)
            o.resolutions.emplace_back(p.resolutions[2 * i], p.resolutions[2 * i + 1]);
        o.screenWidth = p.screen_width;
        o.screenHeight = p.screen_height;
        o.uiCameraWidth = p.ui_camera_width;
        if (p.locale_name != nullptr) o.localeNativeName = p.locale_name;
        for (uint32_t i = 0; p.joystick_names != nullptr && i < p.joystick_count; ++i)
            o.joystickNames.emplace_back(p.joystick_names[i] != nullptr ? p.joystick_names[i] : "");
        o.inFlight = p.in_flight != 0;
        o.makingHistory = p.making_history != 0;
        sim->settings = std::make_shared<SettingsScreen>(o);
        return 1;
    });
}

int kspcore_settings_screen_close(kspcore_sim* sim) {
    return Guard("kspcore_settings_screen_close", 0, [&]() -> int {
        if (sim == nullptr) throw std::invalid_argument("sim is NULL");
        sim->settings.reset();
        return 1;
    });
}

int kspcore_settings_screen_closed(kspcore_sim* sim) { return sim == nullptr || !sim->settings || sim->settings->Closed() ? 1 : 0; }

uint32_t kspcore_settings_screen_page_count(kspcore_sim* sim) {
    return Guard("kspcore_settings_screen_page_count", 0u, [&] { return static_cast<uint32_t>(Screen(sim).Pages().size()); });
}

int kspcore_settings_screen_page_get(kspcore_sim* sim, uint32_t page, kspcore_settings_page* out) {
    return Call("kspcore_settings_screen_page_get", sim, [&](SettingsScreen& s) {
        const ksp::ui::SettingsPage& p = Page(s, page);
        Strings& k = Keep();
        kspcore_settings_page v{};
        v.tab = p.tab;
        v.sub_tab = p.subTab;
        v.tab_title = Put(k.page[0], SettingsScreen::Localize(p.tabTag));
        v.sub_tab_title = Put(k.page[1], SettingsScreen::Localize(p.subTabTag));
        v.window = Put(k.page[2], p.window);
        v.columns = p.columns;
        v.section_count = static_cast<int32_t>(p.sections.size());
        v.row_count = static_cast<int32_t>(p.rows.size());
        v.shown = p.shown ? 1 : 0;
        Out(out, v);
        return true;
    });
}

int kspcore_settings_screen_page_show(kspcore_sim* sim, uint32_t page) {
    return Call("kspcore_settings_screen_page_show", sim, [&](SettingsScreen& s) {
        Page(s, page);
        s.ShowPage(static_cast<int>(page));
        return true;
    });
}

int kspcore_settings_screen_section_get(kspcore_sim* sim, uint32_t page, uint32_t section, kspcore_settings_section* out) {
    return Call("kspcore_settings_screen_section_get", sim, [&](SettingsScreen& s) {
        const ksp::ui::SettingsPage& p = Page(s, page);
        if (section >= p.sections.size()) throw std::out_of_range("no such section");
        kspcore_settings_section v{};
        v.title = Put(Keep().section, SettingsScreen::Localize(p.sections[section].titleTag));
        v.column = p.sections[section].column;
        v.use_modes = p.sections[section].useModes ? 1 : 0;
        Out(out, v);
        return true;
    });
}

int32_t kspcore_settings_screen_page_row(kspcore_sim* sim, uint32_t page, uint32_t i) {
    return Guard("kspcore_settings_screen_page_row", -1, [&]() -> int32_t {
        const ksp::ui::SettingsPage& p = Page(Screen(sim), page);
        return i < p.rows.size() ? p.rows[i] : -1;
    });
}

uint32_t kspcore_settings_screen_row_count(kspcore_sim* sim) {
    return Guard("kspcore_settings_screen_row_count", 0u, [&] { return static_cast<uint32_t>(Screen(sim).Rows().size()); });
}

int kspcore_settings_screen_row_get(kspcore_sim* sim, uint32_t row, kspcore_settings_row* out) {
    return Call("kspcore_settings_screen_row_get", sim, [&](SettingsScreen& s) {
        const int i = Row(s, row);
        const ksp::ui::SettingsRow& r = s.Rows()[row];
        Strings& k = Keep();
        kspcore_settings_row v{};
        v.kind = static_cast<int32_t>(r.kind);
        v.page = r.page;
        v.section = r.section;
        v.column = r.column;
        v.title = Put(k.row[0], s.Title(i));
        v.title_tag = Put(k.row[1], r.titleTag);
        v.setting = Put(k.row[2], r.setting);
        v.value_text = Put(k.row[3], s.ValueText(i));
        v.second_text = Put(k.row[4], s.SecondText(i));
        v.value = s.Value(i);
        s.SliderRange(i, v.min, v.max, v.step);
        v.choice_count = s.ChoiceCount(i);
        v.enabled = r.enabled ? 1 : 0;
        v.initialised = r.initialised ? 1 : 0;
        v.highlighted = s.Highlighted(i) ? 1 : 0;
        for (int n = 0; n < 2; ++n) {
            v.inverted[n] = s.Inverted(i, n) ? 1 : 0;
            v.sensitivity[n] = s.Sensitivity(i, n);
            v.deadzone[n] = s.Deadzone(i, n);
            v.sensitivity_text[n] = Put(k.row[5 + n], s.SensitivityText(i, n));
            v.deadzone_text[n] = Put(k.row[7 + n], s.DeadzoneText(i, n));
        }
        v.color = r.color.c_str();
        v.font_size = r.fontSize;
        Out(out, v);
        return true;
    });
}

const char* kspcore_settings_screen_choice_text(kspcore_sim* sim, uint32_t row, int32_t choice) {
    return Guard("kspcore_settings_screen_choice_text", static_cast<const char*>(nullptr), [&]() -> const char* {
        SettingsScreen& s = Screen(sim);
        return Put(Keep().choice, s.ChoiceText(Row(s, row), choice));
    });
}

int kspcore_settings_screen_set_value(kspcore_sim* sim, uint32_t row, double value) {
    return Call("kspcore_settings_screen_set_value", sim, [&](SettingsScreen& s) { return s.SetValue(Row(s, row), value); });
}
int kspcore_settings_screen_press(kspcore_sim* sim, uint32_t row, int32_t direction) {
    return Call("kspcore_settings_screen_press", sim, [&](SettingsScreen& s) { return s.Press(Row(s, row), direction); });
}
int kspcore_settings_screen_axis_invert(kspcore_sim* sim, uint32_t row, int32_t variant, int32_t inverted) {
    return Call("kspcore_settings_screen_axis_invert", sim,
                [&](SettingsScreen& s) { return s.SetInverted(Row(s, row), variant, inverted != 0); });
}
int kspcore_settings_screen_axis_sensitivity(kspcore_sim* sim, uint32_t row, int32_t variant, float position) {
    return Call("kspcore_settings_screen_axis_sensitivity", sim,
                [&](SettingsScreen& s) { return s.SetSensitivity(Row(s, row), variant, position); });
}
int kspcore_settings_screen_axis_deadzone(kspcore_sim* sim, uint32_t row, int32_t variant, float position) {
    return Call("kspcore_settings_screen_axis_deadzone", sim,
                [&](SettingsScreen& s) { return s.SetDeadzone(Row(s, row), variant, position); });
}

int kspcore_settings_screen_bind_begin(kspcore_sim* sim, uint32_t row, int32_t variant) {
    return Call("kspcore_settings_screen_bind_begin", sim, [&](SettingsScreen& s) { return s.BindBegin(Row(s, row), variant); });
}

int kspcore_settings_screen_bind_get(kspcore_sim* sim, kspcore_settings_binding* out) {
    return Call("kspcore_settings_screen_bind_get", sim, [&](SettingsScreen& s) {
        const ksp::ui::SettingsBindingDialog& d = s.Binding();
        Strings& k = Keep();
        kspcore_settings_binding v{};
        v.active = d.active ? 1 : 0;
        v.axis_type = d.axisType ? 1 : 0;
        v.secondary = d.secondary ? 1 : 0;
        v.modes_shown = d.modes ? 1 : 0;
        v.mode = static_cast<int32_t>(d.mode);
        v.title = Put(k.binding[0], d.title);
        v.description = Put(k.binding[1], d.description);
        v.current = Put(k.binding[2], d.currentAssignment);
        Out(out, v);
        return true;
    });
}

int kspcore_settings_screen_bind_mode(kspcore_sim* sim, int32_t mode_bit) {
    return Call("kspcore_settings_screen_bind_mode", sim,
                [&](SettingsScreen& s) { return s.BindToggleMode(static_cast<ksp::InputBindingModes>(mode_bit)); });
}

int kspcore_settings_screen_bind_update(kspcore_sim* sim, const kspcore_input_frame* input) {
    return Call("kspcore_settings_screen_bind_update", sim, [&](SettingsScreen& s) {
        if (input == nullptr) throw std::invalid_argument("input is NULL");
        kspcore_input_frame in{};
        std::memcpy(&in, input, input->struct_size < sizeof in ? input->struct_size : sizeof in);
        ksp::ui::SettingsBindingInput b;
        for (uint32_t i = 0; in.keys_down != nullptr && i < in.keys_down_count; ++i)
            b.keysDown.push_back(static_cast<ksp::KeyCode>(in.keys_down[i]));
        for (uint32_t i = 0; in.keys_held != nullptr && i < in.keys_held_count; ++i)
            b.keysHeld.push_back(static_cast<ksp::KeyCode>(in.keys_held[i]));
        for (uint32_t i = 0; in.axes != nullptr && i < in.axis_count; ++i)
            if (in.axes[i].name != nullptr) b.axes.emplace_back(in.axes[i].name, in.axes[i].value);
        if (in.text_utf8 != nullptr) b.inputString = ksp::dotnet::ToUtf16(in.text_utf8);
        return s.BindUpdate(b);
    });
}

int kspcore_settings_screen_bind_clear(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_bind_clear", sim, [](SettingsScreen& s) { return s.BindClear(); });
}
int kspcore_settings_screen_bind_accept(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_bind_accept", sim, [](SettingsScreen& s) { return s.BindAccept(); });
}
int kspcore_settings_screen_bind_cancel(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_bind_cancel", sim, [](SettingsScreen& s) { return s.BindCancel(); });
}

int kspcore_settings_screen_popup(kspcore_sim* sim, const char** text) {
    return Guard("kspcore_settings_screen_popup", 0, [&]() -> int {
        SettingsScreen& s = Screen(sim);
        if (text != nullptr) *text = Put(Keep().popup, s.PopupText());
        return static_cast<int>(s.Popup());
    });
}
int kspcore_settings_screen_popup_answer(kspcore_sim* sim, int32_t yes) {
    return Call("kspcore_settings_screen_popup_answer", sim, [&](SettingsScreen& s) { return s.PopupAnswer(yes != 0); });
}

int kspcore_settings_screen_apply(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_apply", sim, [](SettingsScreen& s) { return s.Apply(); });
}
int kspcore_settings_screen_accept(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_accept", sim, [](SettingsScreen& s) { return s.Accept(); });
}
int kspcore_settings_screen_revert(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_revert", sim, [](SettingsScreen& s) { return s.Revert(); });
}
int kspcore_settings_screen_cancel(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_cancel", sim, [](SettingsScreen& s) { return s.Cancel(); });
}
int kspcore_settings_screen_reset(kspcore_sim* sim) {
    return Call("kspcore_settings_screen_reset", sim, [](SettingsScreen& s) { return s.Reset(); });
}

uint32_t kspcore_settings_screen_change_count(kspcore_sim* sim) {
    return Guard("kspcore_settings_screen_change_count", 0u, [&] { return static_cast<uint32_t>(Screen(sim).Changes().size()); });
}
int kspcore_settings_screen_change_get(kspcore_sim* sim, uint32_t i, kspcore_settings_change* out) {
    return Call("kspcore_settings_screen_change_get", sim, [&](SettingsScreen& s) {
        if (i >= s.Changes().size()) throw std::out_of_range("no such change");
        kspcore_settings_change v{};
        v.name = Put(Keep().change[0], s.Changes()[i].name);
        v.value = Put(Keep().change[1], s.Changes()[i].value);
        v.engine = s.Changes()[i].engine ? 1 : 0;
        Out(out, v);
        return true;
    });
}
uint32_t kspcore_settings_screen_text_count(kspcore_sim* sim) {
    return Guard("kspcore_settings_screen_text_count", 0u, [&] { return static_cast<uint32_t>(Screen(sim).Texts().size()); });
}
int kspcore_settings_screen_text_get(kspcore_sim* sim, uint32_t i, kspcore_settings_text* out) {
    return Call("kspcore_settings_screen_text_get", sim, [&](SettingsScreen& s) {
        const std::vector<SettingsScreen::Text> texts = s.Texts();
        if (i >= texts.size()) throw std::out_of_range("no such text");
        kspcore_settings_text v{};
        v.group = Put(Keep().text[0], texts[i].group);
        v.object = Put(Keep().text[1], texts[i].object);
        v.text = Put(Keep().text[2], texts[i].text);
        Out(out, v);
        return true;
    });
}

}  // extern "C"
