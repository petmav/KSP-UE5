// WP-50b: SettingsScreen (KSP/UI/Screens/Settings/) and the controls under it. See ksp/ui/settings_screen.hpp.
#include "ksp/ui/settings_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/input_binding.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/terrain/pqs_cache.hpp"
#include "settings_screen_internal.hpp"

namespace ksp::ui {

namespace detail {

SettingRef Resolve(const std::string& path) {
    SettingRef r;
    const size_t bracket = path.find('[');
    const std::string name = path.substr(0, bracket);
    const SettingsField* field = nullptr;
    for (const SettingsField& f : GameSettings::Fields())
        if (name == f.name) field = &f;
    if (field == nullptr) return r;
    if (bracket == std::string::npos) {
        switch (field->kind) {
            case SettingsField::Kind::KeyBinding: r.key = static_cast<std::shared_ptr<KeyBinding>*>(field->address); break;
            case SettingsField::Kind::AxisBinding: r.axis = static_cast<std::shared_ptr<AxisBinding>*>(field->address); break;
            default: r.field = field; break;
        }
        return r;
    }
    const size_t close = path.find(']', bracket);
    if (field->kind != SettingsField::Kind::AxisKeyBindingList || close == std::string::npos || close + 2 > path.size() || path[close + 1] != '.')
        return r;
    auto& list = *static_cast<std::shared_ptr<AxisKeyBindingList>*>(field->address);
    const int index = std::atoi(path.substr(bracket + 1, close - bracket - 1).c_str());
    if (!list || index < 0 || index >= list->Length()) return r;
    AxisKeyBinding& item = (*list)[index];
    const std::string member = path.substr(close + 2);
    if (member == "plusKeyBinding") r.key = &item.plusKeyBinding;
    else if (member == "minusKeyBinding") r.key = &item.minusKeyBinding;
    else if (member == "axisBinding") r.axis = &item.axisBinding;
    return r;
}

float MathfRound(float v) { return f32store(dotnet::Math::Round(fx(v))); }
float MathfClamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
float MathfInverseLerp(float a, float b, float v) {
    if (a != b) return MathfClamp(f32store((fx(v) - fx(a)) / (fx(b) - fx(a))), 0.0f, 1.0f);
    return 0.0f;
}
float MathfLerp(float a, float b, float t) { return f32store(fx(a) + (fx(b) - fx(a)) * fx(MathfClamp(t, 0.0f, 1.0f))); }

std::string FormatFloat(float v, const std::string& format) {
    if (format == "P0" || format == "0%") {
        // the percent formats keep two decimals of the fraction: print those and drop the point
        std::string s = dotnet::FormatSingleF(v, 2);
        const bool negative = !s.empty() && s[0] == '-';
        std::string digits;
        for (char c : s)
            if (c >= '0' && c <= '9') digits += c;
        const size_t first = digits.find_first_not_of('0');
        digits = first == std::string::npos ? "0" : digits.substr(first);
        return (negative && digits != "0" ? "-" : "") + digits + "%";
    }
    int decimals = 0;
    if (format == "F1" || format == "0.0") decimals = 1;
    else if (format == "F2") decimals = 2;
    return dotnet::FormatSingleF(v, decimals);
}

}  // namespace detail

using detail::FormatFloat;
using detail::MathfClamp;
using detail::MathfRound;
using detail::Resolve;
using detail::SettingRef;

namespace {

std::string ReplaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
    return s;
}

std::string NodeValue(const ConfigNode& node, const char* name, const std::string& fallback = std::string()) {
    const auto v = node.GetValue(name);
    return v ? *v : fallback;
}

int IntValue(const ConfigNode& node, const char* name, int fallback) {
    const auto v = node.GetValue(name);
    if (!v || v->empty()) return fallback;
    char* end = nullptr;
    const long n = std::strtol(v->c_str(), &end, 10);
    return *end == '\0' ? static_cast<int>(n) : fallback;
}

std::vector<std::string> Split(const std::string& s) {
    std::vector<std::string> out;
    size_t from = 0;
    while (true) {
        const size_t comma = s.find(',', from);
        out.push_back(s.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
        if (comma == std::string::npos) return out;
        from = comma + 1;
    }
}

// SettingsSetup.StringToIntArray (SettingsSetup.cs:177): an entry that does not parse is 0
std::vector<int> IntArray(const std::string& s) {
    std::vector<int> out;
    for (const std::string& t : Split(s)) {
        char* end = nullptr;
        const long n = std::strtol(t.c_str(), &end, 10);
        out.push_back(!t.empty() && *end == '\0' ? static_cast<int>(n) : 0);
    }
    return out;
}

// float.TryParse / bool.TryParse with the SettingsValue default (ReflectedSettingsWindow.cs:228)
float FloatOr(const std::string& s, float fallback) {
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    return !s.empty() && *end == '\0' ? v : fallback;
}
bool BoolOr(const std::string& s, bool fallback) {
    std::string low = s;
    for (char& c : low)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (low == "true") return true;
    if (low == "false") return false;
    return fallback;
}

SettingsRowKind KindOf(const std::string& control) {
    static const std::pair<const char*, SettingsRowKind> kinds[] = {
        {"SettingsBoolToggle", SettingsRowKind::Toggle},
        {"SettingsIntToggle", SettingsRowKind::Toggle},
        {"SettingsBoolToggleBitMask", SettingsRowKind::BitToggle},
        {"SettingsBoolTogglePPFX", SettingsRowKind::PpfxToggle},
        {"SettingsTrackIRBool", SettingsRowKind::TrackIRToggle},
        {"SettingsFloatRange", SettingsRowKind::FloatSlider},
        {"SettingsIntRange", SettingsRowKind::IntSlider},
        {"SettingsIntArrayRange", SettingsRowKind::ChoiceSlider},
        {"SettingsTerrainDetail", SettingsRowKind::ChoiceSlider},
        {"SettingsIntArrayButtons", SettingsRowKind::ChoiceButtons},
        {"SettingsGraphicsResolution", SettingsRowKind::ChoiceButtons},
        {"SettingsAxisScale", SettingsRowKind::AxisScale},
        {"SettingsLabel", SettingsRowKind::Label},
        {"SettingsInputGroupTitle", SettingsRowKind::GroupTitle},
        {"SettingsInputKey", SettingsRowKind::KeyBinding},
        {"SettingsInputAxis", SettingsRowKind::AxisBinding},
        {"SettingsKeyboardLayoutOs", SettingsRowKind::LayoutOs},
        {"SettingsKeyboardLayoutInput", SettingsRowKind::LayoutSelect},
        {"SettingsKeyboardLayoutApply", SettingsRowKind::LayoutApply}};
    for (const auto& [name, kind] : kinds)
        if (control == name) return kind;
    throw std::runtime_error("settings_screen.cfg: unknown control " + control);
}

const char* const kEngineSettings[] = {  // what GameSettings.ApplySettings and ApplyEngineSettings hand to the engine
    "QUALITY_PRESET", "ANTI_ALIASING", "TEXTURE_QUALITY", "SYNC_VBL", "LIGHT_QUALITY", "SHADOWS_QUALITY", "PHYSICS_FRAME_DT_LIMIT",
    "SCREEN_RESOLUTION_WIDTH", "SCREEN_RESOLUTION_HEIGHT", "FULLSCREEN", "UI_SCALE", "UI_SCALE_APPS", "MASTER_VOLUME", "HIGHLIGHT_FX",
    "SIMULATE_IN_BACKGROUND", "FRAMERATE_LIMIT", "TERRAIN"};

void Serialise(const ConfigNode& node, std::string& out) {
    for (const ConfigNode::Value& v : node.values()) out += v.name + "=" + v.value + "\n";
    for (const auto& child : node.nodes()) {
        out += child->name + "{\n";
        Serialise(*child, out);
        out += "}\n";
    }
}

bool g_layoutChangeWarning = false;  // SettingsKeyboardLayoutInput.layoutChangeWarning (static)

}  // namespace

void WireTerrainPresets() {
    if (!GameSettings::host.savePresetList) GameSettings::host.savePresetList = [](ConfigNode& n) { PQSCache::SavePresetList(n); };
    if (!GameSettings::host.loadPresetList)
        GameSettings::host.loadPresetList = [](const ConfigNode& n) { PQSCache::LoadPresetList(n, nullptr); };
    if (!GameSettings::host.createDefaultPresetList)
        GameSettings::host.createDefaultPresetList = [] { PQSCache::CreateDefaultPresetList(); };
}

void SettingsScreen::ResetStatics() { g_layoutChangeWarning = false; }

std::string SettingsScreen::Localize(const std::string& tag) {
    std::string s = ReplaceAll(tag, "\\n", "\n");
    if (KSP::Localization::Localizer::Instance() != nullptr && !s.empty()) s = KSP::Localization::Localizer::Format(s);
    s = ReplaceAll(std::move(s), "\xEF\xBD\xA2", "{");  // the dictionary's brace escapes (Localizer.cs:489)
    return ReplaceAll(std::move(s), "\xEF\xBD\xA3", "}");
}

SettingsScreen::SettingsScreen(const SettingsScreenOptions& options) : options_(options) {
    if (!GameSettings::Ready()) throw std::runtime_error("GameSettings has no instance (no game is up)");
    if (options_.settingsPath.empty()) throw std::runtime_error("no path for settings.cfg");
    GameSettings::UseSettingsFile(options_.settingsPath, false);
    WireTerrainPresets();
    // PQSCache.PresetList: what settings.cfg's TERRAIN node holds and the terrain detail row chooses from
    if (!PQSCache::PresetList) PQSCache::CreateDefaultPresetList();
    LoadData();
    detail::ListJoysticks(options_.joystickNames);
    // SettingsScreen.Start (SettingsScreen.cs:88): the key names of the current layout
    const std::string layout =
        GameSettings::CURRENT_LAYOUT_SETTINGS.empty() ? GameSettings::DetectKeyboardLayout() : GameSettings::CURRENT_LAYOUT_SETTINGS;
    if (GameSettings::layoutConfigNodes.ContainsKey(layout)) keysMap_ = GameSettings::layoutConfigNodes.At(layout);
    if (options_.mini) BuildMini();
    else if (!pages_.empty()) ShowPage(0);
}

void SettingsScreen::LoadData() {
    const std::string path = options_.dataDir + "/settings_screen.cfg";
    ConfigNode::NodePtr root = ConfigNode::Load(path);
    if (!root || !root->HasNode("SETTINGS_SCREEN")) throw std::runtime_error("cannot read " + path);
    data_ = root;
    const ConfigNode& screen = *data_->GetNode("SETTINGS_SCREEN");
    if (options_.mini) return;

    // SettingsPlatform.IsPlatform (a Windows player) and SettingsExpansion.IsExpansion (SettingsExpansion.cs:14)
    auto platform = [](const ConfigNode& n, const char* name) { return (IntValue(n, name, -1) & 1) != 0; };
    auto expansion = [this](const ConfigNode& n, const char* name) {
        const int e = IntValue(n, name, -1);
        if (e == -1) return true;
        if (e == 0) return !options_.makingHistory;
        return options_.makingHistory && (e & 2) != 0;
    };

    auto addPage = [&](const ConfigNode& page, const std::string& tabTag, const std::string& subTag, int tab, int subTab) {
        if (!platform(page, "windowPlatform") || !expansion(page, "windowExpansion")) return;
        SettingsPage p;
        p.tabTag = tabTag;
        p.subTabTag = subTag;
        p.tab = tab;
        p.subTab = subTab;
        p.window = NodeValue(page, "window");
        p.columns = IntValue(page, "columns", 1);
        const bool reflected = p.window.rfind("ReflectedSettingsWindow", 0) == 0;
        for (const auto& s : page.GetNodes("SECTION")) {
            if (!platform(*s, "platform") || !expansion(*s, "expansion")) continue;
            std::vector<const ConfigNode*> controls;
            for (const auto& c : s->GetNodes("CONTROL"))
                if (platform(*c, "platform") && expansion(*c, "expansion")) controls.push_back(c);
            if (reflected && controls.empty()) continue;
            SettingsSection section;
            section.titleTag = NodeValue(*s, "title");
            // SettingsTemplateDualLayouts.GetLayoutFlipFlop: the screens of a two-column window take the columns in turn
            section.column = reflected ? static_cast<int>(p.sections.size()) % p.columns : IntValue(*s, "column", 0);
            section.useModes = IntValue(*s, "useModes", 0) != 0;
            const int sectionIndex = static_cast<int>(p.sections.size());
            p.sections.push_back(section);
            for (const auto& c : controls) {
                SettingsRow r;
                r.page = static_cast<int>(pages_.size());
                r.section = sectionIndex;
                r.column = section.column;
                r.control = NodeValue(*c, "kind");
                r.kind = KindOf(r.control);
                r.titleTag = NodeValue(*c, "title");
                r.setting = NodeValue(*c, "setting");
                if (const auto values = c->GetNodes("VALUES"); !values.empty()) {
                    const ConfigNode& v = *values.front();
                    r.minValue = FloatOr(NodeValue(v, "minValue"), 0.0f);
                    r.maxValue = FloatOr(NodeValue(v, "maxValue"), 1.0f);
                    r.displayMultiply = FloatOr(NodeValue(v, "displayMultiply"), 1.0f);
                    r.displayFormat = NodeValue(v, "displayFormat", "F0");
                    r.displayUnits = NodeValue(v, "displayUnits");
                    r.roundToPlaces = IntValue(v, "roundToPlaces", -1);
                    if (v.HasValue("values")) r.values = IntArray(NodeValue(v, "values"));
                    if (v.HasValue("stringValues")) r.strings = Split(NodeValue(v, "stringValues"));
                    r.displayString = BoolOr(NodeValue(v, "displayStringValue"), false);
                    r.onText = NodeValue(v, "valueEnabled");
                    r.offText = NodeValue(v, "valueDisabled");
                    r.bitMask = IntValue(v, "bitMask", 0);
                    r.intEnabled = IntValue(v, "intEnabled", 1);
                    r.intDisabled = IntValue(v, "intDisabled", 0);
                    r.color = NodeValue(v, "textColor");
                    r.fontSize = IntValue(v, "fontSize", 14);
                    // SettingsAxisScale.isPrimaryAxis: the data holds a tag, which does not parse, so the default (true) stands
                    if (r.kind == SettingsRowKind::AxisScale) r.flag = BoolOr(NodeValue(v, "isPrimaryAxis"), true);
                }
                p.rows.push_back(static_cast<int>(rows_.size()));
                rows_.push_back(std::move(r));
            }
        }
        if (!p.sections.empty()) pages_.push_back(std::move(p));
    };

    int tab = 0;
    for (const auto& t : screen.GetNodes("TAB")) {
        if (!platform(*t, "platform") || !expansion(*t, "expansion")) continue;
        const std::string tabTag = NodeValue(*t, "name");
        const auto subs = t->GetNodes("SUBTAB");
        if (subs.empty()) {
            for (const auto& page : t->GetNodes("PAGE")) addPage(*page, tabTag, "", tab, -1);
        } else {
            int sub = 0;
            for (const auto& s : subs) {
                if (!platform(*s, "platform") || !expansion(*s, "expansion")) continue;
                for (const auto& page : s->GetNodes("PAGE")) addPage(*page, tabTag, NodeValue(*s, "name"), tab, sub);
                ++sub;
            }
        }
        ++tab;
    }
}

void SettingsScreen::ShowPage(int page) {
    if (closed_ || page < 0 || page >= static_cast<int>(pages_.size())) return;
    SettingsPage& p = pages_[static_cast<size_t>(page)];
    if (p.shown) return;
    p.shown = true;
    for (int row : p.rows) Initialise(row);
    // SettingsBoolTogglePPFX.Update / SettingsTrackIRBool: what greys a toggle out
    for (int row : p.rows) {
        SettingsRow& r = rows_[static_cast<size_t>(row)];
        if (r.kind == SettingsRowKind::PpfxToggle) r.enabled = GameSettings::ANTI_ALIASING > 0;
        if (r.kind == SettingsRowKind::TrackIRToggle) r.enabled = false;  // TrackIR is not ported: never a device
    }
}

// SettingsControlReflection.Start (KSP/UI/Screens/Settings/Controls/SettingsControlReflection.cs:31) and the Start of the controls that are not
// reflected: OnStart, the accessor, OnRevert
void SettingsScreen::Initialise(int row) {
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.initialised) return;
    r.initialised = true;
    // OnStart: a new slider stands at 0 and takes its range
    r.sliderPos = MathfClamp(0.0f, r.minValue, r.maxValue);
    if (r.kind == SettingsRowKind::IntSlider) r.sliderPos = MathfRound(r.sliderPos);
    if (r.control == "SettingsIntArrayRange" || r.control == "SettingsIntArrayButtons" || r.control == "SettingsTerrainDetail") {
        if (r.displayString && r.strings.size() != r.values.size()) {
            std::vector<std::string> split = r.strings.empty() ? std::vector<std::string>() : Split(Localize(r.strings.front()));
            if (!r.strings.empty() && split.size() == r.values.size()) r.strings = std::move(split);
            else r.displayString = false;
        }
    }
    if (r.control == "SettingsTerrainDetail") {
        // SettingsTerrainDetail.Start: the preset in use; a later Revert does not read it again
        r.index = PQSCache::PresetList ? PQSCache::PresetList->presetIndex : 0;
        r.sliderPos = static_cast<float>(r.index);
        return;
    }
    if (r.kind == SettingsRowKind::LayoutSelect) {
        layoutStarted_ = true;
        layoutNames_.clear();
        for (const auto& kv : GameSettings::layoutConfigNodes) layoutNames_.push_back(kv.first);
    }
    Revert(r);
}

