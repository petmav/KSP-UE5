// WP-50b: the pause menu's "Settings", MiniSettings.cs with AudioFXSettings.cs, VideoSettings.cs and GameplaySettingsScreen.cs (their
// DrawMiniSettings rows; AlarmClockSettingsUI is left out, the alarm clock is not wanted). The screen's fields hold the values; an
// apply writes every one of them, also those no row shows, as KSP does.
#include <algorithm>
#include <cstdlib>

#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/localization/localizer.hpp"
#include "settings_screen_internal.hpp"

namespace ksp::ui {

using detail::FormatFloat;
using detail::MathfClamp;
using detail::MathfRound;

namespace {

int TextureSwap(int q) { return q == 0 ? 3 : q == 1 ? 2 : q == 2 ? 1 : q != 3 ? q : 0; }
float Hundredth(float v) { return f32store(fx(MathfRound(f32store(fx(v) * 100.0))) / 100.0); }
std::string Loc(const char* tag) { return SettingsScreen::Localize(tag); }
std::string LocArg(const char* tag, const std::string& arg) {
    if (KSP::Localization::Localizer::Instance() == nullptr) return arg;
    return KSP::Localization::Localizer::Format(tag, {arg});
}
std::string Percent100(float v) { return FormatFloat(f32store(fx(v) * 100.0), "F0") + "%"; }

constexpr int kVesselBudgetOptions[18] = {-1, 0, 25, 50, 100, 150, 250, 400, 600, 800, 1000, 1500, 2500, 4000, 5000, 6000, 8000, 10000};

}  // namespace

struct SettingsScreen::Mini {
    // AudioFXSettings
    float masterVolume = 0, shipVolume = 0, ambienceVolume = 0, musicVolume = 0, voicesVolume = 0, uiVolume = 0, threshold = 0, sharpness = 0;
    bool normalizerEnabled = false;
    int skipsample = 0;  // sic: never read in GetSettings, so an apply stores 0
    // VideoSettings
    int qualityLevel = 0, antiAliasing = 0, textureQuality = 0, syncVBL = 0, lightQuality = 0, shadowQuality = 0, frameLimit = 0;
    float ambient = 0, ambientMap = 0, ambientEdit = 0, commnet = 0, highlighter = 0;
    bool fullscreen = false, terrainScatter = false, useSM3 = true, underwater = false, surfaceFx = false, highlightFX = false,
         inFlightHighlight = true, shadows = true;
    int scatterDensity = 0, aerofx = 0, conicMode = 0, conicLimit = 0, reflectionRefresh = 0, reflectionResolution = 0;
    int resolutionSelected = 0;
    std::vector<std::pair<int, int>> available;
    std::vector<std::string> frameString;
    // GameplaySettingsScreen
    bool checkForUpdates = false, simInBackground = false, gauges = false, highlights = false, advancedTweakables = false,
         advancedMessages = false, confirmDeletion = false, burnIndicator = false, ghosting = false, helmet = false, neckRing = false,
         ladderEnd = false, doubleClick = false, spaceCenterCrew = false, dontShowLauncher = false, versionNumber = false,
         vesselLabels = false, kerbinTime = false;
    float maxDt = 0, wobbleExt = 0, wobbleInt = 0, uiScale = 0, scaleTime = 0, scaleAltimeter = 0, scaleMapOptions = 0, scaleStaging = 0,
          scaleApps = 0, scaleMode = 0, scaleNavBall = 0, scaleCrew = 0, navBallPos = 0;
    int vesselBudget = 0;

