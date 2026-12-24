// WP-46b: the career of the hosted game, the same for every scene that has ScenarioModules (space center, flight, editor): the module
// implementations, the Career / Science / Contracts seams, the facilities, the modules' MonoBehaviour Start / Update and the write-back
// into the game. The modules themselves are loaded by the scene (Game.Load, Game.cs:560: ScenarioRunner.SetProtoModules), so the order
// is Prepare, the scene's Load, Start; Update once per frame; End when the scene is left.
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace ksp {
class CelestialBody;
class CoroutineScheduler;
class SpaceCenterBuilding;
}

namespace ksp::host {

class ScienceDialog;

// MessageSystem.AddMessage (MessageSystem.cs): what the career tells the player (a contract completed, failed or expired, ...)
struct CareerMessage {
    uint32_t serial = 0;  // counts up over the life of the host
    std::string title, text;
};

class CareerHost {
public:
    CareerHost();
    ~CareerHost();

    // ConfigNode text with the prefab values the repo does not hold (kspcore_sc_set_prefab_data); used from the next Prepare on.
    // Throws on text that does not parse.
    void SetPrefabData(const std::string& text);

    // before the scene loads the game's ScenarioModules. `home` is the home world (the space center stands on it).
    void Prepare(CoroutineScheduler& scheduler, const std::string& gameRoot, CelestialBody& home);
    // the modules are loaded: their Start, the facilities, and (writeBack) from here on the write-back into HighLogic.CurrentGame when the
    // scene is left; a scene that saves itself (the tracking station) takes writeBack false
    void Start(bool writeBack = true);
    // MonoBehaviour.Update of the modules that have one
    void Update();
    // the game's scenarios = what the live modules would save
    void Sync();
    // VesselRetrieval (VesselRetrieval.cs): a vessel to recover once the space center is loaded; kept over the scene change
    void RequestRecovery(const std::string& vesselGuid);
    // frames of the space center scene: after KSCFrameDelay of them the requested vessels are recovered. True on the frame that did.
    bool RecoveryFrame();
    // Sync, then what Prepare and Start made is undone
    void End();
    bool Active() const;
    // WP-46c: the experiment result dialog of the scene (science_dialog.hpp)
    ScienceDialog& Science();
    // the applicant names can be generated (the prefab data's CREW_NAMES, or the game's own loader)
    bool CrewNames() const;

    // the newest messages (kMessagesKept), oldest first; kept over the scenes
    const std::deque<CareerMessage>& Messages() const;
    static constexpr size_t kMessagesKept = 100;

    SpaceCenterBuilding* Building(const std::string& facilityName);
    const std::vector<std::string>& FacilityNames() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
