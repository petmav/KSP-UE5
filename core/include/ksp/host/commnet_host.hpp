// WP-39c: the communication network (ksp/commnet, WP-39) in the hosted game. The host makes what KSP's scene objects make (the network of
// CommNetScenario, a CommNetBody per body, a CommNetHome per ground station, the vessel modules' Start and Update), sets the control locks
// of a vessel without (full) control, and reads the state a screen shows. With CommNet switched off in the game's difficulty parameters it
// does nothing at all.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "ksp/input/control_types.hpp"
#include "ksp/math/vector3d.hpp"

namespace ksp {
class CelestialBody;
class Vessel;
}  // namespace ksp

namespace ksp::host {

class CommNetHost {
public:
    // one ground station (a CommNetHome component's serialized values; core/tools/wp39c/extract_commnet_homes.py)
    struct Station {
        std::string object;  // the owner's path, "<body>/<PQSCity object>"
        std::string nodeName, displayNodeName;
        bool isKSC = false, isPermanent = false;
        double antennaPower = 0.0;
        bool hasCityLatLon = false;  // a PQSCity2 owner: its serialized lat / lon tell equally named objects apart
        double cityLat = 0.0, cityLon = 0.0;
        double nodeLocal[3] = {0.0, 0.0, 0.0};  // nodeTransform in the city's frame
    };
    struct Line {
        Vector3d from, to;       // world positions
        std::string fromName, toName;
        double strength = 0.0;
        int kind = 0;            // HopType
        bool onPath = false;     // part of the active vessel's control path
    };

    CommNetHost();
    ~CommNetHost();

    // STATION blocks; throws on text that holds none or names a city that is not a stock one. Takes effect at the next Frame.
    void SetStations(const std::string& text);
    bool HasStations() const;
    const std::vector<Station>& Stations() const;

    // once per frame before the scene's loop, with the scene's bodies and the scaled frame time
    void Frame(const std::vector<CelestialBody*>& bodies, bool sceneHasNetwork, double deltaTime);
    void SceneEnd();

    bool Running() const;
    // false when the active vessel's control level has locked one of `t` (locks of other origin are not asked)
    bool Allows(ControlTypes t) const;
    // the ground stations that have a node in the running network
    int ActiveStations() const;
    std::vector<Line> Links() const;
    std::vector<Line> ControlPath(Vessel& v) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