bool SettingsScreen::SliderSet(SettingsRow& r, float x) const {
    float lo = r.minValue, hi = r.maxValue;
    bool whole = r.kind == SettingsRowKind::IntSlider;
    if (r.kind == SettingsRowKind::ChoiceSlider) {
        lo = 0.0f;
        hi = static_cast<float>(ChoiceCount(static_cast<int>(&r - rows_.data())) - 1);
        whole = true;
    }
    float v = MathfClamp(x, lo, hi);
    if (whole) v = MathfRound(v);
    if (r.sliderPos == v) return false;
    r.sliderPos = v;
    return true;
}

// the slider's listener of SettingsFloatRange / IntRange / IntArrayRange / AxisScale
// (SliderValueChange, line 40 of KSP/UI/Screens/Settings/Controls/SettingsAxisScale.cs)
void SettingsScreen::SliderChanged(SettingsRow& r) {
    float v = r.sliderPos;
    if ((r.kind == SettingsRowKind::FloatSlider || r.kind == SettingsRowKind::AxisScale) && r.roundToPlaces > -1) {
        if (r.roundToPlaces != 0) {
            const float scale = f32store(dotnet::Math::Pow(10.0, static_cast<double>(r.roundToPlaces)));
            v = f32store(fx(MathfRound(f32store(fx(v) * fx(scale)))) / fx(scale));
        } else {
            v = MathfRound(v);
        }
    }
    switch (r.kind) {
        case SettingsRowKind::FloatSlider:
        case SettingsRowKind::AxisScale: r.number = v; break;
        case SettingsRowKind::IntSlider: r.integer = static_cast<int>(dotnet::Math::Floor(static_cast<double>(v))); break;
        case SettingsRowKind::ChoiceSlider:
            r.index = static_cast<int>(dotnet::Math::Round(static_cast<double>(v)));
            if (r.control != "SettingsTerrainDetail") r.integer = r.values.at(static_cast<size_t>(r.index));
            break;
        default: break;
    }
}

