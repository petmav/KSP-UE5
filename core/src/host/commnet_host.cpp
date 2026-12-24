// WP-39c: see ksp/host/commnet_host.hpp.
#include "ksp/host/commnet_host.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/commnet/comm_net_vessel.hpp"
#include "ksp/commnet/commnet_scene.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/terrain/pqs.hpp"
#include "ksp/unity/transform.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {
namespace {

const char* const kControlLock = "commnet_noControl";

struct Home {
    CommNet::CommNetHome home;
    UnityEngine::Transform transform;
    CelestialBody* body = nullptr;
    Vector3d local;  // the node in the body's frame
};

// the stock PQSCity / PQSCity2 object a station stands on
const PQSCityPrefab& CityOf(const CommNetHost::Station& s) {
    for (const PQSCityPrefab& p : StockPQSCities()) {
        if (s.object != p.gameObject) continue;
        if (s.hasCityLatLon && (!p.isCity2 || std::abs(p.lat - s.cityLat) > 1e-4 || std::abs(p.lon - s.cityLon) > 1e-4)) continue;
        return p;
    }
    throw std::runtime_error("CommNet station '" + s.nodeName + "': no stock PQSCity " + s.object);
}

// the node in the body's frame: the city placed as PQSCity / PQSCity2.Orientate places it, plus the node's offset in the city
Vector3d NodeLocal(const CommNetHost::Station& s, CelestialBody& body) {
    const PQSCityPrefab& prefab = CityOf(s);
    PQS frame;
    frame.radius = body.Radius;
    const auto height = [&body](const Vector3d& n) {
        return body.pqsController != nullptr ? body.pqsController->GetSurfaceHeight(n, true) : body.Radius;
    };
    Vector3d position;
    Quaternionf rotation;
    if (prefab.isCity2) {
        PQSCity2 city(prefab, &body, &frame);
        city.sphereSurfaceHeight = height;
        city.Orientate();
        position = city.planetRelativePosition;
        rotation = city.localRotation;
    } else {
        PQSCity city(prefab, &body, &frame);
        city.sphereSurfaceHeight = height;
        city.Orientate();
        position = city.planetRelativePosition;
        rotation = city.localRotation;
    }
    return position + QuaternionD(rotation) * Vector3d(s.nodeLocal[0], s.nodeLocal[1], s.nodeLocal[2]);
}

double Number(const ConfigNode& n, const char* name) {
    const auto v = n.GetValue(name);
    if (!v) throw std::runtime_error(std::string("CommNet station: no ") + name);
    return ksp::dotnet::ParseDouble(*v);
}

std::string Text(const ConfigNode& n, const char* name) {
    const auto v = n.GetValue(name);
    if (!v) throw std::runtime_error(std::string("CommNet station: no ") + name);
    return std::string(*v);
}

ControlTypes LocksFor(Vessel& v) {
    ControlLevel level = v.GetControlLevel();
    if (static_cast<int>(v.maxControlLevel) < static_cast<int>(level)) level = v.maxControlLevel;
    const ControlTypes nodes = v.EditableNodes ? ControlTypes::None : ControlTypes::MANNODE_ADDEDIT | ControlTypes::MANNODE_DELETE;
    switch (level) {
        case ControlLevel::FULL: return ControlTypes::None;
        case ControlLevel::PARTIAL_MANNED: return nodes;
        case ControlLevel::PARTIAL_UNMANNED:
            return nodes | (Vessel::PartialControlHasSASRCS ? ControlTypes::PARTIAL_SHIP_CONTROLS : ControlTypes::PARTIAL_SHIP_CONTROLS_SASRCS);
        default: return nodes | ControlTypes::ALL_SHIP_CONTROLS;
    }
}

}  // namespace

struct CommNetHost::Impl {
    std::vector<Station> stations;
    bool stationsChanged = false;
    double time = 0.0;  // Time.timeSinceLevelLoad
    CommNet::CommNetScenario* scenario = nullptr;    // the one whose network runs
    std::unique_ptr<CommNet::CommNetScenario> own;   // when the scene's scenario runner made none
    std::vector<std::unique_ptr<CommNet::CommNetBody>> bodies;
    std::vector<std::unique_ptr<Home>> homes;
    ControlTypes locked = ControlTypes::None;

    void Unlock() {
        if (locked != ControlTypes::None) InputLockManager::RemoveControlLock(kControlLock);
        locked = ControlTypes::None;
    }

