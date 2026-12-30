// WP-50b: the model of KSP's settings screen and of the pause menu's settings (ksp/ui/settings_screen.hpp).
// Rows and their data: core/data/settings_screen.cfg (from KSP_x64_Data/sharedassets3.assets, tools/wp50b/extract_settings_screen.py).
// Defaults: data/settings_defaults_reference.json, read from GameSettings.cs by tools/wp50b/reference_defaults.py.
#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include <nlohmann/json.hpp>

#include "../src/ui/settings_screen_internal.hpp"
#include "input_test_support.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/terrain/pqs_cache.hpp"
#include "ksp/ui/settings_screen.hpp"
#include "test_hygiene.hpp"

using namespace ksp;
using ui::SettingsRowKind;
using ui::SettingsScreen;
namespace fs = std::filesystem;

namespace {

std::string Bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

// a game that is up over the mirror, with a settings.cfg of its own
struct Fixture {
    kspcore_tests::LocalizerScope localizer;
    fs::path dir = kspcore_tests::ProcessScratch() / "wp50b";
    fs::path cfg = dir / "settings.cfg";
    Fixture() {
        fs::create_directories(dir);
        fs::remove(cfg);
        ui::WireTerrainPresets();
        GameSettings::UseSettingsFile(cfg.string(), false);
        GameSettings::AwakeOptions o;
        o.gameRoot = ksp::testing::GameRoot();
        GameSettings::Awake(o);
    }
    ~Fixture() {
        GameSettings::OnDestroy();
        fs::remove_all(dir);
    }
    ui::SettingsScreenOptions Options(bool mini = false) const {
        ui::SettingsScreenOptions o;
        o.mini = mini;
        o.dataDir = KSPCORE_DATA_DIR;
        o.settingsPath = cfg.string();
        o.resolutions = {{800, 600}, {1280, 720}, {1920, 1080}, {1920, 1080}, {2560, 1440}};
        o.screenWidth = 1920;
        o.screenHeight = 1080;
        return o;
    }
};

void ShowAll(SettingsScreen& s) {
    for (size_t i = 0; i < s.Pages().size(); ++i) s.ShowPage(static_cast<int>(i));
}

int Find(const SettingsScreen& s, const std::string& setting, int nth = 0) {
    for (size_t i = 0; i < s.Rows().size(); ++i)
        if (s.Rows()[i].setting == setting && nth-- == 0) return static_cast<int>(i);
    return -1;
}

int FindKind(const SettingsScreen& s, SettingsRowKind kind) {
    for (size_t i = 0; i < s.Rows().size(); ++i)
        if (s.Rows()[i].kind == kind) return static_cast<int>(i);
    return -1;
}

ui::SettingsBindingInput Down(KeyCode k) {
    ui::SettingsBindingInput in;
    in.keysDown = {k};
    in.keysHeld = {k};
    return in;
}

}  // namespace

TEST_CASE("wp50b: every row of the settings screen names a real field and reads as text") {
    Fixture game;
    SettingsScreen s(game.Options());
    CHECK(s.Pages().front().shown);  // the first screen is shown at once
    ShowAll(s);
    int settings = 0;
    std::map<int, int> kinds;
    for (size_t i = 0; i < s.Rows().size(); ++i) {
        const int row = static_cast<int>(i);
        const ui::SettingsRow& r = s.Rows()[i];
        CAPTURE(r.setting);
        CAPTURE(r.titleTag);
        ++kinds[static_cast<int>(r.kind)];
        CHECK(r.initialised);
        // the TrackIR rows name members of TrackIR.Settings; without a device they read false, store nothing and are greyed out
        if (r.kind == SettingsRowKind::TrackIRToggle) CHECK_FALSE(r.enabled);
        else if (!r.setting.empty()) {
            ++settings;
            CHECK(ui::detail::Resolve(r.setting).ok());
        }
        CHECK(s.Title(row).find("#autoLOC") == std::string::npos);
        CHECK(s.ValueText(row).find("#autoLOC") == std::string::npos);
        if (r.kind != SettingsRowKind::LayoutOs && r.kind != SettingsRowKind::LayoutSelect) CHECK_FALSE(s.Title(row).empty());
    }
    std::string counts;
    for (const auto& [kind, n] : kinds) counts += " " + std::to_string(kind) + ":" + std::to_string(n);
    MESSAGE("pages ", s.Pages().size(), ", rows ", s.Rows().size(), ", rows with a setting ", settings, ", by kind", counts);
    for (const auto& p : s.Pages()) {
        std::string line = SettingsScreen::Localize(p.tabTag);
        if (!p.subTabTag.empty()) line += " / " + SettingsScreen::Localize(p.subTabTag);
        MESSAGE(line, " (", p.window, "): ", p.rows.size(), " rows");
    }
}