// the OnRevert of each control class (SettingsControlReflection.GetValue, ValueInitialized, ValueUpdated)
void SettingsScreen::Revert(SettingsRow& r) {
    const SettingRef ref = r.setting.empty() ? SettingRef() : Resolve(r.setting);
    switch (r.kind) {
        case SettingsRowKind::Toggle:
            if (r.control == "SettingsIntToggle") {
                if (ref.isInt()) r.integer = ref.Int();
                r.flag = r.integer == r.intEnabled;
            } else if (ref.isBool()) {
                r.flag = ref.Bool();
            }
            break;
        case SettingsRowKind::BitToggle:
            if (ref.isInt()) {
                r.integer = ref.Int();
                r.flag = (r.integer & (1 << r.bitMask)) != 0;
            }
            break;
        case SettingsRowKind::PpfxToggle:
            if (ref.isBool()) r.flag = ref.Bool();
            break;
        case SettingsRowKind::TrackIRToggle:
            r.flag = false;  // no TrackIR component: SettingsTrackIRBool.GetValue gives false
            break;
        case SettingsRowKind::FloatSlider:
            if (ref.isFloat()) {
                r.number = ref.Float();
                if (SliderSet(r, r.number)) SliderChanged(r);
            }
            break;
        case SettingsRowKind::IntSlider:
            if (ref.isInt()) {
                r.integer = ref.Int();
                if (SliderSet(r, static_cast<float>(r.integer))) SliderChanged(r);
            }
            break;
        case SettingsRowKind::ChoiceSlider:
        case SettingsRowKind::ChoiceButtons:
            if (r.control == "SettingsGraphicsResolution") {
                GetResolutions(r);
            } else if (r.control == "SettingsTerrainDetail") {
                r.sliderPos = static_cast<float>(r.index);  // SettingsTerrainDetail.OnRevert keeps its own value
            } else if (ref.isInt()) {
                r.integer = ref.Int();
                const auto at = std::find(r.values.begin(), r.values.end(), r.integer);
                r.index = at == r.values.end() ? 0 : static_cast<int>(at - r.values.begin());
                if (r.kind == SettingsRowKind::ChoiceSlider && SliderSet(r, static_cast<float>(r.index))) SliderChanged(r);
            }
            break;
        case SettingsRowKind::AxisScale:
            if (ref.axis != nullptr && *ref.axis) {
                r.axis = std::make_shared<ksp::AxisBinding>(**ref.axis);
                r.number = r.flag ? r.axis->primary.scale : r.axis->secondary.scale;
                if (SliderSet(r, r.number)) SliderChanged(r);
            }
            break;
        case SettingsRowKind::KeyBinding: {
            // SettingsInputKey.GetValue (SettingsInputKey.cs:40): the chosen layout's node, else a copy of the setting
            if (layoutConfig_ && layoutConfig_->HasNode(r.setting)) {
                r.key = std::make_shared<ksp::KeyBinding>();
                r.key->Load(*layoutConfig_->GetNodes(r.setting).front());
            } else if (ref.key != nullptr && *ref.key) {
                r.key = std::make_shared<ksp::KeyBinding>(**ref.key);
            }
            break;
        }
        case SettingsRowKind::AxisBinding:
            if (ref.axis != nullptr && *ref.axis) {
                r.axis = std::make_shared<ksp::AxisBinding>(**ref.axis);
                AxisUpdated(r);
            }
            break;
        case SettingsRowKind::LayoutSelect: {
            // SettingsKeyboardLayoutInput.Start / OnRevert
            layoutConfig_ = nullptr;
            if (layoutNames_.empty()) break;
            const std::string layout =
                GameSettings::CURRENT_LAYOUT_SETTINGS.empty() ? GameSettings::DetectKeyboardLayout() : GameSettings::CURRENT_LAYOUT_SETTINGS;
            const auto at = std::find(layoutNames_.begin(), layoutNames_.end(), layout);
            if (at != layoutNames_.end()) currentLayout_ = static_cast<int>(at - layoutNames_.begin());
            ChangeLayout();
            break;
        }
        case SettingsRowKind::LayoutApply: r.enabled = GameSettings::layoutConfigNodes.Count() != 0; break;
        default: break;
    }
}

