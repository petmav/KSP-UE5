// WP-54d: the GameSettings MissionSystem reads. In a file of their own: ksp/input/game_settings.hpp redeclares Editor::ValidatorMode and so
// cannot be included next to the mission headers.
#include "mission_system_settings.hpp"

#include "ksp/input/game_settings.hpp"

namespace ksp::Expansions::Missions::Runtime::settings {
bool LogNodeActivations() { return GameSettings::MISSION_LOG_NODE_ACTIVATIONS; }
bool TestAutomaticCheckpoints() { return GameSettings::MISSION_TEST_AUTOMATIC_CHECKPOINTS; }
bool CanAlwaysQuicksave() { return GameSettings::CAN_ALWAYS_QUICKSAVE; }
}  // namespace ksp::Expansions::Missions::Runtime::settings

// WP-54e: what the hosted mission system's action modules and validator read
namespace ksp::Expansions::Missions::Runtime::settings {
bool EvaDefaultHelmetOn() { return GameSettings::EVA_DEFAULT_HELMET_ON; }
bool EvaDefaultNeckRingOn() { return GameSettings::EVA_DEFAULT_NECKRING_ON; }
}  // namespace ksp::Expansions::Missions::Runtime::settings
