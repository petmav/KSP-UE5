// WP-38e: see space_objects_host.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "space_objects_host.hpp"
#include "ksp/host/unique_ids_host.hpp"
#include "ksp/modules/space_object_prefabs.hpp"

#include <algorithm>
#include <vector>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/contracts/contract_environment.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/space_objects.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/kerbals/crew_generator.hpp"
#include "ksp/modules/comet_vessel.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"

#include "host_internal.hpp"

namespace ksp::host {
namespace {

using GE = events::GameEvents;

// Game.cs:695 AddVessel: a ProtoVessel of the node, loaded into the flight state, then onNewVesselCreated. The scene keeps the Vessel
// (Vessel::SpawnedVessels, as after FlightState.Load), and the Vessel keeps its ProtoVessel.
AddedVessel AddVessel(const ConfigNode& node) {
    AddedVessel added;
    Game* game = HighLogic::CurrentGame();
    if (game == nullptr) return added;
    auto proto = std::make_shared<ProtoVessel>(node, game);
    std::unique_ptr<Vessel> vessel = proto->Load(game->flightState.get());
    added.protoVessel = proto.get();
    added.persistentId = proto->persistentId;
    added.vessel = vessel.get();
    if (vessel == nullptr) return added;
    Vessel::SpawnedVessels().push_back(std::move(vessel));
    GE::onNewVesselCreated.Fire(added.vessel);
    return added;
}

}  // namespace

SpaceObjectsHost::SpaceObjectsHost() = default;
SpaceObjectsHost::~SpaceObjectsHost() { End(); }

void SpaceObjectsHost::RegisterModules() { ScenarioDiscoverableObjects::Register(); }

void SpaceObjectsHost::Prepare() {
    End();
    active_ = true;
    SetSpaceObjectPrefabRoot(GameProcess::Config().extractionRoot);
    SpaceObjectsEnvironment::Reset();
    SpaceObjectsEnvironment::addVessel = AddVessel;
    SpaceObjectsEnvironment::newGuid = NewEnvironmentGuid;
    SpaceObjectsEnvironment::recordAddedNodes = false;  // a test aid: without a bound over a long game
    SpaceObjectsEnvironment::gameDatabaseConfigNodes = [](const std::string& type) { return ProcessGameData().database.GetConfigNodes(type); };
    // CometManager.cs:296, :313 (a component of the game scenes): its definitions, and the registry of the comet vessels, which must hear
    // of every vessel the scene makes
    if (CometManager::Instance == nullptr) {
        comets_ = std::make_unique<CometManager>();
        comets_->Awake();
        comets_->Start();
    }
    SpaceObjects::InstallSentinelSeams();
}

void SpaceObjectsHost::Start() {
    if (!active_) return;
    StartComets();
    // the MonoBehaviour Start of the scenario (ScenarioDiscoverableObjects.cs:159)
    if (ScenarioDiscoverableObjects* s = ScenarioDiscoverableObjects::Instance) s->Start();
    GE::onKnowledgeChanged.Add(this, &SpaceObjectsHost::OnKnowledgeChanged);
}

void SpaceObjectsHost::StartComets() {
    // Unity calls CometVessel's Start (CometVessel.cs:126) for every comet or asteroid vessel once; one without a comet part loses the module
    for (Vessel* v : std::vector<Vessel*>(FlightGlobals::Vessels)) {
        if (v == nullptr || v->vesselType != VesselType::SpaceObject || v->comet == nullptr) continue;
        if (!v->comet->isCometTypeReady()) v->comet->Start();
    }
}

void SpaceObjectsHost::OnKnowledgeChanged(events::GameEvents::HostedFromToAction<IDiscoverable*, DiscoveryLevels> kChg) {
    // to CometVessel.OnKnowledgeChange (CometVessel.cs:294), which each comet subscribes in C#
    Vessel* v = dynamic_cast<Vessel*>(kChg.host);
    if (v == nullptr || v->comet == nullptr) return;
    // the generated name needs the crew name tables (CrewGenerator's text assets): without them the comet keeps "UnknownComet"
    if (!CrewGenerator::KerbalNamesMale().has_value() || !CrewGenerator::KerbalNamesFemale().has_value() ||
        !CrewGenerator::SpecialNamesMale().has_value() || !CrewGenerator::SpecialNamesFemale().has_value())
        return;
    v->comet->OnKnowledgeChange(*v);
}

void SpaceObjectsHost::Update() {
    if (!active_) return;
    StartComets();
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && v->comet != nullptr) v->comet->Update();  // CometVessel.cs:307
    SweepDead();
}

// Unity destroys a dead vessel's GameObject at the end of the frame; here the scene would keep an expired object's Vessel until it ends.
void SpaceObjectsHost::SweepDead() {
    std::vector<Vessel*> dead;
    for (const std::unique_ptr<Vessel>& v : Vessel::SpawnedVessels())
        if (v->state == Vessel::State::DEAD && v->vesselType == VesselType::SpaceObject && v.get() != FlightGlobals::ActiveVessel) dead.push_back(v.get());
    if (dead.empty()) return;
    Game* game = HighLogic::CurrentGame();
    for (Vessel* v : dead) {
        if (game != nullptr && game->flightState)
            for (const auto& p : game->flightState->protoVessels)
                if (p->vesselRef == v) p->vesselRef = nullptr;  // a destroyed Unity object compares equal to null
        Vessel::DestroyImmediate(v);
    }
}

void SpaceObjectsHost::End() {
    if (!active_) return;
    active_ = false;
    GE::onKnowledgeChanged.Remove(this, &SpaceObjectsHost::OnKnowledgeChanged);
    SpaceObjects::UninstallSentinelSeams();
    if (comets_) comets_->OnDestroy();
    comets_.reset();
    SpaceObjectsEnvironment::Reset();
}

}  // namespace ksp::host