    // AudioFXSettings.GetSettings (AudioFXSettings.cs:27), VideoSettings.GetSettings (VideoSettings.cs:97),
    // GameplaySettingsScreen.GetSettings (GameplaySettingsScreen.cs:80)
    void Get(const SettingsScreenOptions& o) {
        using namespace GameSettings;
        masterVolume = MASTER_VOLUME;
        shipVolume = SHIP_VOLUME;
        ambienceVolume = AMBIENCE_VOLUME;
        musicVolume = MUSIC_VOLUME;
        uiVolume = UI_VOLUME;
        voicesVolume = VOICE_VOLUME;
        normalizerEnabled = SOUND_NORMALIZER_ENABLED;
        threshold = SOUND_NORMALIZER_THRESHOLD;
        sharpness = SOUND_NORMALIZER_RESPONSIVENESS;

        qualityLevel = QUALITY_PRESET;  // QualitySettings.GetQualityLevel()
        available.clear();
        for (const auto& r : o.resolutions)
            if (r.first >= 960 && r.second >= 720) available.push_back(r);
        fullscreen = FULLSCREEN;
        antiAliasing = static_cast<int>(std::max(
            0.0f, f32store(dotnet::Math::Log(static_cast<double>(static_cast<float>(ANTI_ALIASING)), 2.0))));
        textureQuality = TextureSwap(TEXTURE_QUALITY);
        syncVBL = SYNC_VBL;
        highlightFX = HIGHLIGHT_FX;
        lightQuality = LIGHT_QUALITY;
        shadowQuality = std::min(SHADOWS_QUALITY, 4);
        frameString.clear();
        for (int i = 61; i <= 67; ++i) frameString.push_back(Loc(("#autoLOC_70000" + std::to_string(i)).c_str()));
        ambient = MathfClamp(AMBIENTLIGHT_BOOSTFACTOR, -1.0f, 1.0f);
        ambientMap = MathfClamp(AMBIENTLIGHT_BOOSTFACTOR_MAPONLY, -1.0f, 1.0f);
        ambientEdit = MathfClamp(AMBIENTLIGHT_BOOSTFACTOR_EDITONLY, -1.0f, 1.0f);
        aerofx = AERO_FX_QUALITY;
        underwater = FALLBACK_UNDERWATER_MODE == 1;
        surfaceFx = SURFACE_FX;
        conicMode = CONIC_PATCH_DRAW_MODE;
        conicLimit = CONIC_PATCH_LIMIT;
        reflectionRefresh = REFLECTION_PROBE_REFRESH_MODE;
        reflectionResolution = REFLECTION_PROBE_TEXTURE_RESOLUTION;
        commnet = MathfClamp(COMMNET_LOWCOLOR_BRIGHTNESSFACTOR, 0.25f, 1.0f);
        highlighter = MathfClamp(PART_HIGHLIGHTER_BRIGHTNESSFACTOR, 0.0f, 1.0f);
        inFlightHighlight = INFLIGHT_HIGHLIGHT;
        shadows = CELESTIAL_BODIES_CAST_SHADOWS;
        resolutionSelected = 0;
        for (size_t i = 0; i < available.size(); ++i)
            if (available[i].first == SCREEN_RESOLUTION_WIDTH && available[i].second == SCREEN_RESOLUTION_HEIGHT) {
                resolutionSelected = static_cast<int>(i);
                break;
            }
        frameLimit = 0;
        for (size_t i = 0; i < frameString.size(); ++i)
            if (std::to_string(FRAMERATE_LIMIT) + " FPS" == frameString[i]) {
                frameLimit = static_cast<int>(i);
                break;
            }
        useSM3 = !UNSUPPORTED_LEGACY_SHADER_TERRAIN;
        terrainScatter = PLANET_SCATTER;
        scatterDensity = static_cast<int>(f32store(fx(PLANET_SCATTER_FACTOR) * 10.0));

        versionNumber = SHOW_VERSION_WATERMARK;
        vesselLabels = FLT_VESSEL_LABELS;
        spaceCenterCrew = SHOW_SPACE_CENTER_CREW;
        kerbinTime = KERBIN_TIME;
        simInBackground = SIMULATE_IN_BACKGROUND;
        maxDt = PHYSICS_FRAME_DT_LIMIT;
        checkForUpdates = CHECK_FOR_UPDATES;
        dontShowLauncher = GameSettings::dontShowLauncher;
        uiScale = UI_SCALE;
        scaleTime = UI_SCALE_TIME;
        scaleAltimeter = UI_SCALE_ALTIMETER;
        scaleMapOptions = UI_SCALE_MAPOPTIONS;
        scaleApps = UI_SCALE_APPS;
        scaleStaging = UI_SCALE_STAGINGSTACK;
        scaleMode = UI_SCALE_MODE;
        scaleNavBall = UI_SCALE_NAVBALL;
        scaleCrew = UI_SCALE_CREW;
        navBallPos = UI_POS_NAVBALL;
        vesselBudget = 5;
        for (int i = 0; i < 18; ++i)
            if (kVesselBudgetOptions[i] == MAX_VESSELS_BUDGET) vesselBudget = i;
        gauges = (TEMPERATURE_GAUGES_MODE & 1) > 0;
        highlights = (TEMPERATURE_GAUGES_MODE & 2) > 0;
        advancedTweakables = ADVANCED_TWEAKABLES;
        advancedMessages = ADVANCED_MESSAGESAPP;
        confirmDeletion = CONFIRM_MESSAGE_DELETION;
        burnIndicator = EXTENDED_BURNTIME;
        ghosting = NAVIGATION_GHOSTING;
        helmet = EVA_DEFAULT_HELMET_ON;
        neckRing = EVA_DEFAULT_NECKRING_ON;
        ladderEnd = EVA_LADDER_CHECK_END;
        doubleClick = CAMERA_DOUBLECLICK_MOUSELOOK;
        wobbleExt = CAMERA_FX_EXTERNAL;
        wobbleInt = CAMERA_FX_INTERNAL;
    }