// SettingsInputAxis.ValueUpdated (KSP/UI/Screens/Settings/Controls/SettingsInputAxis.cs:59): setting a slider to a new position reports it, and the listener writes
// the sensitivity or dead zone that position means back into the binding
void SettingsScreen::AxisUpdated(SettingsRow& r) {
    for (int v = 0; v < 2; ++v) {
        AxisBinding_Single& a = v == 0 ? r.axis->primary : r.axis->secondary;
        const float position =
            f32store(1.0 - fx(detail::MathfInverseLerp(GameSettings::AxisSensitivityMin, GameSettings::AxisSensitivityMax, a.sensitivity)));
        float& sensitivity = r.sensitivityPos[static_cast<size_t>(v)];
        if (const float to = MathfClamp(position, 0.0f, 1.0f); to != sensitivity) {
            sensitivity = to;
            a.sensitivity = detail::MathfLerp(GameSettings::AxisSensitivityMin, GameSettings::AxisSensitivityMax, f32store(1.0 - fx(to)));
        }
        float& deadzone = r.deadzonePos[static_cast<size_t>(v)];
        if (const float to = MathfClamp(a.deadzone, 0.0f, 1.0f); to != deadzone) {
            deadzone = to;
            a.deadzone = to;
        }
    }
}

// SettingsGraphicsResolution.GetAvailableResolutions (KSP/UI/Screens/Settings/Controls/SettingsGraphicsResolution.cs): 960 x 720 and up, each size once; the value is the screen's size
void SettingsScreen::GetResolutions(SettingsRow& r) {
    r.values.clear();
    r.strings.clear();
    std::vector<std::pair<int, int>> list;
    for (const auto& s : options_.resolutions) {
        if (s.first < 960 || s.second < 720) continue;
        if (std::find(list.begin(), list.end(), s) == list.end()) list.push_back(s);
    }
    r.index = -1;
    for (size_t i = 0; i < list.size(); ++i)
        if (r.index < 0 && list[i].first == options_.screenWidth && list[i].second == options_.screenHeight) r.index = static_cast<int>(i);
    for (const auto& s : list) {
        r.values.push_back(s.first);
        r.values.push_back(s.second);
        r.strings.push_back(std::to_string(s.first) + " x " + std::to_string(s.second));
    }
}