TEST_CASE("wp50b: the rows of an untouched game show the defaults of GameSettings.cs") {
    Fixture game;
    GameSettings::SetDefaultValues();
    SettingsScreen s(game.Options());
    ShowAll(s);
    std::ifstream f(fs::path(__FILE__).parent_path() / "data" / "settings_defaults_reference.json");
    REQUIRE(f);
    const auto ref = nlohmann::json::parse(f);
    int scalars = 0, keys = 0, left = 0;
    for (size_t i = 0; i < s.Rows().size(); ++i) {
        const int row = static_cast<int>(i);
        const ui::SettingsRow& r = s.Rows()[i];
        CAPTURE(r.setting);
        if (r.setting.empty() || r.control == "SettingsTerrainDetail" || r.control == "SettingsGraphicsResolution") continue;
        if (r.kind == SettingsRowKind::KeyBinding) {
            if (!ref["keys"].contains(r.setting)) {
                ++left;
                continue;
            }
            ++keys;
            REQUIRE(r.key);
            CHECK(r.key->primary.ToString() == ref["keys"][r.setting][0].get<std::string>());
            CHECK(r.key->secondary.ToString() == ref["keys"][r.setting][1].get<std::string>());
            continue;
        }
        if (!ref["scalars"].contains(r.setting)) {
            ++left;
            continue;
        }
        const auto& v = ref["scalars"][r.setting];
        ++scalars;
        if (r.kind == SettingsRowKind::ChoiceButtons || r.kind == SettingsRowKind::ChoiceSlider) {
            // a value the row does not offer shows the first choice
            CHECK(r.integer == v.get<int>());
        } else if (r.kind == SettingsRowKind::BitToggle) {
            CHECK(s.Value(row) == ((v.get<int>() >> r.bitMask) & 1));
        } else if (r.kind == SettingsRowKind::TrackIRToggle) {
            CHECK(s.Value(row) == 0.0);  // no device
        } else if (v.is_boolean()) {
            CHECK(s.Value(row) == (v.get<bool>() ? 1.0 : 0.0));
        } else if (r.kind == SettingsRowKind::Toggle) {
            CHECK(r.integer == v.get<int>());
        } else if (r.kind == SettingsRowKind::IntSlider) {
            CHECK(r.integer == v.get<int>());
        } else {
            // a slider rounds what it reports and keeps the value within its range
            const double want = std::min(std::max(v.get<double>(), static_cast<double>(r.minValue)), static_cast<double>(r.maxValue));
            const double step = r.roundToPlaces > -1 ? std::pow(10.0, -r.roundToPlaces) : 1e-6;
            CHECK(std::abs(s.Value(row) - want) <= step);
        }
    }
    MESSAGE("defaults compared: ", scalars, " values, ", keys, " key bindings; ", left, " rows without a literal default");
    CHECK(scalars > 50);
    CHECK(keys > 80);
}