    void ApplyAudio() const {  // AudioFXSettings.cs:117
        using namespace GameSettings;
        MASTER_VOLUME = masterVolume;
        SHIP_VOLUME = shipVolume;
        AMBIENCE_VOLUME = ambienceVolume;
        MUSIC_VOLUME = musicVolume;
        UI_VOLUME = uiVolume;
        VOICE_VOLUME = voicesVolume;
        SOUND_NORMALIZER_ENABLED = normalizerEnabled;
        SOUND_NORMALIZER_THRESHOLD = threshold;
        SOUND_NORMALIZER_RESPONSIVENESS = sharpness;
        SOUND_NORMALIZER_SKIPSAMPLES = skipsample;
    }

    void ApplyVideo() const {  // VideoSettings.cs:575
        using namespace GameSettings;
        QUALITY_PRESET = qualityLevel;
        ANTI_ALIASING = static_cast<int>(f32store(dotnet::Math::Pow(2.0, static_cast<double>(static_cast<float>(antiAliasing)))));
        TEXTURE_QUALITY = TextureSwap(textureQuality);
        SYNC_VBL = syncVBL;
        LIGHT_QUALITY = lightQuality;
        HIGHLIGHT_FX = highlightFX;
        SHADOWS_QUALITY = shadowQuality;
        if (frameLimit == 0) {
            FRAMERATE_LIMIT = -1;
        } else {
            const std::string& s = frameString[static_cast<size_t>(frameLimit)];
            char* end = nullptr;
            const long n = std::strtol(s.c_str(), &end, 10);
            if (end != s.c_str()) FRAMERATE_LIMIT = static_cast<int>(n);
        }
        AMBIENTLIGHT_BOOSTFACTOR = ambient;
        AMBIENTLIGHT_BOOSTFACTOR_MAPONLY = ambientMap;
        AMBIENTLIGHT_BOOSTFACTOR_EDITONLY = ambientEdit;
        UNSUPPORTED_LEGACY_SHADER_TERRAIN = !useSM3;
        PLANET_SCATTER = terrainScatter;
        PLANET_SCATTER_FACTOR = f32store(static_cast<double>(static_cast<float>(scatterDensity)) / 10.0);
        AERO_FX_QUALITY = aerofx;
        REFLECTION_PROBE_REFRESH_MODE = reflectionRefresh;
        REFLECTION_PROBE_TEXTURE_RESOLUTION = reflectionResolution;
        FALLBACK_UNDERWATER_MODE = underwater ? 1 : 2;
        SURFACE_FX = surfaceFx;
        CONIC_PATCH_DRAW_MODE = conicMode;
        CONIC_PATCH_LIMIT = conicLimit;
        COMMNET_LOWCOLOR_BRIGHTNESSFACTOR = commnet;
        PART_HIGHLIGHTER_BRIGHTNESSFACTOR = highlighter;
        INFLIGHT_HIGHLIGHT = inFlightHighlight;
        CELESTIAL_BODIES_CAST_SHADOWS = shadows;
        if (resolutionSelected >= 0 && resolutionSelected < static_cast<int>(available.size())) {
            SCREEN_RESOLUTION_WIDTH = available[static_cast<size_t>(resolutionSelected)].first;
            SCREEN_RESOLUTION_HEIGHT = available[static_cast<size_t>(resolutionSelected)].second;
        }
        FULLSCREEN = fullscreen;
    }

