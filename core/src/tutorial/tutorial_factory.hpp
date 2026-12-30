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

}  // namespace ksp::tutorial
