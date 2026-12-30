// WP-57a: the lessons as ScenarioModule types (KSP finds them by class name through AssemblyLoader).
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/tutorial/tutorial_scenario.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {

void RegisterTutorialScenarios() {
    ScenarioModuleFactory::Register("TutorialFlightBasics", [](const std::string&) { return MakeTutorialFlightBasics(); });
    ScenarioModuleFactory::Register("TutorialFlightSuborbital", [](const std::string&) { return MakeTutorialFlightSuborbital(); });
    ScenarioModuleFactory::Register("TutorialAscent", [](const std::string&) { return MakeTutorialAscent(); });
    ScenarioModuleFactory::Register("TutorialOrbit101", [](const std::string&) { return MakeTutorialOrbit101(); });
}

}  // namespace ksp::tutorial