    void MakeHomes(const std::vector<CelestialBody*>& list) {
        homes.clear();
        for (const Station& s : stations) {
            const std::string bodyName = s.object.substr(0, s.object.find('/'));
            CelestialBody* body = nullptr;
            for (CelestialBody* b : list)
                if (b->bodyName == bodyName) body = b;
            if (body == nullptr) throw std::runtime_error("CommNet station '" + s.nodeName + "': no body " + bodyName);
            auto h = std::make_unique<Home>();
            h->body = body;
            h->local = NodeLocal(s, *body);
            h->home.nodeName = s.nodeName;
            h->home.displaynodeName = s.displayNodeName;
            h->home.isKSC = s.isKSC;
            h->home.isPermanent = s.isPermanent;
            h->home.antennaPower = s.antennaPower;
            h->home.body = body;
            h->home.transform = &h->transform;
            h->home.nodeTransform = &h->transform;
            homes.push_back(std::move(h));
        }
        Place();
        for (const std::unique_ptr<Home>& h : homes) h->home.Start();
    }

    // the engine's transforms: where the stations' nodes are in the world now
    void Place() {
        for (const std::unique_ptr<Home>& h : homes)
            h->transform.position = (h->body->position + h->body->rotation * h->local).ToVector3f();
    }

    void StartNetwork(const std::vector<CelestialBody*>& list) {
        CommNet::CommNetEnvironment::timeSinceLevelLoad = [this] { return static_cast<float>(time); };
        CommNet::CommNetEnvironment::trackingStationLevel = [] {
            return ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::TrackingStation);
        };
        scenario = CommNet::CommNetScenario::Instance();
        if (scenario == nullptr) {
            own = std::make_unique<CommNet::CommNetScenario>();
            own->OnAwake();
            scenario = own.get();
        }
        scenario->Start();
        for (CelestialBody* b : list) {
            auto body = std::make_unique<CommNet::CommNetBody>();
            body->body = b;
            body->Start();
            bodies.push_back(std::move(body));
        }
        MakeHomes(list);
        stationsChanged = false;
    }

    // `sceneEnds`: the scene's objects are about to go. A scenario the runner made may have gone already.
    void StopNetwork() {
        Unlock();
        homes.clear();
        bodies.clear();
        if (scenario != nullptr && CommNet::CommNetScenario::Instance() == scenario) scenario->OnDestroy();
        scenario = nullptr;
        own.reset();
    }

    // Unity's Start of each vessel's CommNetVessel, then its Update
    void Vessels() {
        const std::vector<Vessel*> list(FlightGlobals::Vessels.begin(), FlightGlobals::Vessels.end());
        for (Vessel* v : list) {
            if (v == nullptr || v->state == Vessel::State::DEAD) continue;
            std::shared_ptr<VesselModule> held;
            for (const std::shared_ptr<VesselModule>& m : v->vesselModules)
                if (dynamic_cast<CommNet::CommNetVessel*>(m.get()) != nullptr) held = m;
            auto* comm = static_cast<CommNet::CommNetVessel*>(held.get());
            if (comm == nullptr || comm->Destroyed()) continue;
            if (!comm->Started()) comm->OnStart();
            if (!comm->Destroyed()) comm->Update();
        }
    }
};

CommNetHost::CommNetHost() : impl_(std::make_unique<Impl>()) {}
CommNetHost::~CommNetHost() { SceneEnd(); }

void CommNetHost::SetStations(const std::string& text) {
    const std::shared_ptr<ConfigNode> root = ConfigNode::Parse(text);
    std::vector<Station> out;
    if (root) {
        for (const ConfigNode* n : root->GetNodes("STATION")) {
            Station s;
            s.object = Text(*n, "object");
            s.nodeName = Text(*n, "nodeName");
            s.displayNodeName = Text(*n, "displaynodeName");
            s.isKSC = Text(*n, "isKSC") == "True";
            s.isPermanent = Text(*n, "isPermanent") == "True";
            s.antennaPower = Number(*n, "antennaPower");
            if (s.object.find('/') == std::string::npos) continue;  // a prefab that stands on no body (the mobile launch pad)
            if (n->GetValue("cityLat")) {
                s.hasCityLatLon = true;
                s.cityLat = Number(*n, "cityLat");
                s.cityLon = Number(*n, "cityLon");
            }
            if (const auto v = n->GetValue("nodeLocalPosition")) {
                const std::string t(*v);
                const size_t a = t.find(','), b = t.find(',', a + 1);
                if (a == std::string::npos || b == std::string::npos) throw std::runtime_error("CommNet station: bad nodeLocalPosition");
                s.nodeLocal[0] = ksp::dotnet::ParseDouble(t.substr(0, a));
                s.nodeLocal[1] = ksp::dotnet::ParseDouble(t.substr(a + 1, b - a - 1));
                s.nodeLocal[2] = ksp::dotnet::ParseDouble(t.substr(b + 1));
            }
            CityOf(s);
            out.push_back(std::move(s));
        }
    }
    if (out.empty()) throw std::runtime_error("no CommNet STATION in the text");
    impl_->stations = std::move(out);
    impl_->stationsChanged = true;
}