// ---- reading ------------------------------------------------------------------------------------------------------------

bool SettingsScreen::Valid(int row) const { return row >= 0 && row < static_cast<int>(rows_.size()); }

std::string SettingsScreen::KeyMapped(const std::string& key) const {
    const ConfigNode* map = keysMap_ ? keysMap_->GetNode("KEY_MAP") : nullptr;
    if (map != nullptr && map->HasValue(key)) return *map->GetValue(key);
    return key;
}

int SettingsScreen::ChoiceCount(int row) const {
    const SettingsRow& r = rows_.at(static_cast<size_t>(row));
    if (r.get) return static_cast<int>(r.strings.size());  // the pause menu's "<" ">" rows
    if (r.control == "SettingsTerrainDetail") return PQSCache::PresetList ? static_cast<int>(PQSCache::PresetList->presets.size()) : 0;
    if (r.control == "SettingsGraphicsResolution") return static_cast<int>(r.strings.size());
    return static_cast<int>(r.values.size());
}

std::string SettingsScreen::ChoiceText(int row, int choice) const {
    const SettingsRow& r = rows_.at(static_cast<size_t>(row));
    if (choice < 0 || choice >= ChoiceCount(row)) return std::string();
    const size_t i = static_cast<size_t>(choice);
    if (r.get) return Localize(r.strings[i]);
    if (r.control == "SettingsGraphicsResolution") return r.strings[i];
    if (r.displayString && i < r.strings.size()) return Localize(r.strings[i]);
    if (r.control == "SettingsTerrainDetail") return PQSCache::PresetList->presets[i].name;
    return std::to_string(r.values[i]);
}

std::string SettingsScreen::ValueText(int row) const {
    if (!Valid(row)) return std::string();
    const SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.text) return r.text();
    if (!r.initialised) return std::string();
    switch (r.kind) {
        case SettingsRowKind::Toggle:
        case SettingsRowKind::PpfxToggle:
        case SettingsRowKind::TrackIRToggle:
            // the controls show a text only when they have one for "enabled"
            if (r.onText.empty()) return std::string();
            return Localize(r.flag ? r.onText : r.offText);
        case SettingsRowKind::FloatSlider:
        case SettingsRowKind::AxisScale:
            return FormatFloat(f32store(fx(r.number) * fx(r.displayMultiply)), r.displayFormat) +
                   r.displayUnits;
        case SettingsRowKind::IntSlider: return std::to_string(r.integer);
        case SettingsRowKind::ChoiceSlider:
            if (r.control == "SettingsTerrainDetail" || r.displayString) return ChoiceText(row, r.index);
            return std::to_string(r.integer);
        case SettingsRowKind::ChoiceButtons:
            if (r.control == "SettingsGraphicsResolution") return r.index < 0 ? Localize("#autoLOC_472671") : ChoiceText(row, r.index);
            return r.displayString ? ChoiceText(row, r.index) : std::to_string(r.integer);
        case SettingsRowKind::KeyBinding: {
            if (!r.key) return std::string();
            const std::string s = r.key->primary.ToString();
            return s == "None" ? Localize("#autoLOC_6003000") : KeyMapped(s);
        }
        case SettingsRowKind::AxisBinding:
            if (!r.axis) return std::string();
            return r.axis->primary.deviceIdx != -1 ? r.axis->primary.idTag : std::string("<");
        case SettingsRowKind::LayoutOs: {
            const KeyboardLayout layout = KeyboardLayout::GetKeyboardLayout();
            const std::string native = options_.localeNativeName.empty() ? layout.LocaleName : options_.localeNativeName;
            if (KSP::Localization::Localizer::Instance() == nullptr) return std::string();
            return KSP::Localization::Localizer::Format("#autoLOC_6001209", {dotnet::EnumToString(layout.Type), native});
        }
        case SettingsRowKind::LayoutSelect: return Localize(layoutNames_.empty() ? std::string("#autoLOC_6001208") : selectedLayout_);
        default: return std::string();
    }
}

