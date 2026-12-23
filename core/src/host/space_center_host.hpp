// WP-46a: the host's space center: the commands of the building screens (the modules and facilities are career_host.hpp's, WP-46b)
// screens (ksp/ui/space_center_screens.hpp). Owned by GameHost; alive between the start and the end of a SPACECENTER scene.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "ksp/ui/space_center_screens.hpp"

namespace ksp {
class CoroutineScheduler;
class CelestialBody;
class Game;
}
struct kspcore_command;

namespace ksp::host {

class CareerHost;

class SpaceCenterHost {
public:
    explicit SpaceCenterHost(CareerHost& career);
    ~SpaceCenterHost();

    // ConfigNode text with the prefab values the repo does not hold (see kspcore_space_center.h); replaces earlier data, used at the
    // next scene start. Throws on text that does not parse.
    void SetPrefabData(const std::string& text);

    // the SPACECENTER scene started (its scheduler and ScenarioRunner exist); `game` is HighLogic.CurrentGame
    void Start(Game& game, CoroutineScheduler& scheduler, const std::string& gameRoot, CelestialBody& home);
    // the scene ends: what the modules hold goes back into the game
    void End();
    bool Active() const;
    // a frame of the scene: universal time runs
    void Advance(double dt);
    // game.scenarios = what the live modules would save
    // the game as it is now written to "persistent"
    void SavePersistent();

    // false: not a command of this domain. `text` is kspcore_command.text ("" when NULL).
    bool Command(int kind, double d0, const std::string& text);
    const ksp::ui::sc::ActionResult& LastResult() const;
    int LastCommand() const;

    SpaceCenterBuilding* Building(const std::string& facilityName);
    const std::vector<std::string>& FacilityNames() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
