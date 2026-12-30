// WP-57a: see tutorial_host.hpp.
#include "tutorial_host.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>

#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_binding.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/upgrade_pipeline.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/tutorial/tutorial_scenario.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "kspcore/kspcore_c.h"

namespace fs = std::filesystem;

namespace ksp::host {

namespace {

using tutorial::TutorialScenario;

// the input locks the ported lessons set
constexpr const char* kLockIds[] = {"flightTutorial", "onFlightTutorial", "TutTargeting", "Orbit101TutorialLock", "TutorialScenarioWindow"};

ControlTypes LessonLocks() {
    ControlTypes all = ControlTypes::None;
    for (const char* id : kLockIds) all |= InputLockManager::GetControlLock(id);
    return all;
}

std::vector<TutorialScenario*> Modules() {
    std::vector<TutorialScenario*> out;
    if (ScenarioRunner::Instance() == nullptr) return out;
    for (const std::unique_ptr<ScenarioModule>& m : ScenarioRunner::GetLoadedModules())
        if (auto* t = dynamic_cast<TutorialScenario*>(m.get())) out.push_back(t);
    return out;
}

const char* SetFolder(int set) {
    if (set == KSPCORE_TRAINING_SCENARIOS) return "scenarios";
    if (set == KSPCORE_TRAINING_TUTORIALS) return "training";
    throw std::runtime_error("no training set " + std::to_string(set));
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// the save through KSPUpgradePipeline, as the main menu runs it before it loads a game
std::unique_ptr<Game> LoadFile(const std::string& file, const std::string& name) {
    const ConfigNode::NodePtr node = ConfigNode::Load(file);
    if (!node) return nullptr;
    ConfigNode::NodePtr upgraded;
    KSPUpgradePipeline::Process(node, name, SaveUpgradePipeline::LoadContext::SFS, [&](const ConfigNode::NodePtr& n) { upgraded = n; },
                                [&](KSPUpgradePipeline::UpgradeFailOption, const ConfigNode::NodePtr&) {});
    if (!upgraded) return nullptr;
    return GamePersistence::LoadGameCfg(upgraded, name, false, false);
}

std::string ScenarioClass(const Game& game) {
    for (const std::shared_ptr<ProtoScenarioModule>& p : game.scenarios)
        if (p && p->moduleName && p->moduleName->rfind("Tutorial", 0) == 0) return *p->moduleName;
    return std::string();
}

bool Ported(const std::string& lesson) {
    for (const char* name : {"TutorialFlightBasics", "TutorialFlightSuborbital", "TutorialAscent", "TutorialOrbit101", "TutorialMunFlight1",
                             "TutorialMunDescent", "TutorialFromMun", "TutorialScience",
                             "TutorialDocking", "TutorialAsteroid1", "TutorialAsteroid2",
                             "TutorialEditor", "TutorialEditorMid", "TutorialEditorAdvanced"})
        if (lesson == name) return true;
    return false;
}

}  // namespace

TutorialHost::TutorialHost(std::string gameRoot, std::string dataDir, std::string savesDir, std::function<void()> enterMapView)
    : gameRoot_(std::move(gameRoot)), dataDir_(std::move(dataDir)), savesDir_(std::move(savesDir)) {
    tutorial::RegisterTutorialScenarios();
    tutorial::TutorialEnvironment& env = tutorial::TutorialEnvironment::Current();
    env.enterMapView = std::move(enterMapView);
    env.navBallExpanded = [this] { return navBallExpanded_; };
    env.navBallManeuverMode = [this] { return navBallManeuver_; };
    env.screenWidth = [] { return InputEnvironment::screenWidth; };
    env.rndArchivesShown = [this] { return archivesShown_; };
}

TutorialHost::~TutorialHost() {
    SceneEnd();
    tutorial::TutorialEnvironment::Current() = tutorial::TutorialEnvironment{};
}

TutorialScenario* TutorialHost::Lesson() const {
    const std::vector<TutorialScenario*> m = Modules();
    return m.empty() ? nullptr : m.front();
}

void TutorialHost::Update(float deltaTime) {
    const std::vector<TutorialScenario*> modules = Modules();
    if (modules.empty()) return;
    // NavBallToggle: OnMapEntered / OnMapExited and the NAVBALL_TOGGLE key
    const bool map = CameraManager::Instance != nullptr && CameraManager::Instance->currentCameraMode == CameraManager::CameraMode::Map;
    if (map != wasMap_) {
        wasMap_ = map;
        if (!map) {
            navBallExpanded_ = true;
        } else {
            navBallExpanded_ = !GameSettings::AUTOHIDE_NAVBALL;
            navBallManeuver_ = !GameSettings::AUTOHIDE_NAVBALL;
        }
    }
    if (InputLockManager::IsUnlocked(ControlTypes::UI_DIALOGS) && GameSettings::NAVBALL_TOGGLE && GameSettings::NAVBALL_TOGGLE->GetKeyUp()) {
        navBallExpanded_ = !navBallExpanded_;
        if (map) navBallManeuver_ = !navBallManeuver_;
    }
    for (TutorialScenario* t : modules) {
        if (!t->Started()) {
            if (t->DestroyRequested()) continue;
            // a lesson of the flight waits for the vessel; TutorialScenario.Start waits for nothing elsewhere
            if (HighLogic::LoadedScene() == GameScenes::FLIGHT && (!FlightGlobals::ready || FlightGlobals::ActiveVessel == nullptr)) continue;
            if (!listening_) {  // added after the runner's listener, so it runs before the modules are destroyed
                events::GameEvents::onGameSceneLoadRequested.Add(this, &TutorialHost::OnSceneLoadRequestedEvent);
                listening_ = true;
            }
            t->Start(dataDir_ + "/instructors.cfg");
        }
        t->AdvanceInstructor(deltaTime);
        t->Update();
    }
    // Destroy(this)
    for (TutorialScenario* t : modules)
        if (t->DestroyRequested()) {
            finished_ = t->ClassName();
            finishedDone_ = t->Completed();
            ScenarioRunner::RemoveModule(t);
        }
}

void TutorialHost::FixedUpdate() {
    for (TutorialScenario* t : Modules())
        if (t->Started() && !t->DestroyRequested()) t->FixedUpdate();
}

void TutorialHost::LateUpdate() {
    for (TutorialScenario* t : Modules())
        if (t->Started() && !t->DestroyRequested()) t->LateUpdate();
}

void TutorialHost::DestroyLessons() {
    bool any = false;
    for (TutorialScenario* t : Modules()) {
        if (!t->Started()) continue;
        t->OnDestroy();
        any = true;
    }
    // what PauseMenu's quit does (InputLockManager.ClearControlLocks), for the lesson's own locks: some are never removed by it
    if (any)
        for (const char* id : kLockIds) InputLockManager::RemoveControlLock(id);
}

void TutorialHost::OnSceneLoadRequestedEvent(GameScenes) { DestroyLessons(); }

void TutorialHost::SceneEnd() {
    DestroyLessons();
    if (listening_) events::GameEvents::onGameSceneLoadRequested.Remove(this, &TutorialHost::OnSceneLoadRequestedEvent);
    listening_ = false;
    finished_.clear();
    navBallExpanded_ = true;
    navBallManeuver_ = false;
    archivesShown_ = false;
    rndOpen_ = false;
    wasMap_ = false;
}

bool TutorialHost::Command(const kspcore_command& c) {
    if (c.kind == KSPCORE_CMD_TUTORIAL_PRESS) {
        if (TutorialScenario* t = Lesson()) t->Press(static_cast<uint32_t>(c.i1), c.i0);
        return true;
    }
    if (c.kind == KSPCORE_CMD_TUTORIAL_PANEL) {
        // RnDBuilding.OnClicked: the only thing of the building core has is its event
        Game* g = HighLogic::CurrentGame();
        if (c.i0 > 0 && !rndOpen_ && g != nullptr && g->Parameters && g->Parameters->SpaceCenter.CanGoToRnD) {
            rndOpen_ = true;
            events::GameEvents::onGUIRnDComplexSpawn.Fire();
        }
        if (c.i0 <= 0) rndOpen_ = false;
        archivesShown_ = rndOpen_ && c.i0 == 2;
        return true;
    }
    if (c.kind == KSPCORE_CMD_TUTORIAL_NAVBALL) {
        if (Lesson() != nullptr) {
            navBallExpanded_ = !navBallExpanded_;
            if (wasMap_) navBallManeuver_ = !navBallManeuver_;
        }
        return true;
    }
    return false;
}

bool TutorialHost::Allows(const kspcore_command& c) const {
    TutorialScenario* t = Lesson();
    if (t == nullptr || !t->Started()) return true;
    const ControlTypes locked = LessonLocks();
    const auto free = [locked](ControlTypes type) { return (static_cast<uint64_t>(locked) & static_cast<uint64_t>(type)) == 0; };
    switch (c.kind) {
        case KSPCORE_CMD_STAGE: return free(ControlTypes::STAGING);
        case KSPCORE_CMD_THROTTLE: return free(c.d0 <= 0.0 || c.d0 >= 1.0 ? ControlTypes::THROTTLE_CUT_MAX : ControlTypes::THROTTLE);
        case KSPCORE_CMD_SAS_ENABLE:
        case KSPCORE_CMD_SAS_MODE: return free(ControlTypes::SAS);
        case KSPCORE_CMD_TIME_WARP_INDEX: return free(ControlTypes::TIMEWARP);
        case KSPCORE_CMD_MAP_VIEW: return free(ControlTypes::MAP_TOGGLE);
        case KSPCORE_CMD_QUICKSAVE: return free(ControlTypes::QUICKSAVE);
        case KSPCORE_CMD_QUICKLOAD: return free(ControlTypes::QUICKLOAD);
        case KSPCORE_CMD_ACTION_GROUP:
            switch (static_cast<KSPActionGroup>(c.i0)) {
                case KSPActionGroup::Stage: return free(ControlTypes::STAGING);
                case KSPActionGroup::Gear: return free(ControlTypes::GROUP_GEARS);
                case KSPActionGroup::Light: return free(ControlTypes::GROUP_LIGHTS);
                case KSPActionGroup::RCS: return free(ControlTypes::RCS);
                case KSPActionGroup::SAS: return free(ControlTypes::SAS);
                case KSPActionGroup::Brakes: return free(ControlTypes::GROUP_BRAKES);
                case KSPActionGroup::Abort: return free(ControlTypes::GROUP_ABORT);
                default: return free(ControlTypes::CUSTOM_ACTION_GROUPS);
            }
        default: return true;
    }
}

bool TutorialHost::State(kspcore_tutorial_state& out) {
    TutorialScenario* t = Lesson();
    if (t == nullptr) {
        if (finished_.empty()) return false;
        lesson_ = finished_;
        out.completed = finishedDone_ ? 1 : 0;
        out.lesson = lesson_.c_str();
        out.page = out.instructor = out.character_name = out.animation = out.animation_clip = out.sound = "";
        out.locked = 0;
        out.navball_shown = navBallExpanded_ ? 1 : 0;
        out.navball_maneuver = navBallManeuver_ ? 1 : 0;
        return true;
    }
    const tutorial::Instructor& i = t->GetInstructor();
    lesson_ = t->ClassName();
    page_ = t->Started() ? t->GetCurrentStateName() : std::string();
    instructor_ = i.prefabName;
    character_ = i.CharacterName.empty() ? std::string() : KSP::Localization::Localizer::Format(i.CharacterName);
    animation_ = i.animation;
    const auto anim = i.animations.find(i.animation);
    clip_ = anim != i.animations.end() ? anim->second.clip : std::string();
    sound_ = i.sound;
    out.active = t->Started() && !t->Closed() ? 1 : 0;
    out.completed = t->Completed() ? 1 : 0;
    out.instructor_shown = i.present ? 1 : 0;
    out.lesson = lesson_.c_str();
    out.page = page_.c_str();
    out.instructor = instructor_.c_str();
    out.character_name = character_.c_str();
    out.animation = animation_.c_str();
    out.animation_clip = clip_.c_str();
    out.animation_serial = i.serial;
    out.sound_serial = i.soundSerial;
    out.sound = sound_.c_str();
    out.locked = static_cast<uint64_t>(LessonLocks());
    out.navball_shown = navBallExpanded_ ? 1 : 0;
    out.navball_maneuver = navBallManeuver_ ? 1 : 0;
    return true;
}

bool TutorialHost::Window(kspcore_tutorial_window& out) {
    TutorialScenario* t = Lesson();
    if (t == nullptr) return false;
    out.shown = 0;
    out.serial = 0;
    out.item_count = 0;
    out.title = "";
    out.page = "";
    out.items = nullptr;
    out.x = t->rectX;
    out.y = t->rectY;
    out.width = t->rectWidth;
    out.height = t->rectHeight;
    const tutorial::TutorialDisplay* d = t->Display();
    if (d == nullptr) return true;
    title_ = d->title;
    windowPage_ = d->page->name;
    const std::vector<tutorial::TutorialItem>& items = d->page->dialog->items;
    itemText_.assign(items.size() * 2, std::string());
    items_.assign(items.size(), kspcore_tutorial_item{});
    for (size_t n = 0; n < items.size(); ++n) {
        const tutorial::TutorialItem& s = items[n];
        itemText_[2 * n] = s.Text();
        itemText_[2 * n + 1] = s.image;
        kspcore_tutorial_item& o = items_[n];
        o.struct_size = sizeof o;
        o.kind = static_cast<int32_t>(s.kind);
        o.text = itemText_[2 * n].c_str();
        o.image = itemText_[2 * n + 1].c_str();
        o.width = s.width;
        o.height = s.height;
        o.u = s.u;
        o.v = s.v;
        o.uw = s.uw;
        o.vh = s.vh;
        o.r = s.r;
        o.g = s.g;
        o.b = s.b;
        o.a = s.a;
        o.enabled = s.kind == tutorial::TutorialItemKind::Button && s.Enabled() ? 1 : 0;
    }
    out.shown = 1;
    out.serial = d->serial;
    out.item_count = static_cast<uint32_t>(items_.size());
    out.title = title_.c_str();
    out.page = windowPage_.c_str();
    out.items = items_.data();
    return true;
}

// ScenarioLoadDialog.GatherSaveFiles / GatherScenarioInfo: every .sfs of the set but the blacklisted, in the file system's order
int TutorialHost::List(int set) {
    const std::string folder = SetFolder(set);
    const fs::path dir = fs::path(gameRoot_) / "saves" / folder;
    std::vector<std::string> blacklist;  // UpdateBlacklist
    if (GameDatabase* db = GameDatabase::Instance())
        for (const ConfigNode* n : db->GetConfigNodes("SCENARIO_BLACKLIST"))
            for (const ConfigNode::Value& v : n->values()) blacklist.push_back(v.value);
    std::vector<std::string> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file() && e.path().extension() == ".sfs") files.push_back(e.path().filename().generic_string());
    std::sort(files.begin(), files.end(), [](const std::string& a, const std::string& b) { return Upper(a) < Upper(b); });
    std::vector<Listed>& out = listed_[set];
    out.clear();
    for (const std::string& file : files) {
        if (std::find(blacklist.begin(), blacklist.end(), file) != blacklist.end()) continue;
        Listed l;
        l.name = file.substr(0, file.size() - 4);
        const std::unique_ptr<Game> game = LoadFile((dir / file).generic_string(), l.name);
        if (game) {
            l.compatible = game->compatible;
            l.title = KSP::Localization::Localizer::Format(game->Title.value_or(""));
            l.description = KSP::Localization::Localizer::Format(game->Description.value_or(""));
            l.lesson = ScenarioClass(*game);
            l.linkCaption = KSP::Localization::Localizer::Format(game->linkCaption);
            l.linkUrl = game->linkURL;
        }
        l.supported = set == KSPCORE_TRAINING_SCENARIOS || Ported(l.lesson);
        l.resumable = fs::exists(fs::path(savesDir_) / folder / l.name / "persistent.sfs", ec);
        for (const std::string& banner : {l.name + ".png", std::string("default.png")})
            if (fs::exists(dir / "banners" / banner, ec)) {
                l.banner = "saves/" + folder + "/banners/" + banner;
                break;
            }
        out.push_back(std::move(l));
    }
    return static_cast<int>(out.size());
}

void TutorialHost::Entry(int set, int index, kspcore_training& out) {
    SetFolder(set);
    const std::vector<Listed>& list = listed_[set];
    if (index < 0 || index >= static_cast<int>(list.size())) throw std::runtime_error("no entry " + std::to_string(index) + " (kspcore_training_count first)");
    const Listed& l = list[static_cast<size_t>(index)];
    out.supported = l.supported ? 1 : 0;
    out.compatible = l.compatible ? 1 : 0;
    out.resumable = l.resumable ? 1 : 0;
    out.name = l.name.c_str();
    out.title = l.title.c_str();
    out.description = l.description.c_str();
    out.banner = l.banner.c_str();
    out.lesson = l.lesson.c_str();
    out.link_caption = l.linkCaption.c_str();
    out.link_url = l.linkUrl.c_str();
}

// MainMenu.OnScenarioLoadDismiss / OnScenarioLoadPipelineFinished (MainMenu.cs:622-668), with the dialog's choice of file
// (ScenarioSaveInfo.LoadPath) and its Restart (ScenarioLoadDialog.ConfirmRestart)
std::shared_ptr<Game> TutorialHost::Load(int set, const std::string& name, bool restart) {
    const std::string folder = SetFolder(set);
    if (name.empty() || name.find_first_of("/\\") != std::string::npos || name.find("..") != std::string::npos)
        throw std::runtime_error("not a save name: " + name);
    const std::string file = (fs::path(gameRoot_) / "saves" / folder / (name + ".sfs")).generic_string();
    std::error_code ec;
    if (!fs::exists(file, ec)) throw std::runtime_error("no such stock save: " + folder + "/" + name);
    const std::string savePath = folder + "/" + name;
    const fs::path resume = fs::path(savesDir_) / folder / name;
    if (restart) fs::remove_all(resume, ec);
    const std::unique_ptr<Game> initial = LoadFile(file, name);
    if (!initial || !initial->compatible) throw std::runtime_error("incompatible stock save: " + savePath);
    const std::string current = (resume / "persistent.sfs").generic_string();
    const bool canRestart = initial->IsResumable() && fs::exists(current, ec);
    const ConfigNode::NodePtr node = ConfigNode::Load(canRestart ? current : file);
    if (!node) throw std::runtime_error("cannot read " + (canRestart ? current : file));
    ConfigNode::NodePtr upgraded;
    KSPUpgradePipeline::Process(node, name, SaveUpgradePipeline::LoadContext::SFS, [&](const ConfigNode::NodePtr& n) { upgraded = n; },
                                [&](KSPUpgradePipeline::UpgradeFailOption, const ConfigNode::NodePtr&) {});
    if (!upgraded) throw std::runtime_error("the save failed the upgrade pipeline: " + savePath);
    std::shared_ptr<Game> game = GamePersistence::LoadGameCfg(upgraded, name, true, false);
    if (!game) throw std::runtime_error("incompatible save: " + savePath);
    HighLogic::currentGameOwner = game;
    HighLogic::CurrentGame(game.get());
    HighLogic::SaveFolder(savePath);
    if (!fs::is_directory(resume, ec)) {
        fs::create_directories(resume / "Ships" / "VAB", ec);
        fs::create_directories(resume / "Ships" / "SPH", ec);
        GamePersistence::UpdateScenarioModules(*game, KSPScenarioType::GetAllScenarioTypesInAssemblies());
        events::GameEvents::onGameStatePostLoad.Fire(upgraded.get());
        // the menu does not look at the result: a training whose options forbid the autosave writes no persistent.sfs
        GamePersistence::SaveGame(*game, "persistent", savePath, SaveMode::OVERWRITE);
    }
    return game;
}

}  // namespace ksp::host