std::string SettingsScreen::SecondText(int row) const {
    if (!Valid(row)) return std::string();
    const SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.kind == SettingsRowKind::KeyBinding && r.key) {
        const std::string s = r.key->secondary.ToString();
        return s == "None" ? Localize("#autoLOC_6003000") : KeyMapped(s);
    }
    if (r.kind == SettingsRowKind::AxisBinding && r.axis)
        return r.axis->secondary.deviceIdx != -1 ? r.axis->secondary.idTag : std::string("<");
    return std::string();
}

std::string SettingsScreen::Title(int row) const {
    if (!Valid(row)) return std::string();
    const SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.label) return r.label();
    // a toggle's value label is its title object, so a toggle with value texts shows those instead of its name
    if ((r.kind == SettingsRowKind::Toggle || r.kind == SettingsRowKind::PpfxToggle || r.kind == SettingsRowKind::TrackIRToggle) &&
        r.initialised && !r.onText.empty())
        return Localize(r.flag ? r.onText : r.offText);
    return Localize(r.titleTag);
}

std::string SettingsScreen::SensitivityText(int row, int variant) const {
    if (!Valid(row) || rows_[static_cast<size_t>(row)].kind != SettingsRowKind::AxisBinding || variant < 0 || variant > 1) return std::string();
    return FormatFloat(rows_[static_cast<size_t>(row)].sensitivityPos[static_cast<size_t>(variant)], "F2");
}

std::string SettingsScreen::DeadzoneText(int row, int variant) const {
    if (!Valid(row) || rows_[static_cast<size_t>(row)].kind != SettingsRowKind::AxisBinding || variant < 0 || variant > 1) return std::string();
    const SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (!r.axis) return std::string();
    return FormatFloat((variant == 0 ? r.axis->primary : r.axis->secondary).deadzone, "F2");
}

bool SettingsScreen::Inverted(int row, int variant) const {
    const SettingsRow& r = rows_.at(static_cast<size_t>(row));
    if (r.kind != SettingsRowKind::AxisBinding || !r.axis) return false;
    return (variant == 0 ? r.axis->primary : r.axis->secondary).inverted;
}

double SettingsScreen::Value(int row) const {
    if (!Valid(row)) return 0.0;
    const SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.get) return r.get();
    switch (r.kind) {
        case SettingsRowKind::Toggle:
        case SettingsRowKind::BitToggle:
        case SettingsRowKind::PpfxToggle:
        case SettingsRowKind::TrackIRToggle: return r.flag ? 1.0 : 0.0;
        case SettingsRowKind::FloatSlider:
        case SettingsRowKind::AxisScale: return static_cast<double>(r.number);
        case SettingsRowKind::IntSlider: return r.integer;
        case SettingsRowKind::ChoiceSlider:
        case SettingsRowKind::ChoiceButtons: return r.index;
        case SettingsRowKind::LayoutSelect: return currentLayout_;
        default: return 0.0;
    }
}

void SettingsScreen::SliderRange(int row, double& lo, double& hi, double& step) const {
    const SettingsRow& r = rows_.at(static_cast<size_t>(row));
    lo = static_cast<double>(r.minValue);
    hi = static_cast<double>(r.maxValue);
    step = r.step;
    if (r.get) return;
    if (r.kind == SettingsRowKind::IntSlider) step = 1.0;
    if (r.kind == SettingsRowKind::ChoiceSlider || r.kind == SettingsRowKind::ChoiceButtons) {
        lo = 0.0;
        hi = ChoiceCount(row) - 1;
        step = 1.0;
    }
}

bool SettingsScreen::Highlighted(int row) const {
    if (!Valid(row)) return false;
    const SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.setting != "UI_SCALE") return false;
    const int width = options_.uiCameraWidth > 0 ? options_.uiCameraWidth : options_.screenWidth;
    if (width <= 0) return false;
    // UIMasterController.GetMaxSuggestedUIScale
    const float suggested = MathfClamp(f32store(static_cast<double>(width) / 1000.0), 1.0f, 2.0f);
    return !(static_cast<float>(r.get ? r.get() / 10.0 : static_cast<double>(r.number)) <= suggested);
}

std::vector<SettingsScreen::Text> SettingsScreen::Texts() const {
    std::vector<Text> out;
    if (options_.mini) {
        for (const char* tag : {"#autoLOC_149458", "#autoLOC_149512", "#autoLOC_149513", "#autoLOC_149514"})
            out.push_back({"MINI", tag, Localize(tag)});
        return out;
    }
    for (const auto& texts : data_->GetNode("SETTINGS_SCREEN")->GetNodes("TEXTS"))
        for (const ConfigNode* group : texts->GetNodes())
            for (const auto& t : group->GetNodes("TEXT"))
                out.push_back({group->name, NodeValue(*t, "object"), Localize(NodeValue(*t, "text"))});
    return out;
}

// ---- the player's actions -----------------------------------------------------------------------------------------------

namespace {
bool IsToggle(SettingsRowKind k) {
    return k == SettingsRowKind::Toggle || k == SettingsRowKind::BitToggle || k == SettingsRowKind::PpfxToggle ||
           k == SettingsRowKind::TrackIRToggle;
}
}  // namespace

bool SettingsScreen::SetValue(int row, double value) {
    if (Blocked() || !Valid(row) || !rows_[static_cast<size_t>(row)].initialised) return false;
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (!r.enabled) return false;
    if (IsToggle(r.kind)) {
        if ((value != 0.0) == (Value(row) != 0.0)) return true;
        return Press(row, 1);
    }
    if (r.kind != SettingsRowKind::FloatSlider && r.kind != SettingsRowKind::IntSlider && r.kind != SettingsRowKind::AxisScale &&
        r.kind != SettingsRowKind::ChoiceSlider)
        return false;
    if (r.set) r.set(value);
    else if (SliderSet(r, static_cast<float>(value))) SliderChanged(r);
    return true;
}

