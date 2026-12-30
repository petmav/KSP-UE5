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
    ScenarioModuleFactory::Register("TutorialMunFlight1", [](const std::string&) { return MakeTutorialMunFlight1(); });
    ScenarioModuleFactory::Register("TutorialMunDescent", [](const std::string&) { return MakeTutorialMunDescent(); });
    ScenarioModuleFactory::Register("TutorialFromMun", [](const std::string&) { return MakeTutorialFromMun(); });
    ScenarioModuleFactory::Register("TutorialScience", [](const std::string&) { return MakeTutorialScience(); });
}

}  // namespace ksp::tutorial