    void ApplyGameplay() const {  // GameplaySettingsScreen.cs:245
        using namespace GameSettings;
        SIMULATE_IN_BACKGROUND = simInBackground;
        PHYSICS_FRAME_DT_LIMIT = maxDt;
        CHECK_FOR_UPDATES = checkForUpdates;
        FLT_VESSEL_LABELS = vesselLabels;
        SHOW_SPACE_CENTER_CREW = spaceCenterCrew;
        SHOW_VERSION_WATERMARK = versionNumber;
        MAX_VESSELS_BUDGET = kVesselBudgetOptions[vesselBudget];
        UI_SCALE = f32store(fx(MathfRound(f32store(fx(uiScale) * 10.0))) / 10.0);
        UI_SCALE_TIME = Hundredth(scaleTime);
        UI_SCALE_ALTIMETER = Hundredth(scaleAltimeter);
        UI_SCALE_MAPOPTIONS = Hundredth(scaleMapOptions);
        UI_SCALE_APPS = Hundredth(scaleApps);
        if (!UI_SCALE_DISABLEDMODEANDSTAGE) {
            UI_SCALE_STAGINGSTACK = Hundredth(scaleStaging);
            UI_SCALE_MODE = Hundredth(scaleMode);
        }
        UI_SCALE_NAVBALL = Hundredth(scaleNavBall);
        UI_SCALE_CREW = Hundredth(scaleCrew);
        UI_POS_NAVBALL = Hundredth(navBallPos);
        KERBIN_TIME = kerbinTime;
        GameSettings::dontShowLauncher = dontShowLauncher;
        TEMPERATURE_GAUGES_MODE = (gauges ? 1 : 0) | ((highlights ? 1 : 0) << 1);
        ADVANCED_TWEAKABLES = advancedTweakables;
        ADVANCED_MESSAGESAPP = advancedMessages;
        CONFIRM_MESSAGE_DELETION = confirmDeletion;
        EXTENDED_BURNTIME = burnIndicator;
        NAVIGATION_GHOSTING = ghosting;
        EVA_DEFAULT_HELMET_ON = helmet;
        EVA_DEFAULT_NECKRING_ON = neckRing;
        EVA_LADDER_CHECK_END = ladderEnd;
        CAMERA_DOUBLECLICK_MOUSELOOK = doubleClick;
        CAMERA_FX_EXTERNAL = wobbleExt;
        CAMERA_FX_INTERNAL = wobbleInt;
    }
};

SettingsScreen::~SettingsScreen() = default;

void SettingsScreen::MiniApply() {
    mini_->ApplyAudio();
    mini_->ApplyVideo();
    mini_->ApplyGameplay();
}

void SettingsScreen::BuildMini() {
    mini_ = std::make_shared<Mini>();
    mini_->Get(options_);
    Mini* m = mini_.get();

    SettingsPage page;
    page.tabTag = "#autoLOC_149458";
    page.window = "MiniSettings";
    page.shown = true;
    auto section = [&page](const char* tag) { page.sections.push_back({tag, 0, false}); };
    auto add = [this, &page](SettingsRowKind kind, const char* setting, std::function<std::string()> label) -> SettingsRow& {
        SettingsRow r;
        r.kind = kind;
        r.section = static_cast<int>(page.sections.size()) - 1;
        r.setting = setting;
        r.label = std::move(label);
        r.initialised = true;
        page.rows.push_back(static_cast<int>(rows_.size()));
        rows_.push_back(std::move(r));
        return rows_.back();
    };
    auto plain = [](const char* tag) { return std::function<std::string()>([tag] { return Loc(tag); }); };
    // DialogGUISlider: the position is clamped, and rounded for whole numbers; the callback stores what it wants from it
    auto slider = [&add](const char* setting, std::function<std::string()> label, float lo, float hi, bool whole, std::function<float()> get,
                         std::function<void(float)> set, std::function<std::string()> text) {
        SettingsRow& r = add(whole ? SettingsRowKind::IntSlider : SettingsRowKind::FloatSlider, setting, std::move(label));
        r.minValue = lo;
        r.maxValue = hi;
        r.step = whole ? 1.0 : 0.0;
        r.get = [get] { return static_cast<double>(get()); };
        r.set = [lo, hi, whole, set](double v) {
            float f = MathfClamp(static_cast<float>(v), lo, hi);
            if (whole) f = MathfRound(f);
            set(f);
        };
        r.text = std::move(text);
    };
    auto toggle = [&add, &plain](const char* setting, const char* tag, bool* value, bool texts) {
        SettingsRow& r = add(SettingsRowKind::Toggle, setting, plain(tag));
        r.get = [value] { return *value ? 1.0 : 0.0; };
        r.set = [value](double) { *value = !*value; };
        if (texts)
            r.text = [value] { return Loc(*value ? "#autoLOC_6001072" : "#autoLOC_6001071"); };
    };
    auto choice = [&add, &plain](const char* setting, const char* tag, int* index, std::vector<std::string> tags) {
        SettingsRow& r = add(SettingsRowKind::ChoiceButtons, setting, plain(tag));
        const int count = static_cast<int>(tags.size());
        r.get = [index] { return static_cast<double>(*index); };
        r.set = [index, count](double d) {
            if (d > 0 && *index < count - 1) ++*index;
            else if (d < 0 && *index > 0) --*index;
        };
        r.text = [index, tags] {
            return *index >= 0 && *index < static_cast<int>(tags.size()) ? Loc(tags[static_cast<size_t>(*index)].c_str()) : std::string();
        };
        r.strings = std::move(tags);
        r.maxValue = static_cast<float>(count - 1);
        r.step = 1.0;
    };
    auto volume = [&slider, &plain](const char* setting, const char* tag, float* v) {
        slider(setting, plain(tag), 0.0f, 1.0f, false, [v] { return *v; }, [v](float f) { *v = f; }, [v] { return Percent100(*v); });
    };
    auto percent = [&slider, &plain](const char* setting, const char* tag, float lo, float hi, float* v) {
        slider(setting, plain(tag), lo, hi, false, [v] { return *v; }, [v](float f) { *v = f; }, [v] { return FormatFloat(*v, "0%"); });
    };
    auto counted = [&slider, &plain](const char* setting, const char* tag, int lo, int hi, int* v) {
        slider(setting, plain(tag), static_cast<float>(lo), static_cast<float>(hi), true, [v] { return static_cast<float>(*v); },
               [v](float f) { *v = static_cast<int>(f); }, [v] { return std::to_string(*v); });
    };
    auto stepped = [&slider, &plain](const char* setting, const char* tag, int* v, std::vector<std::string> tags) {
        slider(setting, plain(tag), 0.0f, static_cast<float>(tags.size() - 1), true, [v] { return static_cast<float>(*v); },
               [v](float f) { *v = static_cast<int>(f); },
               [v, tags] {
                   return *v >= 0 && *v < static_cast<int>(tags.size()) ? Loc(tags[static_cast<size_t>(*v)].c_str()) : std::string();
               });
    };

    section("#autoLOC_146152");  // AudioFXSettings.DrawMiniSettings
    volume("MASTER_VOLUME", "#autoLOC_146154", &m->masterVolume);
    volume("SHIP_VOLUME", "#autoLOC_146161", &m->shipVolume);
    volume("AMBIENCE_VOLUME", "#autoLOC_146168", &m->ambienceVolume);
    volume("UI_VOLUME", "#autoLOC_146175", &m->uiVolume);
    volume("MUSIC_VOLUME", "#autoLOC_146182", &m->musicVolume);
    volume("VOICE_VOLUME", "#autoLOC_146189", &m->voicesVolume);

    section("#autoLOC_150065");  // VideoSettings.DrawMiniSettings
    choice("ANTI_ALIASING", "#autoLOC_150068", &m->antiAliasing, {"#autoLOC_7000044", "2x", "4x", "8x"});
    choice("TEXTURE_QUALITY", "#autoLOC_150074", &m->textureQuality,
           {"#autoLOC_7000045", "#autoLOC_7000046", "#autoLOC_7000047", "#autoLOC_7000048"});
    counted("LIGHT_QUALITY", "#autoLOC_150081", 0, 64, &m->lightQuality);
    slider("SHADOWS_QUALITY", plain("#autoLOC_150087"), 0.0f, 2.0f, true,
           [m] { return f32store(static_cast<double>(static_cast<float>(m->shadowQuality)) / 2.0); },
           [m](float f) { m->shadowQuality = static_cast<int>(dotnet::Math::Floor(fx(f) * 2.0)); },
           [m] { return std::to_string(m->shadowQuality); });
    percent("AMBIENTLIGHT_BOOSTFACTOR", "#autoLOC_6003019", -1.0f, 1.0f, &m->ambient);
    percent("AMBIENTLIGHT_BOOSTFACTOR_MAPONLY", "#autoLOC_6003089", -1.0f, 1.0f, &m->ambientMap);
    percent("AMBIENTLIGHT_BOOSTFACTOR_EDITONLY", "#autoLOC_6003112", -1.0f, 1.0f, &m->ambientEdit);
    stepped("AERO_FX_QUALITY", "#autoLOC_150093", &m->aerofx,
            {"#autoLOC_7000049", "#autoLOC_7000050", "#autoLOC_7000051", "#autoLOC_7000052"});
    stepped("REFLECTION_PROBE_REFRESH_MODE", "#autoLOC_8004262", &m->reflectionRefresh,
            {"#autoLOC_8004257", "#autoLOC_8004258", "#autoLOC_8004259", "#autoLOC_8004260"});
    stepped("REFLECTION_PROBE_TEXTURE_RESOLUTION", "#autoLOC_8004264", &m->reflectionResolution, {"128", "256", "512", "1024", "2048"});
    toggle("HIGHLIGHT_FX", "#autoLOC_150109", &m->highlightFX, false);
    choice("CONIC_PATCH_DRAW_MODE", "#autoLOC_150121", &m->conicMode,
           {"#autoLOC_7000053", "#autoLOC_7000054", "#autoLOC_7000055", "#autoLOC_7000056", "#autoLOC_7000057"});
    counted("CONIC_PATCH_LIMIT", "#autoLOC_150127", 2, 6, &m->conicLimit);
    percent("COMMNET_LOWCOLOR_BRIGHTNESSFACTOR", "#autoLOC_150133", 0.25f, 1.0f, &m->commnet);
    percent("PART_HIGHLIGHTER_BRIGHTNESSFACTOR", "#autoLOC_150140", 0.0f, 1.0f, &m->highlighter);
    toggle("INFLIGHT_HIGHLIGHT", "#autoLOC_150146", &m->inFlightHighlight, false);

    section("#autoLOC_146476");  // GameplaySettingsScreen.DrawMiniSettings
    toggle("TEMPERATURE_GAUGES_MODE", "#autoLOC_146478", &m->gauges, true);
    toggle("TEMPERATURE_GAUGES_MODE", "#autoLOC_146483", &m->highlights, true);
    toggle("CAMERA_DOUBLECLICK_MOUSELOOK", "#autoLOC_146488", &m->doubleClick, true);
    auto wobble = [&slider](const char* setting, const char* tag, float* v) {
        slider(setting, [tag, v] { return LocArg(tag, FormatFloat(*v, "0.0")); }, 0.0f, 2.0f, false, [v] { return *v; },
               [v](float f) { *v = f; }, [] { return std::string(); });
    };
    wobble("CAMERA_FX_EXTERNAL", "#autoLOC_146493", &m->wobbleExt);
    wobble("CAMERA_FX_INTERNAL", "#autoLOC_146498", &m->wobbleInt);
    toggle("ADVANCED_TWEAKABLES", "#autoLOC_146503", &m->advancedTweakables, true);
    toggle("CONFIRM_MESSAGE_DELETION", "#autoLOC_8012007", &m->confirmDeletion, true);
    toggle("ADVANCED_MESSAGESAPP", "#autoLOC_6010000", &m->advancedMessages, true);
    toggle("EXTENDED_BURNTIME", "#autoLOC_8002213", &m->burnIndicator, true);
    toggle("NAVIGATION_GHOSTING", "#autoLOC_8003408", &m->ghosting, true);
    toggle("EVA_LADDER_CHECK_END", "#autoLOC_8012053", &m->ladderEnd, true);

    section("#autoLOC_146507");
    slider("UI_SCALE",
           [m] { return LocArg("#autoLOC_146519", FormatFloat(f32store(fx(f32store(fx(MathfRound(f32store(fx(m->uiScale) * 10.0))) / 10.0)) * 100.0), "F0")); },
           8.0f, 20.0f, true, [m] { return f32store(fx(m->uiScale) * 10.0); },
           [m](float f) { m->uiScale = f32store(fx(f) / 10.0); }, [] { return std::string(); });
    add(SettingsRowKind::Label, "", plain("#autoLOC_146522"));
    auto scale = [&slider](const char* setting, const char* tag, float* v) {
        slider(setting, [tag, v] { return LocArg(tag, FormatFloat(MathfRound(f32store(fx(*v) * 100.0)), "F0")); }, 0.5f, 1.5f, false,
               [v] { return *v; }, [v](float f) { *v = Hundredth(f); }, [] { return std::string(); });
    };
    // the apps slider stores the position unrounded
    slider("UI_SCALE_APPS", [m] { return LocArg("#autoLOC_146525", FormatFloat(MathfRound(f32store(fx(m->scaleApps) * 100.0)), "F0")); },
           0.5f, 1.5f, false, [m] { return m->scaleApps; }, [m](float f) { m->scaleApps = f; }, [] { return std::string(); });

    if (options_.inFlight) {
        section("#autoLOC_146532");
        scale("UI_SCALE_TIME", "#autoLOC_146534", &m->scaleTime);
        scale("UI_SCALE_ALTIMETER", "#autoLOC_146538", &m->scaleAltimeter);
        scale("UI_SCALE_MAPOPTIONS", "#autoLOC_146542", &m->scaleMapOptions);
        if (!GameSettings::UI_SCALE_DISABLEDMODEANDSTAGE) {
            scale("UI_SCALE_STAGINGSTACK", "#autoLOC_146548", &m->scaleStaging);
            scale("UI_SCALE_MODE", "#autoLOC_146552", &m->scaleMode);
        }
        scale("UI_SCALE_CREW", "#autoLOC_146557", &m->scaleCrew);
        scale("UI_SCALE_NAVBALL", "#autoLOC_146562", &m->scaleNavBall);
        slider("UI_POS_NAVBALL", plain("#autoLOC_146566"), -1.0f, 1.0f, false, [m] { return m->navBallPos; },
               [m](float f) { m->navBallPos = Hundredth(f); }, [] { return std::string(); });
        SettingsRow& resetScaling = add(SettingsRowKind::Button, "", plain("#autoLOC_146573"));
        resetScaling.get = [] { return 0.0; };
        resetScaling.set = [m](double) {  // ResetUIScaling
            m->scaleTime = m->scaleAltimeter = m->scaleMapOptions = m->scaleApps = 1.0f;
            m->scaleStaging = m->scaleMode = m->scaleNavBall = m->scaleCrew = 1.0f;
        };
        SettingsRow& resetAdjustments = add(SettingsRowKind::Button, "", plain("#autoLOC_146574"));
        resetAdjustments.get = [] { return 0.0; };
        resetAdjustments.set = [m](double) { m->navBallPos = 0.0f; };  // ResetUIAdjustments
    }
    pages_.push_back(std::move(page));
}

}  // namespace ksp::ui