bool CommNetHost::HasStations() const { return !impl_->stations.empty(); }
const std::vector<CommNetHost::Station>& CommNetHost::Stations() const { return impl_->stations; }
bool CommNetHost::Running() const { return impl_->scenario != nullptr; }
bool CommNetHost::Allows(ControlTypes t) const { return (impl_->locked & t) == ControlTypes::None; }

int CommNetHost::ActiveStations() const {
    int n = 0;
    for (const std::unique_ptr<Home>& h : impl_->homes) n += h->home.Comm() != nullptr ? 1 : 0;
    return n;
}

void CommNetHost::Frame(const std::vector<CelestialBody*>& bodies, bool sceneHasNetwork, double deltaTime) {
    Impl& m = *impl_;
    m.time += deltaTime;
    // without ground station data the hosted game has no network, whatever the save says (kspcore_commnet_available tells the shell)
    const bool wanted = sceneHasNetwork && !m.stations.empty() && CommNet::CommNetScenario::CommNetEnabled();
    if (!wanted) {
        if (Running()) m.StopNetwork();
        return;
    }
    // the scene's scenario runner destroyed or replaced the module whose network runs
    if (Running() && CommNet::CommNetScenario::Instance() != m.scenario) m.StopNetwork();
    if (!Running())
        m.StartNetwork(bodies);
    else if (m.stationsChanged) {
        m.MakeHomes(bodies);
        m.stationsChanged = false;
    }
    m.Place();
    m.Vessels();
    CommNet::CommNetNetwork::Instance()->focusedVessel = nullptr;
    CommNet::CommNetNetwork::Instance()->Update();
    // Vessel.cs:1405: the control locks of the active vessel
    const ControlTypes locks = FlightGlobals::ActiveVessel != nullptr && FlightGlobals::ActiveVessel->loaded
                                   ? LocksFor(*FlightGlobals::ActiveVessel)
                                   : ControlTypes::None;
    if (locks != m.locked) {
        m.Unlock();
        if (locks != ControlTypes::None) InputLockManager::SetControlLock(locks, kControlLock);
        m.locked = locks;
    }
}

void CommNetHost::SceneEnd() {
    impl_->StopNetwork();
    impl_->time = 0.0;
}

namespace {
CommNetHost::Line MakeLine(const CommNet::CommLink& l, CommNet::CommNode* start, double strength) {
    CommNet::CommNode* a = start;
    auto* b = static_cast<CommNet::CommNode*>(l.OtherEnd(start));
    CommNetHost::Line line;
    line.from = a->precisePosition();
    line.to = b->precisePosition();
    line.fromName = a->name();
    line.toName = b->name();
    line.strength = strength;
    line.kind = static_cast<int>(l.hopType);
    return line;
}
}  // namespace

std::vector<CommNetHost::Line> CommNetHost::Links() const {
    std::vector<Line> out;
    if (!Running() || CommNet::CommNetNetwork::Instance() == nullptr) return out;
    CommNet::CommNetwork* net = CommNet::CommNetNetwork::Instance()->CommNet();
    Vessel* active = FlightGlobals::ActiveVessel;
    std::vector<const CommNet::Network::Link*> path;
    if (active != nullptr && active->connection != nullptr)
        for (const auto& l : active->connection->ControlPath().list()) path.push_back(l.get());
    for (const auto& l : net->Links()) {
        const auto& link = static_cast<const CommNet::CommLink&>(*l);
        Line line = MakeLine(link, link.A(), link.GetBestSignal());
        for (const CommNet::Network::Link* p : path)
            line.onPath = line.onPath || (p->Contains(link.a) && p->Contains(link.b));
        out.push_back(std::move(line));
    }
    return out;
}

std::vector<CommNetHost::Line> CommNetHost::ControlPath(Vessel& v) const {
    std::vector<Line> out;
    if (!Running() || v.connection == nullptr || v.connection->Comm() == nullptr) return out;
    for (const auto& l : v.connection->ControlPath().list()) {
        const auto& link = static_cast<const CommNet::CommLink&>(*l);
        // the path's links are copies oriented along the path
        Line line = MakeLine(link, link.A(), link.signalStrength());
        line.onPath = true;
        out.push_back(std::move(line));
    }
    return out;
}

}  // namespace ksp::host