TEST_CASE("wp50b: settings.cfg is written to the given path and reads back byte for byte") {
    Fixture game;
    const fs::path inRoot = fs::path(ksp::testing::GameRoot()) / "settings.cfg";
    std::string first;
    {
        SettingsScreen s(game.Options());
        ShowAll(s);
        CHECK_FALSE(fs::exists(game.cfg));
        REQUIRE(s.Apply());
        CHECK(s.Changes().size() < 12);  // what the controls round: the values themselves stay
        for (const auto& c : s.Changes()) MESSAGE("changed by applying untouched rows: ", c.name, " = ", c.value);
        first = Bytes(game.cfg);
        REQUIRE(first.size() > 10000);
        CHECK(first.find("TERRAIN") != std::string::npos);
    }
    CHECK_FALSE(fs::exists(inRoot));
    // a new game reads it and writes it again: the same values, but for the trailing blank some of KSP's default strings have
    // ("COLOR_LIGHT_PRESET_2 = ..., 1.0 ", GameSettings.cs), which ConfigNode drops when it reads them
    auto again = [&]() {
        GameSettings::OnDestroy();
        GameSettings::SetDefaultValues();
        PQSCache::PresetList.reset();
        GameSettings::AwakeOptions o;
        o.gameRoot = ksp::testing::GameRoot();
        GameSettings::Awake(o);
        SettingsScreen s(game.Options());
        ShowAll(s);
        REQUIRE(s.Apply());
        CHECK(s.Changes().empty());
        return Bytes(game.cfg);
    };
    std::string trimmed;
    std::istringstream lines(first);
    for (std::string line; std::getline(lines, line);) {
        const bool cr = !line.empty() && line.back() == '\r';
        if (cr) line.pop_back();
        while (!line.empty() && line.back() == ' ' && line.find("= ") + 2 < line.size()) line.pop_back();
        trimmed += line + (cr ? "\r\n" : "\n");
    }
    const std::string second = again();
    CHECK(second == trimmed);
    CHECK(again() == second);
}

TEST_CASE("wp50b: change, apply, revert, cancel and reset") {
    Fixture game;
    GameSettings::MASTER_VOLUME = 0.5f;
    GameSettings::ANTI_ALIASING = 0;
    {
        SettingsScreen s(game.Options());
        ShowAll(s);
        const int volume = Find(s, "MASTER_VOLUME"), ppfx = Find(s, "HIGHLIGHT_FX"), aa = Find(s, "ANTI_ALIASING");
        REQUIRE(volume >= 0);
        REQUIRE(ppfx >= 0);
        REQUIRE(aa >= 0);
        CHECK(s.ValueText(volume) == "50%");
        // highlighting needs anti-aliasing
        CHECK_FALSE(s.Rows()[static_cast<size_t>(ppfx)].enabled);
        CHECK_FALSE(s.Press(ppfx, 1));
        CHECK(s.Press(aa, 1));
        CHECK(s.Rows()[static_cast<size_t>(ppfx)].enabled);
        CHECK(s.ValueText(aa) == "2x");
        CHECK(s.SetValue(volume, 0.254));
        CHECK(s.ValueText(volume) == "25%");
        CHECK(GameSettings::MASTER_VOLUME == 0.5f);  // nothing before apply
        CHECK(s.Revert());
        CHECK(s.ValueText(volume) == "50%");
        CHECK(s.Value(aa) == 0.0);
        CHECK(s.SetValue(volume, 0.8));
        CHECK(s.Cancel());
        CHECK(s.Closed());
        CHECK_FALSE(s.Apply());
        CHECK(GameSettings::MASTER_VOLUME == 0.5f);
        CHECK_FALSE(fs::exists(game.cfg));
    }
    {
        SettingsScreen s(game.Options());
        const int volume = Find(s, "MASTER_VOLUME");
        s.ShowPage(s.Rows()[static_cast<size_t>(volume)].page);
        CHECK(s.SetValue(volume, 0.8));
        CHECK(s.Accept());
        CHECK(s.Closed());
        CHECK(GameSettings::MASTER_VOLUME == 0.8f);
        bool listed = false;
        for (const auto& c : s.Changes())
            if (c.name == "MASTER_VOLUME") listed = c.engine;
        CHECK(listed);
        CHECK(Bytes(game.cfg).find("MASTER_VOLUME = 0.8") != std::string::npos);
    }
    {
        SettingsScreen s(game.Options());
        CHECK(s.Reset());
        CHECK(s.Closed());
        CHECK(GameSettings::MASTER_VOLUME != 0.8f);
        CHECK(Bytes(game.cfg).find("MASTER_VOLUME = 0.8") == std::string::npos);
    }
}

