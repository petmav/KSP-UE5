// WP-57a: the tutorials in the hosted game: what Unity does for a TutorialScenario (Start, Update, FixedUpdate, LateUpdate,
// OnDestroy), the map view's navball toggle it asks about, the input locks its lesson holds over the shell's commands, and the
// main menu's "Training" / "Scenarios" lists (ScenarioLoadDialog).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/save/save_enums.hpp"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_tutorial.h"

namespace ksp {
class Game;
namespace tutorial {
class TutorialScenario;
}
}  // namespace ksp

namespace ksp::host {

class TutorialHost {
public:
    TutorialHost(std::string gameRoot, std::string dataDir, std::string savesDir, std::function<void()> enterMapView);
    ~TutorialHost();
    TutorialHost(const TutorialHost&) = delete;
    TutorialHost& operator=(const TutorialHost&) = delete;

    void Update(float deltaTime);
    void FixedUpdate();
    void LateUpdate();
    void SceneEnd();

    // true: the command was the tutorial's
    bool Command(const kspcore_command& c);
    // false: an input lock of the running lesson holds what the command's key would do
    bool Allows(const kspcore_command& c) const;

    bool State(kspcore_tutorial_state& out);
    bool Window(kspcore_tutorial_window& out);

    // ScenarioLoadDialog: GatherSaveFiles; then one entry
    int List(int set);
    void Entry(int set, int index, kspcore_training& out);
    // MainMenu.OnScenarioLoadDismiss up to HighLogic.CurrentGame.Start(): the loaded game, its save folder set
    std::shared_ptr<Game> Load(int set, const std::string& name, bool restart);

private:
    tutorial::TutorialScenario* Lesson() const;
    void OnSceneLoadRequestedEvent(GameScenes scene);
    void DestroyLessons();

    std::string gameRoot_, dataDir_, savesDir_;
    bool listening_ = false;
    std::string finished_;     // the class of a lesson that has closed itself in this scene, "" none
    bool finishedDone_ = false;  // ... after CompleteTutorial
    bool navBallExpanded_ = true, navBallManeuver_ = false, wasMap_ = false;
    bool archivesShown_ = false, rndOpen_ = false;  // command 452

    struct Listed {
        std::string name, title, description, banner, lesson, linkCaption, linkUrl;
        bool supported = false, compatible = false, resumable = false;
    };
    std::vector<Listed> listed_[2];

    // the strings and items of the last State / Window call
    std::string lesson_, page_, instructor_, character_, animation_, clip_, sound_, title_, windowPage_;
    std::vector<std::string> itemText_;
    std::vector<kspcore_tutorial_item> items_;
};

}  // namespace ksp::host
