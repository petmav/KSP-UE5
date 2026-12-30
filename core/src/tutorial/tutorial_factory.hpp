// WP-57a: one maker per ported lesson (RegisterTutorialScenarios).
#pragma once

#include <memory>

namespace ksp {
class ScenarioModule;
}

namespace ksp::tutorial {

std::unique_ptr<ScenarioModule> MakeTutorialFlightBasics();
std::unique_ptr<ScenarioModule> MakeTutorialFlightSuborbital();
std::unique_ptr<ScenarioModule> MakeTutorialAscent();
std::unique_ptr<ScenarioModule> MakeTutorialOrbit101();
std::unique_ptr<ScenarioModule> MakeTutorialMunFlight1();
std::unique_ptr<ScenarioModule> MakeTutorialMunDescent();
std::unique_ptr<ScenarioModule> MakeTutorialFromMun();
std::unique_ptr<ScenarioModule> MakeTutorialScience();
std::unique_ptr<ScenarioModule> MakeTutorialDocking();
std::unique_ptr<ScenarioModule> MakeTutorialAsteroid1();
std::unique_ptr<ScenarioModule> MakeTutorialAsteroid2();
std::unique_ptr<ScenarioModule> MakeTutorialEditor();
std::unique_ptr<ScenarioModule> MakeTutorialEditorMid();       // WP-57c
std::unique_ptr<ScenarioModule> MakeTutorialEditorAdvanced();  // WP-57c

}  // namespace ksp::tutorial
