// WP-FIX-20: small hooks of ported classes that the hosted game left unset, found by tools/wpfix20/unset_hooks.py. Each one is a single call to code that core
// has; without it the class answered with its fallback and the player silently lacked something (what, stands at each hook in scene_hooks.cpp).
// They hold no state of the game: clearing only keeps a later test of the same process from finding them set.
#pragma once

#include <functional>
#include <string>

namespace ksp::host {

// a line on the screen (KSPCORE_EVENT_SCREEN_MESSAGE): `style` is KSP's ScreenMessageStyle; a line with the same `slot`, not 0, takes the place of the last one
using ScreenLine = std::function<void(const std::string& text, float seconds, int style, int slot)>;

// the flight scene: docking ports as targets, control points, crossfeed, the names of places, the antennas' messages
void InstallFlightHooks(ScreenLine show);
void ClearFlightHooks();
// once in a frame: what the parts' modules said since the last one. They write their ScreenMessages.PostScreenMessage texts into lists
void ShowModuleMessages(const ScreenLine& show);

// a game with progress, science or funds, in every scene where CareerHost runs
void InstallCareerHooks();
void ClearCareerHooks();

}  // namespace ksp::host