bool SettingsScreen::Press(int row, int direction) {
    if (Blocked() || !Valid(row) || !rows_[static_cast<size_t>(row)].initialised) return false;
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (!r.enabled) return false;
    if (r.set) {  // the pause menu's toggles, "<" ">" rows and buttons
        if (!IsToggle(r.kind) && r.kind != SettingsRowKind::ChoiceButtons && r.kind != SettingsRowKind::Button) return false;
        r.set(static_cast<double>(direction));
        return true;
    }
    if (IsToggle(r.kind)) {
        r.flag = !r.flag;
        if (r.control == "SettingsIntToggle") r.integer = r.flag ? r.intEnabled : r.intDisabled;
        return true;
    }
    if (r.kind == SettingsRowKind::ChoiceButtons) {
        const int count = ChoiceCount(row);
        if (direction > 0 && r.index < count - 1) ++r.index;
        else if (direction < 0 && r.index > 0) --r.index;
        else return true;
        if (r.control != "SettingsGraphicsResolution") r.integer = r.values.at(static_cast<size_t>(r.index));
        // SettingsBoolTogglePPFX.Update: highlighting needs anti-aliasing (the value this window holds)
        if (r.setting == "ANTI_ALIASING")
            for (SettingsRow& other : rows_)
                if (other.kind == SettingsRowKind::PpfxToggle) other.enabled = r.integer > 0;
        return true;
    }
    if (r.kind == SettingsRowKind::LayoutSelect) {
        StepLayout(direction);
        return true;
    }
    if (r.kind == SettingsRowKind::LayoutApply) {
        popup_ = SettingsPopup::LayoutRebind;  // SettingsLayoutConfig.OnApply
        return true;
    }
    return false;
}

bool SettingsScreen::SetInverted(int row, int variant, bool inverted) {
    if (Blocked() || !Valid(row) || variant < 0 || variant > 1) return false;
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.kind != SettingsRowKind::AxisBinding || !r.axis) return false;
    (variant == 0 ? r.axis->primary : r.axis->secondary).inverted = inverted;
    return true;
}

bool SettingsScreen::SetSensitivity(int row, int variant, float position) {
    if (Blocked() || !Valid(row) || variant < 0 || variant > 1) return false;
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.kind != SettingsRowKind::AxisBinding || !r.axis) return false;
    const float to = MathfClamp(position, 0.0f, 1.0f);
    float& at = r.sensitivityPos[static_cast<size_t>(variant)];
    if (to == at) return true;
    at = to;
    (variant == 0 ? r.axis->primary : r.axis->secondary).sensitivity =
        detail::MathfLerp(GameSettings::AxisSensitivityMin, GameSettings::AxisSensitivityMax, f32store(1.0 - fx(to)));
    return true;
}

bool SettingsScreen::SetDeadzone(int row, int variant, float position) {
    if (Blocked() || !Valid(row) || variant < 0 || variant > 1) return false;
    SettingsRow& r = rows_[static_cast<size_t>(row)];
    if (r.kind != SettingsRowKind::AxisBinding || !r.axis) return false;
    const float to = MathfClamp(position, 0.0f, 1.0f);
    float& at = r.deadzonePos[static_cast<size_t>(variant)];
    if (to == at) return true;
    at = to;
    (variant == 0 ? r.axis->primary : r.axis->secondary).deadzone = to;
    return true;
}

// ---- the keyboard layout page -------------------------------------------------------------------------------------------

void SettingsScreen::ChangeLayout() {
    const std::string& name = layoutNames_.at(static_cast<size_t>(currentLayout_));
    const ConfigNode::NodePtr layout = GameSettings::layoutConfigNodes.At(name);
    keysMap_ = layout;
    selectedLayout_ = layout->HasNode("KEYBOARD_LAYOUT") ? NodeValue(*layout->GetNodes("KEYBOARD_LAYOUT").front(), "name") : std::string();
}

void SettingsScreen::StepLayout(int direction) {
    const int count = static_cast<int>(layoutNames_.size());
    if (count == 0 || direction == 0) return;
    if (g_layoutChangeWarning) {
        currentLayout_ = direction > 0 ? (currentLayout_ + 1) % count : (currentLayout_ - 1 < 0 ? count - 1 : currentLayout_ - 1);
        ChangeLayout();
        return;
    }
    popup_ = SettingsPopup::LayoutChange;
    popupDirection_ = direction;
}

std::string SettingsScreen::PopupText() const {
    if (popup_ == SettingsPopup::None || KSP::Localization::Localizer::Instance() == nullptr) return std::string();
    return KSP::Localization::Localizer::Format(popup_ == SettingsPopup::LayoutChange ? "#autoLOC_6001212" : "#autoLOC_6001211",
                                                {Localize(selectedLayout_)});
}

bool SettingsScreen::PopupAnswer(bool yes) {
    if (closed_ || popup_ == SettingsPopup::None) return false;
    const SettingsPopup popup = popup_;
    popup_ = SettingsPopup::None;
    if (!yes) return true;
    if (popup == SettingsPopup::LayoutChange) {
        // sic: the confirmed first step goes backwards, whichever button asked (SettingsKeyboardLayoutInput.OnNext)
        const int count = static_cast<int>(layoutNames_.size());
        currentLayout_ = currentLayout_ - 1 < 0 ? count - 1 : currentLayout_ - 1;
        ChangeLayout();
        g_layoutChangeWarning = true;
        return true;
    }
    // SettingsLayoutConfig.OnRebindResult: the key rows read the layout's bindings
    if (layoutNames_.empty()) return true;
    layoutConfig_ = GameSettings::layoutConfigNodes.At(layoutNames_.at(static_cast<size_t>(currentLayout_)));
    for (SettingsRow& r : rows_)
        if (r.kind == SettingsRowKind::KeyBinding && r.initialised) Revert(r);
    return true;
}

