// WP-38e: the space objects of the hosted game (asteroids and comets): the seams ScenarioDiscoverableObjects, CometManager and the comets'
// CometVessel modules need, and what Unity does for them each frame. ScenarioDiscoverableObjects itself is a ScenarioModule of the save, so
// it runs where CareerHost makes the game's modules (flight, space center, tracking station: its KSPScenario scenes).
//
// Order in a scene: Prepare before the game's ScenarioModules are made, Start once they are (and the vessels exist), Update once a frame,
// End while the vessels still exist.
#pragma once

#include <memory>

#include "ksp/events/game_events.hpp"
#include "ksp/vessel/discovery_info.hpp"

namespace ksp {
class CometManager;
class Vessel;
}  // namespace ksp

namespace ksp::host {

class SpaceObjectsHost {
public:
    SpaceObjectsHost();
    ~SpaceObjectsHost();
    SpaceObjectsHost(const SpaceObjectsHost&) = delete;
    SpaceObjectsHost& operator=(const SpaceObjectsHost&) = delete;

    static void RegisterModules();  // once per process: the ScenarioModule types
    void Prepare();
    void Start();
    void Update();
    void End();

private:
    void StartComets();
    void SweepDead();
    void OnKnowledgeChanged(events::GameEvents::HostedFromToAction<IDiscoverable*, DiscoveryLevels> kChg);

    std::unique_ptr<CometManager> comets_;  // the scene's own (none when another host made CometManager.Instance)
    bool active_ = false;
};

}  // namespace ksp::host