TEST_CASE("wp50b: the binding dialog: a key, clear, the modes, cancel") {
    Fixture game;
    SettingsScreen s(game.Options());
    ShowAll(s);
    const int pitch = Find(s, "PITCH_DOWN");
    REQUIRE(pitch >= 0);
    CHECK(s.ValueText(pitch) == "W");
    REQUIRE(s.BindBegin(pitch, 0));
    CHECK(s.Binding().title == s.Title(pitch) + " (" + SettingsScreen::Localize("#autoLOC_472265") + ")");
    CHECK(s.Binding().modes);
    CHECK_FALSE(s.SetValue(pitch, 1));  // the dialog holds the screen
    CHECK_FALSE(s.Apply());
    CHECK_FALSE(s.BindUpdate(ui::SettingsBindingInput()));
    CHECK(s.BindUpdate(Down(KeyCode::K)));
    CHECK(s.BindCancel());
    CHECK(s.ValueText(pitch) == "W");

    REQUIRE(s.BindBegin(pitch, 0));
    const int before = static_cast<int>(s.Binding().mode);
    CHECK(s.BindToggleMode(InputBindingModes::Staging));
    CHECK(static_cast<int>(s.Binding().mode) == (before ^ 1));
    CHECK(s.BindUpdate(Down(KeyCode::K)));
    CHECK(s.Binding().currentAssignment.find('K') != std::string::npos);
    const InputBindingModes mode = s.Binding().mode;
    CHECK(s.BindAccept());
    CHECK(s.ValueText(pitch) == "K");
    CHECK(s.Rows()[static_cast<size_t>(pitch)].key->switchState == mode);
    CHECK(GameSettings::PITCH_DOWN->primary.ToString() == "W");  // the row's copy until apply

    REQUIRE(s.BindBegin(pitch, 1));
    CHECK(s.BindUpdate(Down(KeyCode::J)));
    CHECK(s.BindAccept());
    CHECK(s.SecondText(pitch) == "J");
    REQUIRE(s.BindBegin(pitch, 1));
    CHECK(s.BindClear());
    CHECK(s.BindAccept());
    CHECK(s.SecondText(pitch) == SettingsScreen::Localize("#autoLOC_6003000"));

    REQUIRE(s.Apply());
    CHECK(GameSettings::PITCH_DOWN->primary.ToString() == "K");
    CHECK(GameSettings::PITCH_DOWN->secondary.ToString() == "None");
    CHECK(Bytes(game.cfg).find("primary = K") != std::string::npos);
}

TEST_CASE("wp50b: the binding dialog: an axis") {
    Fixture game;
    ui::SettingsScreenOptions o = game.Options();
    o.joystickNames = {"Controller (Test Pad)   ", ""};
    SettingsScreen s(o);
    ShowAll(s);
    const int axis = Find(s, "AXIS_PITCH");
    REQUIRE(axis >= 0);
    REQUIRE(s.Rows()[static_cast<size_t>(axis)].kind == SettingsRowKind::AxisBinding);
    CHECK(s.ValueText(axis) == "<");
    REQUIRE(s.BindBegin(axis, 0));
    CHECK(s.Binding().axisType);
    ui::SettingsBindingInput in;
    in.axes = {{"joy1.3", 0.4f}};
    CHECK_FALSE(s.BindUpdate(in));
    in.axes = {{"joy1.3", 0.9f}};
    CHECK(s.BindUpdate(in));
    CHECK_FALSE(s.BindUpdate(in));  // the values it moved to are the new rest
    CHECK(s.BindAccept());
    CHECK(s.ValueText(axis) == "joy1.3");
    CHECK(s.Rows()[static_cast<size_t>(axis)].axis->primary.name == "Joystick 1");
    CHECK(s.SetInverted(axis, 0, true));
    CHECK(s.SetSensitivity(axis, 0, 0.25f));
    CHECK(s.SetDeadzone(axis, 0, 0.1f));
    CHECK(s.DeadzoneText(axis, 0) == "0.10");
    CHECK(s.SensitivityText(axis, 0) == "0.25");
    REQUIRE(s.Apply());
    CHECK(GameSettings::AXIS_PITCH->primary.idTag == "joy1.3");
    CHECK(GameSettings::AXIS_PITCH->primary.inverted);
    CHECK(GameSettings::AXIS_PITCH->primary.deadzone == 0.1f);
    REQUIRE(s.BindBegin(axis, 0));
    CHECK(s.BindClear());
    CHECK(s.BindAccept());
    CHECK(s.ValueText(axis) == "<");
}

