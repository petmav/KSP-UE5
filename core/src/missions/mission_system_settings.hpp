#pragma once
// WP-54d (see mission_system_settings.cpp)

namespace ksp::Expansions::Missions::Runtime::settings {
bool LogNodeActivations();        // GameSettings.MISSION_LOG_NODE_ACTIVATIONS
bool TestAutomaticCheckpoints();  // GameSettings.MISSION_TEST_AUTOMATIC_CHECKPOINTS
bool CanAlwaysQuicksave();        // GameSettings.CAN_ALWAYS_QUICKSAVE
}  // namespace ksp::Expansions::Missions::Runtime::settings
