// WP-UE-71: the map view's extras in flight (include/kspcore/kspcore_map.h): launch site and KSC nodes, waypoints and NavWaypoint,
// contract orbits, click menus and the planetary resource overlay.
#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"
#include "ksp/resources/resource_overlay.hpp"
#include "kspcore/kspcore_map.h"

namespace ksp {
class CelestialBody;
class PartResourceDefinition;
class Vessel;
}

namespace ksp::host {

// WaypointManager's list, NavWaypoint's state and the contract orbit renderers. KSP keeps them on the map camera; here they are the
// process's, installed into the FinePrint seams before the scenario modules load and emptied when they are gone.
namespace MapRegistry {
void Install();
void Clear();
}

// A launch site of PSystemSetup, placed (LaunchSite.cs) or the KSC's node (KSCSiteNode.cs)
struct MapSite {
    std::string name;          // ISiteNode.GetName
    std::string displayName;
    int nodeType = 0;          // MapNode.SiteType: 0 launch site, 1 runway, 2 KSC
    double latitude = 0, longitude = 0;
    bool ksc = false;
};

class MapHost {
public:
    struct Seams {
        std::function<bool()> mapShown;
        std::function<void(Vessel*& vessel, CelestialBody*& body)> mapFocus;
        std::function<Vector3d()> cameraWorld;   // PlanetariumCamera in world metres
        std::function<CelestialBody*()> dominant;
        std::function<CelestialBody*()> home;    // Planetarium.fetch.Home: the sites are Kerbin's
        std::function<std::vector<MapSite>()> sites;
        std::function<void(const std::string& text, float seconds)> screenMessage;
    } seams;

    bool Command(const kspcore_command& c);   // false: not one of this header's
    void Update();                            // WaypointManager.LateUpdate's UpdateContractWaypoints, the overlay's LateUpdate
    bool View(kspcore_map_view& out);
    bool Menu(int kind, int id, double ut, kspcore_map_menu& out);
    bool Nav(const float attitude[4], kspcore_nav_waypoint& out);
    bool Overlay(kspcore_overlay_view& out);
    int SiteCount() const;

private:
    CelestialBody* FocusBody() const;
    void SelectOverlayBody();
    void ShowBiomes();
    int biomeBody_ = -1;  // the body whose biome map is the overlay, -1 none
    void GenerateOverlay();
    void ClearOverlay();
    const PartResourceDefinition* OverlayResource();

    // storage behind the returned pointers
    std::vector<kspcore_map_node> nodes_;
    std::vector<kspcore_map_orbit> orbits_;
    std::vector<kspcore_map_menu_entry> entries_;
    std::deque<std::string> strings_, menuStrings_;
    std::deque<std::vector<double>> points_;
    std::string menuHeader_, navIcon_, navName_, overlayName_;
    std::vector<MapSite> siteCache_;
    bool siteCacheMade_ = false;

    // OverlayGenerator
    bool overlayActive_ = false;
    int overlayStyle_ = 0;          // 0 until a body is shown: ResourceSetup.ResConfig.OverlayStyle
    int colorMode_ = 0, cutoff_ = 0;
    int overlayBody_ = -1;          // DisplayBody.flightGlobalsIndex
    std::string overlayResource_;   // DisplayResource.name, "" = the first of the list
    resources::OverlayTexture texture_;
    uint32_t revision_ = 0;
};

}  // namespace ksp::host