TEST_CASE("wp50b: the keyboard layout page, KSP's popups and its backwards first step") {
    Fixture game;
    SettingsScreen::ResetStatics();
    SettingsScreen s(game.Options());
    ShowAll(s);
    const int select = FindKind(s, SettingsRowKind::LayoutSelect), apply = FindKind(s, SettingsRowKind::LayoutApply);
    const int os = FindKind(s, SettingsRowKind::LayoutOs), pitch = Find(s, "PITCH_DOWN");
    REQUIRE(select >= 0);
    REQUIRE(apply >= 0);
    CHECK_FALSE(s.ValueText(os).empty());
    const std::string start = s.ValueText(select);
    const double index = s.Value(select);
    const int count = GameSettings::layoutConfigNodes.Count();
    CHECK(s.Press(select, 1));
    CHECK(s.Popup() == ui::SettingsPopup::LayoutChange);
    CHECK_FALSE(s.Apply());
    CHECK(s.PopupAnswer(false));
    CHECK(s.ValueText(select) == start);
    CHECK(s.Press(select, 1));
    CHECK(s.PopupAnswer(true));
    CHECK(s.Value(select) == static_cast<double>((static_cast<int>(index) + count - 1) % count));  // sic: backwards
    CHECK(s.Press(select, 1));  // and no more popup
    CHECK(s.Popup() == ui::SettingsPopup::None);
    CHECK(s.ValueText(select) == start);
    // choose the French layout: its keys reach the rows only through "apply layout"
    for (int i = 0; i < count && s.ValueText(select).find("AZERTY") == std::string::npos; ++i) s.Press(select, 1);
    MESSAGE("layout chosen: ", s.ValueText(select));
    const std::string w = s.ValueText(pitch);
    CHECK(s.Press(apply, 1));
    CHECK(s.Popup() == ui::SettingsPopup::LayoutRebind);
    CHECK(s.PopupText().find("AZERTY") != std::string::npos);
    CHECK(s.PopupAnswer(true));
    REQUIRE(s.Apply());
    CHECK(GameSettings::CURRENT_LAYOUT_SETTINGS == "Azerty.cfg");
    MESSAGE("pitch down was ", w, ", now ", s.ValueText(pitch), ", binding ", GameSettings::PITCH_DOWN->primary.ToString());
    CHECK(Bytes(game.cfg).find("CURRENT_LAYOUT_SETTINGS = Azerty.cfg") != std::string::npos);
    SettingsScreen::ResetStatics();
}

TEST_CASE("wp50b: the pause menu's settings") {
    Fixture game;
    GameSettings::MASTER_VOLUME = 1.0f;
    GameSettings::UI_SCALE = 1.0f;
    ui::SettingsScreenOptions o = game.Options(true);
    {
        SettingsScreen s(o);
        const size_t plain = s.Rows().size();
        o.inFlight = true;
        SettingsScreen f(o);
        MESSAGE("mini rows ", plain, ", in flight ", f.Rows().size());
        CHECK(f.Rows().size() > plain);
        for (size_t i = 0; i < f.Rows().size(); ++i) {
            const int row = static_cast<int>(i);
            CAPTURE(f.Rows()[i].setting);
            CHECK(f.Title(row).find("#autoLOC") == std::string::npos);
            CHECK(f.ValueText(row).find("#autoLOC") == std::string::npos);
            CHECK_FALSE(f.Title(row).empty());
            if (!f.Rows()[i].setting.empty()) CHECK(ui::detail::Resolve(f.Rows()[i].setting).ok());
        }
        CHECK_FALSE(f.Revert());
        CHECK_FALSE(f.Reset());
    }
    SettingsScreen s(o);
    const int volume = Find(s, "MASTER_VOLUME"), scale = Find(s, "UI_SCALE"), aa = Find(s, "ANTI_ALIASING");
    REQUIRE(volume >= 0);
    CHECK(s.ValueText(volume) == "100%");
    CHECK(s.SetValue(volume, 0.3));
    CHECK(s.ValueText(volume) == "30%");
    CHECK(s.SetValue(scale, 14.4));
    CHECK(s.Value(scale) == 14.0);
    CHECK_FALSE(s.Highlighted(scale));
    CHECK(s.SetValue(scale, 20));
    CHECK(s.Highlighted(scale));  // above width / 1000
    CHECK(s.Press(aa, 1));
    CHECK(GameSettings::MASTER_VOLUME == 1.0f);
    CHECK(s.Apply());
    CHECK_FALSE(s.Closed());
    CHECK(GameSettings::MASTER_VOLUME == 0.3f);
    CHECK(GameSettings::UI_SCALE == 2.0f);
    CHECK(fs::exists(game.cfg));
    CHECK(s.Accept());
    CHECK(s.Closed());
}
