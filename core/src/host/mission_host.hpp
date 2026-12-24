// WP-54e: the ported mission system in the hosted game. What KSP gets from Unity's scene objects (the MissionSystem ScenarioModule being
// created and updated, the MissionsEnvironment / ActionCreateEnvironment collaborators of Making History) wired to the host.
#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ksp/fineprint/prebuilt_spawn.hpp"
#include "kspcore/kspcore_game.h"

namespace ksp {
class PQSCity;
class Part;
class Vessel;
}  // namespace ksp

namespace ksp::host {

// What the mission system needs of the host's scene (implemented by GameHost::Impl)
class MissionHostScene {
public:
    virtual ~MissionHostScene() = default;
    virtual void MissionScreenMessage(const std::string& text, float duration) = 0;
    // the KSC of the running flight (or launch world), nullptr when there is none
    virtual PQSCity* MissionKscCity() = 0;
    virtual std::optional<Contracts::Lite::SpawnTransformPose> MissionSpawnPose(const std::string& spawnPointName) = 0;
    // Part::colliderBounds of a part of a ship that is about to be put to ground
    virtual void MissionColliderBounds(Part& part) = 0;
    virtual void MissionSetActiveVessel(Vessel& vessel) = 0;
    // WP-39c: the ground stations are loaded, so the communication network can run
    virtual bool MissionCommNetAvailable() = 0;
    // a mission is started from the main menu: a running flight scene ends
    virtual void MissionLeaveScene() = 0;
    // runs `fn` with a KSC (PSystemSetup, launch pad, colliders, Kerbin's ground) as KSP has it in every scene; no flight may be running
    virtual void MissionInLaunchWorld(const std::function<void()>& fn) = 0;
};

class MissionHost {
public:
    explicit MissionHost(MissionHostScene& scene);
    ~MissionHost();
    MissionHost(const MissionHost&) = delete;
    MissionHost& operator=(const MissionHost&) = delete;

    void Update();      // MissionSystem.Update (MissionSystem.cs:133), once per rendered frame of a flight
    void OnSceneEnd();  // the vessels the mission spawned belong to the scene

    bool Start(const std::string& folder, int type, int flags, std::string& error);
    void SetExpansionInstalled(bool installed) { expansionInstalled_ = installed; }
    bool State(kspcore_mission_state& out, std::string& error);
    bool Objective(int index, kspcore_mission_objective& out, std::string& error);
    const char* ObjectivesText();
    bool CloseDialog(std::string& error);

private:
    struct Dialog {
        std::string heading, message, button;
        std::function<void()> closed;
    };
    void Install();

    MissionHostScene& scene_;
    bool expansionInstalled_ = false;
    std::deque<Dialog> dialogs_;
    struct End {
        std::string message, scoreText;
    };
    std::optional<End> end_;
    uint32_t endSerial_ = 0;
    struct Owned;
    std::unique_ptr<Owned> owned_;
    // the texts of the last State / Objective / ObjectivesText call
    std::vector<std::string> stateText_, objectiveText_;
    std::string objectivesText_;
};

}  // namespace ksp::host