// ---- the buttons --------------------------------------------------------------------------------------------------------

void SettingsScreen::Snapshot() {
    before_ = GameSettings::BuildCfg();
    changes_.clear();
}

void SettingsScreen::Changed() {
    const ConfigNode::NodePtr after = GameSettings::BuildCfg();
    auto engine = [](const std::string& name) {
        for (const char* e : kEngineSettings)
            if (name == e) return true;
        return false;
    };
    for (const ConfigNode::Value& v : after->values())
        if (NodeValue(*before_, v.name.c_str()) != v.value || !before_->HasValue(v.name))
            changes_.push_back({v.name, v.value, engine(v.name)});
    for (const auto& node : after->nodes()) {
        std::string now, was;
        Serialise(*node, now);
        if (before_->HasNode(node->name)) Serialise(*before_->GetNodes(node->name).front(), was);
        if (now != was) changes_.push_back({node->name, std::string(), engine(node->name)});
    }
}

// SettingsControlReflection.OnApply (KSP/UI/Screens/Settings/Controls/SettingsControlReflection.cs:61) -> PreApply, SetValue, and the OnApply of the
// controls with their own
void SettingsScreen::ApplyRow(SettingsRow& r) {
    const SettingRef ref = r.setting.empty() ? SettingRef() : Resolve(r.setting);
    switch (r.kind) {
        case SettingsRowKind::Toggle:
            if (r.control == "SettingsIntToggle") {
                if (ref.isInt()) ref.Int() = r.integer;
            } else if (ref.isBool()) {
                ref.Bool() = r.flag;
            }
            break;
        case SettingsRowKind::BitToggle:
            if (ref.isInt()) ref.Int() = r.flag ? (ref.Int() | (1 << r.bitMask)) : (ref.Int() & ~(1 << r.bitMask));
            break;
        case SettingsRowKind::PpfxToggle:
            if (ref.isBool()) ref.Bool() = r.flag;
            break;
        case SettingsRowKind::FloatSlider:
            if (ref.isFloat()) ref.Float() = r.number;
            break;
        case SettingsRowKind::IntSlider:
            if (ref.isInt()) ref.Int() = r.integer;
            break;
        case SettingsRowKind::ChoiceSlider:
        case SettingsRowKind::ChoiceButtons:
            if (r.control == "SettingsTerrainDetail") {
                if (PQSCache::PresetList && r.index >= 0 && r.index < ChoiceCount(static_cast<int>(&r - rows_.data())))
                    PQSCache::PresetList->SetPreset(r.index);
            } else if (r.control == "SettingsGraphicsResolution") {
                if (r.index >= 0 && r.index < static_cast<int>(r.strings.size())) {
                    GameSettings::SCREEN_RESOLUTION_WIDTH = r.values[static_cast<size_t>(2 * r.index)];
                    GameSettings::SCREEN_RESOLUTION_HEIGHT = r.values[static_cast<size_t>(2 * r.index + 1)];
                }
            } else if (ref.isInt()) {
                ref.Int() = r.integer;
            }
            break;
        case SettingsRowKind::AxisScale:
            if (r.axis && ref.axis != nullptr) {
                (r.flag ? r.axis->primary : r.axis->secondary).scale = r.number;
                *ref.axis = r.axis;
            }
            break;
        case SettingsRowKind::KeyBinding:
            // the field takes the session's object, which the screen goes on editing (as KSP's reference does)
            if (r.key && ref.key != nullptr) *ref.key = r.key;
            break;
        case SettingsRowKind::AxisBinding:
            if (r.axis && ref.axis != nullptr) *ref.axis = r.axis;
            break;
        case SettingsRowKind::LayoutSelect:
            if (!layoutNames_.empty()) GameSettings::CURRENT_LAYOUT_SETTINGS = layoutNames_[static_cast<size_t>(currentLayout_)];
            break;
        default: break;
    }
}

bool SettingsScreen::Apply() {
    if (Blocked()) return false;
    Snapshot();
    if (options_.mini) {
        MiniApply();
        GameSettings::SaveSettings();
    } else {
        // SettingsScreen.OnApply (KSP/UI/Screens/Settings/SettingsScreen.cs:462); SettingsLayoutConfig.SaveChanges first
        if (layoutConfig_ && !layoutNames_.empty()) GameSettings::LoadLayoutKeyBindings(layoutNames_[static_cast<size_t>(currentLayout_)]);
        for (const SettingsPage& p : pages_)
            for (int row : p.rows)
                if (rows_[static_cast<size_t>(row)].initialised) ApplyRow(rows_[static_cast<size_t>(row)]);
        GameSettings::SaveSettings();
        GameSettings::ApplySettings();
    }
    events::GameEvents::OnGameSettingsApplied.Fire();
    Changed();
    return true;
}

// SettingsScreen.OnAccept (KSP/UI/Screens/Settings/SettingsScreen.cs:476); OnCancel (:482) closes without applying, OnRevert (:505) rereads
bool SettingsScreen::Accept() {
    if (!Apply()) return false;
    closed_ = true;
    return true;
}

bool SettingsScreen::Cancel() {
    if (closed_) return false;
    closed_ = true;
    binding_ = SettingsBindingDialog();
    popup_ = SettingsPopup::None;
    return true;
}

bool SettingsScreen::Revert() {
    if (Blocked() || options_.mini) return false;
    layoutConfig_ = nullptr;  // SettingsLayoutConfig.OnRevert -> CleanLayout
    for (const SettingsPage& p : pages_)
        for (int row : p.rows)
            if (rows_[static_cast<size_t>(row)].initialised) Revert(rows_[static_cast<size_t>(row)]);
    return true;
}

bool SettingsScreen::Reset() {
    if (Blocked() || options_.mini) return false;
    Snapshot();
    GameSettings::ResetSettings();  // SettingsScreen.CloseResetPopUp(true)
    Changed();
    closed_ = true;
    return true;
}

}  // namespace ksp::ui
