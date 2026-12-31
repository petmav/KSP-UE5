// WP-UE-71: the map view's extras in flight (host/map_host.hpp, include/kspcore/kspcore_map.h).
#include "map_host.hpp"

#include <algorithm>
#include <cmath>

#include "host_internal.hpp"
#include "ksp/career/format.hpp"
#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/core/cheat_options.hpp"
#include "ksp/terrain/biome_map.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/contracts/agents.hpp"
#include "ksp/contracts/contract_system.hpp"
#include "ksp/contracts/waypoints.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/random.hpp"
#include "ksp/fineprint/contract_defs.hpp"
#include "ksp/fineprint/parameters.hpp"
#include "ksp/fineprint/utilities.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/resources/planetary_resources.hpp"
#include "ksp/resources/resource_broker.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/ui/body_target.hpp"
#include "ksp/ui/flight_hud.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_view.h"

namespace ksp::host {
namespace {

using Localization = KSP::Localization::Localizer;
using FinePrint::Waypoint;
using L = Contracts::Lite::FinePrintEnvironment;

struct WaypointEntry {
    Waypoint* wp = nullptr;
    int id = 0;
    double height = 0, atLat = 1e9, atLon = 1e9;  // CachePositions' terrain altitude, remembered for one place
};

struct OrbitEntry {
    Contracts::Contract* contract = nullptr;
    Orbit* orbit = nullptr;  // the parameter's, gone only after its Cleanup
};

// NavWaypoint.cs
struct NavState {
    bool active = false, blinking = false;
    double latitude = 0, longitude = 0, altitude = 0, height = 0;
    std::string icon = "default", name;
    Color color;
    CelestialBody* body = nullptr;
};

struct Registry {
    std::vector<WaypointEntry> waypoints;
    std::vector<OrbitEntry> orbits;
    NavState nav;
    int nextId = 1000;
};

Registry& R() {
    static Registry r;
    return r;
}

// SystemUtilities.RandomColor (FinePrint/Utilities/SystemUtilities.cs:31): ColorHSV(random hue, saturation 1, brightness 1).ToColor
Color SeedColor(int seed) {
    KSPRandom random(seed);
    const float h = static_cast<float>(random.NextDouble());
    const float num = f32store(fx(h) * fx(6.0f));
    const int sector = static_cast<int>(std::floor(num));
    const float f = f32store(fx(num) - fx(static_cast<float>(sector)));
    const float q = f32store(1.0 - fx(f));
    const float t = f32store(1.0 - (1.0 - fx(f)));
    switch (sector) {
        case 0: return {1.0f, t, 0.0f, 1.0f};
        case 1: return {q, 1.0f, 0.0f, 1.0f};
        case 2: return {0.0f, 1.0f, t, 1.0f};
        case 3: return {0.0f, q, 1.0f, 1.0f};
        case 4: return {t, 0.0f, 1.0f, 1.0f};
        case 5:
        case 6: return {1.0f, 0.0f, q, 1.0f};
        default: return {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

const Color kYellowishGreen{0.396f, 0.96f, 0.3215f, 1.0f};  // XKCDColors.KSPYellowishGreen

std::string FullName(const Waypoint& w) {  // Waypoint.cs:124
    return w.name + (w.isClustered ? " " + Contracts::Lite::StringUtilities::IntegerToGreek(w.index) : "");
}

bool Using(const Waypoint& w) {  // NavWaypoint.cs IsUsing
    const NavState& n = R().nav;
    return n.latitude == w.latitude && n.longitude == w.longitude && n.altitude == w.altitude;
}

// NavWaypoint.cs Setup(Waypoint) and Activate
void NavigateTo(Waypoint& w) {
    NavState& n = R().nav;
    n.icon = w.id;
    n.name = FullName(w);
    n.color = w.seed == -1 ? kYellowishGreen : SeedColor(w.seed);
    n.latitude = w.latitude;
    n.longitude = w.longitude;
    n.altitude = w.altitude;
    if (CelestialBody* body = w.celestialBody()) n.body = body;
    n.height = n.body != nullptr ? n.body->TerrainAltitude(w.latitude, w.longitude) : 0.0;
}

void Deactivate() { R().nav.active = false; }

WaypointEntry* FindEntry(int id) {
    for (WaypointEntry& e : R().waypoints)
        if (e.id == id) return &e;
    return nullptr;
}

L::NavWaypointSeam& NavSeam() {
    static L::NavWaypointSeam seam{
        [] { return R().nav.active; },
        [](Waypoint* w) { return w != nullptr && Using(*w); },
        [] { return R().nav.blinking; },
        [](bool b) { R().nav.blinking = b; },
        [] { Deactivate(); },
        [](Waypoint* w) {
            if (w != nullptr) NavigateTo(*w);
        },
    };
    return seam;
}

bool ContractAlive(const Contracts::Contract* c) {
    Contracts::ContractSystem* s = Contracts::ContractSystem::Instance;
    if (s == nullptr) return false;
    for (const auto& owned : s->Contracts())
        if (owned.get() == c) return true;
    return false;
}

// the plain text of a caption: the colour tags are the node's colour here
std::string Plain(const std::string& text) {
    std::string out;
    bool tag = false;
    for (const char c : text) {
        if (c == '<') tag = true;
        else if (c == '>') tag = false;
        else if (!tag) out += c;
    }
    return out;
}

void Put3(double* to, const Vector3d& v) { to[0] = v.x, to[1] = v.y, to[2] = v.z; }
void Put4(float* to, const Color& c) { to[0] = c.r, to[1] = c.g, to[2] = c.b, to[3] = c.a; }

bool FlightPlanningUnlocked() {
    return GameVariables::Instance == nullptr || ScenarioUpgradeableFacilities::Instance == nullptr ||
           GameVariables::Instance->UnlockedFlightPlanning(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::MissionControl));
}

resources::OverlayConfig LoadOverlayConfig(int style) {  // OverlaySetup.cs LoadOverlayConfig
    static const char* const kNames[] = {"_LINES", "_DOTS", "_SOLID"};
    resources::OverlayConfig c;
    const std::vector<ConfigNode*> nodes =
        ProcessGameData().database.GetConfigNodes(std::string("RESOURCE_OVERLAY_CONFIGURATION") + kNames[std::clamp(style, 1, 3) - 1]);
    if (nodes.empty()) return c;
    const ConfigNode& n = *nodes.front();
    const auto integer = [&](const char* key, int& to) {
        if (const auto v = n.GetValue(key)) to = std::atoi(std::string(*v).c_str());
    };
    const auto number = [&](const char* key, float& to) {
        if (const auto v = n.GetValue(key)) to = static_cast<float>(std::atof(std::string(*v).c_str()));
    };
    integer("MapResolution", c.MapResolution);
    integer("InterpolationLevel", c.InterpolationLevel);
    number("LoOpacity", c.LoOpacity);
    number("HiOpacity", c.HiOpacity);
    number("GridWeight", c.GridWeight);
    number("LoColor", c.LoColor);
    number("HiColor", c.HiColor);
    integer("CapPixels", c.CapPixels);
    integer("FilterMode", c.FilterMode);
    return c;
}

}  // namespace

namespace MapRegistry {

void Install() {
    FinePrint::WaypointManagerSeam::addWaypoint = [](Waypoint* w) {  // WaypointManager.cs:47 AddWaypoint
        if (w == nullptr) return;
        for (const WaypointEntry& e : R().waypoints)
            if (e.wp == w) return;
        R().waypoints.push_back({w, R().nextId++});
    };
    FinePrint::WaypointManagerSeam::removeWaypoint = [](Waypoint* w) {  // :68 RemoveWaypoint
        std::erase_if(R().waypoints, [w](const WaypointEntry& e) { return e.wp == w; });
    };
    FinePrint::WaypointManagerSeam::findWaypoint = [](const Guid& id) -> Waypoint* {  // :139 FindWaypoint
        for (const WaypointEntry& e : R().waypoints)
            if (e.wp->navigationId == id) return e.wp;
        return nullptr;
    };
    L::waypointManagerPresent = [] { return HighLogic::LoadedSceneIsFlight; };
    L::lateralDistanceToVessel = [](Waypoint* w, Vessel* v) {  // WaypointManager.cs:179 LateralDistanceToVessel
        if (!HighLogic::LoadedSceneIsFlight) return std::numeric_limits<float>::infinity();
        if (v == nullptr) v = FlightGlobals::ActiveVessel;
        if (v == nullptr || v->mainBody() == nullptr || v->mainBody()->GetName() != w->celestialName) return std::numeric_limits<float>::infinity();
        return FinePrint::WaypointManager::Distance(v->latitude, v->longitude, v->altitude, w->latitude, w->longitude, v->altitude, v->mainBody());
    };
    L::navWaypoint = &NavSeam();
    L::setupOrbitRenderer = [](Contracts::Contract& c, Orbit& orbit) {  // ContractOrbitRenderer.Setup
        for (OrbitEntry& e : R().orbits)
            if (e.orbit == &orbit) return;
        R().orbits.push_back({&c, &orbit});
    };
    L::cleanupOrbitRenderer = [](Contracts::Contract& c) {
        std::erase_if(R().orbits, [&c](const OrbitEntry& e) { return e.contract == &c; });
    };
    L::orbitRendererDriverOrbit = [](Orbit& orbit) { return &orbit; };
}

void Clear() {
    R().waypoints.clear();
    R().orbits.clear();
    R().nav = NavState();
    // the next session installs its own; capi.lifetime wants no hook left that points here
    FinePrint::WaypointManagerSeam::addWaypoint = nullptr;
    FinePrint::WaypointManagerSeam::removeWaypoint = nullptr;
    FinePrint::WaypointManagerSeam::findWaypoint = nullptr;
    L::waypointManagerPresent = nullptr;
    L::lateralDistanceToVessel = nullptr;
    L::navWaypoint = nullptr;
    L::setupOrbitRenderer = nullptr;
    L::cleanupOrbitRenderer = nullptr;
    L::orbitRendererDriverOrbit = nullptr;
}

}  // namespace MapRegistry

CelestialBody* MapHost::FocusBody() const {  // CelestialUtilities.MapFocusBody
    Vessel* vessel = nullptr;
    CelestialBody* body = nullptr;
    if (seams.mapFocus) seams.mapFocus(vessel, body);
    if (body != nullptr) return body;
    if (vessel != nullptr && vessel->mainBody() != nullptr) return vessel->mainBody();
    return FlightGlobals::ActiveVessel != nullptr ? FlightGlobals::ActiveVessel->mainBody() : nullptr;
}

int MapHost::SiteCount() const { return static_cast<int>(siteCache_.size()); }

void MapHost::Update() {
    Contracts::ContractSystem* contracts = Contracts::ContractSystem::Instance;
    if (!seams.mapShown || !seams.mapShown()) return;
    ShowBiomes();
    if (!siteCacheMade_ && seams.sites) siteCache_ = seams.sites(), siteCacheMade_ = true;
    // career only, as UpdateContractWaypoints (WaypointManager.cs:120)
    if (contracts != nullptr && HighLogic::CurrentGame() != nullptr && HighLogic::CurrentGame()->Mode == Game::Modes::CAREER) {
        CelestialBody* focus = FocusBody();
        std::vector<Contracts::ContractParameter*> all;
        for (const auto& c : contracts->Contracts()) {
            all.clear();
            c->AllParameters(all);
            for (Contracts::ContractParameter* p : all)
                if (auto* w = dynamic_cast<Contracts::Parameters::WaypointParameter*>(p))
                    w->UpdateWaypoints(focus != nullptr && focus == w->TargetBody);
        }
    }
    SelectOverlayBody();
}

bool MapHost::View(kspcore_map_view& out) {
    out = kspcore_map_view{};
    out.struct_size = sizeof(kspcore_map_view);
    nodes_.clear();
    orbits_.clear();
    strings_.clear();
    points_.clear();
    if (!seams.mapShown || !seams.mapShown()) return true;
    CelestialBody* dominant = seams.dominant ? seams.dominant() : nullptr;
    CelestialBody* focus = FocusBody();
    if (dominant == nullptr) return true;
    const Vector3d centre = dominant->position;
    const Vector3d camera = seams.cameraWorld ? seams.cameraWorld() : centre;
    const int filter = SaveEnvironment::Current().mapViewFilteringVesselTypeFilter;
    const double inverseScale = 1.0 / 6000.0;
    const auto text = [&](std::string s) {
        strings_.push_back(std::move(s));
        return strings_.back().c_str();
    };
    const auto distance = focus != nullptr ? (camera - focus->position).magnitude() * inverseScale : std::numeric_limits<double>::max();

    // SiteNode.cs: the launch sites and the KSC, filtered by the launch site button (MapViewFiltering's Site bit)
    CelestialBody* home = seams.home ? seams.home() : nullptr;
    if (home != nullptr && (filter & 0x2000) != 0) {
        for (size_t i = 0; i < siteCache_.size(); ++i) {
            const MapSite& s = siteCache_[i];
            kspcore_map_node n{};
            n.struct_size = sizeof(n);
            n.kind = s.ksc ? KSPCORE_MAP_SITE_KSC : KSPCORE_MAP_SITE_LAUNCH;
            n.id = static_cast<int32_t>(i) + 1;
            n.body_id = home->flightGlobalsIndex;
            const double height = home->TerrainAltitude(s.latitude, s.longitude);
            Put3(n.position, home->GetWorldSurfacePosition(s.latitude, s.longitude, height) - centre);
            Put4(n.color, Color::white());
            Put4(n.text_color, Color::white());
            n.navigatable = 1;
            n.icon = text(s.nodeType == 2 ? "ksc" : s.nodeType == 1 ? "runway" : "launchsite");
            n.caption = text(s.displayName);
            const NavState& nav = R().nav;
            n.navigating = nav.active && nav.latitude == s.latitude && nav.longitude == s.longitude;
            nodes_.push_back(n);
        }
    }

    // FinePrint/Waypoint.cs:283-440: occlusion, zoom fade (to its target value at once) and the node's caption
    for (WaypointEntry& e : R().waypoints) {
        Waypoint& w = *e.wp;
        CelestialBody* body = w.celestialBody();
        if (!w.visible || body == nullptr || focus == nullptr || focus->GetName() != w.celestialName) continue;
        Vector3d surface;
        Vector3d world;
        if (w.isOnSurface) {
            if (e.atLat != w.latitude || e.atLon != w.longitude)
                e.height = body->TerrainAltitude(w.latitude, w.longitude), e.atLat = w.latitude, e.atLon = w.longitude;
            surface = body->GetWorldSurfacePosition(w.latitude, w.longitude, e.height + w.altitude);
            world = surface;
        } else {
            world = Vector3d(w.orbitPosition);
        }
        const bool occluded = w.isOnSurface && Vector3d::Angle(camera - surface, body->position - surface) <= 90.0;
        const double fade = body != nullptr ? (w.isOnSurface ? body->Radius * inverseScale * 20.0 : body->sphereOfInfluence * inverseScale * 10.0) : 0;
        const bool within = distance <= fade;
        const float alpha = !occluded && within ? 1.0f : (within ? 0.6f : 0.0f);
        if (!(alpha > 0.0f)) continue;
        kspcore_map_node n{};
        n.struct_size = sizeof(n);
        n.kind = KSPCORE_MAP_SITE_WAYPOINT;
        n.id = e.id;
        n.body_id = body->flightGlobalsIndex;
        Put3(n.position, world - centre);
        Color icon = SeedColor(w.seed);
        icon.a = alpha;
        Put4(n.color, icon);
        Color tint{0.996078f, 0.996078f, 0.996078f, 1.0f};  // HexFormat.KSPNeutralUIGrey
        Contracts::Contract* contract = w.contractReference;
        if (contract != nullptr && ContractAlive(contract))
            tint = contract->ContractState() == Contracts::Contract::State::Active ? Color{0.756863f, 0.972549f, 0.039216f, 1.0f}   // Chartreuse
                                                                                   : Color{0.996078f, 0.701961f, 0.031373f, 1.0f};  // Amber
        else if (w.isCustom)
            tint = {0.67451f, 1.0f, 0.988235f, 1.0f};  // LightCyan
        Put4(n.text_color, tint);
        n.navigatable = w.isNavigatable;
        n.custom = w.isCustom;
        n.navigating = R().nav.active && Using(w);
        n.occluded = occluded;
        n.icon = text(w.id);
        std::string caption;
        if (w.enableTooltip && within && !occluded) {
            caption = w.isOnSurface ? Localization::Format("#autoLOC_7003011", {FullName(w)}) : FullName(w);
            std::string lines[3];
            if (contract != nullptr && ContractAlive(contract) && contract->Agent() != nullptr)
                lines[0] = Localization::Format("#autoLOC_7003010", {contract->Agent()->Title()});
            if (!w.nodeCaption1.empty()) lines[0] = w.nodeCaption1;
            lines[1] = w.nodeCaption2;
            lines[2] = w.nodeCaption3;
            for (const std::string& line : lines)
                if (!line.empty()) caption += "\n" + line;
        }
        n.caption = text(Plain(caption));
        nodes_.push_back(n);
    }

    // ContractOrbitRenderer.cs over OrbitTargetRenderer.cs: drawn while the map's focus is the orbit's body
    Vessel* active = FlightGlobals::ActiveVessel;
    OrbitRendererBase renderer;
    for (const OrbitEntry& e : R().orbits) {
        Orbit* orbit = e.orbit;
        if (!ContractAlive(e.contract) || orbit == nullptr || orbit->referenceBody == nullptr || orbit->referenceBody != focus) continue;
        renderer.UpdateSpline(*orbit);
        kspcore_map_orbit o{};
        o.struct_size = sizeof(o);
        o.reference_body_id = orbit->referenceBody->flightGlobalsIndex;
        o.active = e.contract->ContractState() == Contracts::Contract::State::Active;
        const Color colour = SeedColor(e.contract->MissionSeed());
        o.color[0] = colour.r, o.color[1] = colour.g, o.color[2] = colour.b;
        std::vector<double>& points = points_.emplace_back();
        for (const Vector3d& p : renderer.orbitPoints) {
            const Vector3d q = p - centre;
            points.push_back(q.x), points.push_back(q.y), points.push_back(q.z);
        }
        o.point_count = static_cast<uint32_t>(renderer.orbitPoints.size());
        o.points = points.data();
        Put3(o.ap, renderer.apNodeWorldPosition(*orbit) - centre);
        Put3(o.pe, renderer.peNodeWorldPosition(*orbit, *orbit->referenceBody) - centre);
        Put3(o.an, renderer.ascNodeWorldPosition(*orbit) - centre);
        Put3(o.dn, renderer.descNodeWorldPosition(*orbit) - centre);
        const std::string agent = e.contract->Agent() != nullptr ? e.contract->Agent()->Title() : std::string();
        const auto caption = [&](const char* head, const char* line, const std::string& value) {
            return text(Plain(Localization::Format(head, {"", value, ""})) + "\n" + Plain(Localization::Format(line, {"", agent, ""})));
        };
        o.ap_caption = caption("#autoLOC_277907", "#autoLOC_277910", career::LocalizeNumber(orbit->ApA(), "N0"));
        o.pe_caption = caption("#autoLOC_277915", "#autoLOC_277918", career::LocalizeNumber(orbit->PeA(), "N0"));
        o.an_visible = active != nullptr && active->orbitDriver != nullptr && active->orbit().referenceBody == orbit->referenceBody;
        double inclination = 0.0;
        if (o.an_visible) {
            inclination = dotnet::Math::Round(active->orbit().GetRelativeInclination(*orbit), 1, dotnet::MidpointRounding::ToEven);
            if (std::isnan(inclination)) inclination = 0.0;
        }
        o.an_caption = caption("#autoLOC_277932", "#autoLOC_277935", career::LocalizeNumber(inclination, "0"));
        o.dn_caption = caption("#autoLOC_277943", "#autoLOC_277946", career::LocalizeNumber(0.0 - inclination, "0"));
        orbits_.push_back(o);
    }

    out.node_count = static_cast<uint32_t>(nodes_.size());
    out.nodes = nodes_.data();
    out.orbit_count = static_cast<uint32_t>(orbits_.size());
    out.orbits = orbits_.data();
    out.site_count = static_cast<int32_t>(siteCache_.size());
    return true;
}

// The click menus: OrbitTargeter.cs:559-571 (a conic point; an object), Waypoint.cs:436 (a waypoint or site node)
bool MapHost::Menu(int kind, int id, double ut, kspcore_map_menu& out) {
    out = kspcore_map_menu{};
    out.struct_size = sizeof(out);
    entries_.clear();
    menuStrings_.clear();
    menuHeader_.clear();
    const auto entry = [&](const std::string& label, int command, int i0, double d0, bool enabled) {
        menuStrings_.push_back(label);
        entries_.push_back({static_cast<uint32_t>(sizeof(kspcore_map_menu_entry)), menuStrings_.back().c_str(), command, i0, d0, enabled ? 1 : 0});
    };
    Vessel* active = FlightGlobals::ActiveVessel;
    const bool flight = HighLogic::LoadedSceneIsFlight;
    ITargetable* target = FlightGlobals::VesselTarget();
    if (kind == KSPCORE_MAP_MENU_PATCH) {
        if (!flight || !FlightPlanningUnlocked()) return true;
        menuHeader_ = "T " + KSPUtil::PrintTime(Planetarium::GetUniversalTime() - ut, 3, true);  // OrbitTargeter.cs GetETAString
        entry(Localization::Format("#autoLOC_465466"), KSPCORE_CMD_MANEUVER_ADD, 0, ut, true);
        // AutoWarpToUT.cs: with a node before the point the warp stops at its burn
        PatchedConicSolver* solver = active != nullptr ? active->patchedConicSolver : nullptr;
        std::string label = Localization::Format("#autoLOC_465519");
        double to = ut;
        if (solver != nullptr && !solver->maneuverNodes.empty() && ut >= solver->maneuverNodes[0]->UT) {
            const auto& node = *solver->maneuverNodes[0];
            label = Localization::Format("#autoLOC_465524");
            const double margin = static_cast<double>(GameSettings::WARP_TO_MANNODE_MARGIN);
            to = node.startBurnIn > 0.0 ? node.startBurnIn + Planetarium::GetUniversalTime() - margin : node.UT - margin;
        }
        entry(label, KSPCORE_CMD_MAP_WARP_TO, 0, to, true);
    } else if (kind == KSPCORE_MAP_MENU_VESSEL) {
        Vessel* v = nullptr;
        for (Vessel* other : FlightGlobals::Vessels)
            if (other != nullptr && static_cast<int>(other->persistentId) == id) v = other;
        if (v == nullptr || v == active) return true;
        menuHeader_ = Localization::Format("#autoLOC_7001301", {v->GetDisplayName()});
        const bool isTarget = target == static_cast<ITargetable*>(v);
        if (flight && (isTarget || v->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::StateVectors)))  // SetAsTarget.cs
            entry(Localization::Format(isTarget ? "#autoLOC_465805" : "#autoLOC_465801"),
                  isTarget ? KSPCORE_CMD_CLEAR_TARGET : KSPCORE_CMD_SET_TARGET_VESSEL, id, 0.0, true);
        if (v->GetDiscoveryInfo().Level() == DiscoveryLevels::Owned)  // FocusObject.cs
            entry(Localization::Format("#autoLOC_465671"), KSPCORE_CMD_SET_ACTIVE_VESSEL, id, 0.0, true);
        else
            entry(Localization::Format("#autoLOC_465675"), KSPCORE_CMD_MAP_TRACKING_STATION, id, 0.0, true);
    } else if (kind == KSPCORE_MAP_MENU_BODY) {
        CelestialBody* body = nullptr;
        for (CelestialBody* b : FlightGlobals::Bodies())
            if (b->flightGlobalsIndex == id) body = b;
        if (body == nullptr) return true;
        menuHeader_ = Localization::Format("#autoLOC_7001301", {body->displayName()});
        ITargetable* t = ui::BodyTargetable(*body);
        const bool orbits = body->referenceBody() != nullptr && body->referenceBody() != body;
        if (flight && orbits && t != nullptr)
            entry(Localization::Format(target == t ? "#autoLOC_465805" : "#autoLOC_465801"),
                  target == t ? KSPCORE_CMD_CLEAR_TARGET : KSPCORE_CMD_SET_TARGET_BODY, id, 0.0, true);
        entry(Localization::Format("#autoLOC_465679"), KSPCORE_CMD_MAP_SET_TARGET, -1, 0.0, true);
    } else if (kind == KSPCORE_MAP_MENU_NODE) {
        bool navigatable = false, custom = false, navigating = false;
        if (id >= 1 && id <= static_cast<int>(siteCache_.size())) {
            const MapSite& s = siteCache_[static_cast<size_t>(id - 1)];
            menuHeader_ = s.displayName;
            navigatable = true;
            navigating = R().nav.active && R().nav.latitude == s.latitude && R().nav.longitude == s.longitude;
        } else if (WaypointEntry* e = FindEntry(id)) {
            menuHeader_ = FullName(*e->wp);
            navigatable = e->wp->isNavigatable;
            custom = e->wp->isCustom;
            navigating = R().nav.active && Using(*e->wp);
        }
        if (flight && navigatable)  // WaypointNavigation.cs
            entry(Localization::Format(navigating ? "#autoLOC_7003270" : "#autoLOC_7003269"), KSPCORE_CMD_WAYPOINT_NAVIGATE, id, 0.0, true);
        if (custom)  // DeleteCustomWaypoint.cs
            entry(Localization::Format("#autoLOC_465577"), KSPCORE_CMD_WAYPOINT_DELETE, id, 0.0, true);
    }
    out.header = menuHeader_.c_str();
    out.entry_count = static_cast<uint32_t>(entries_.size());
    out.entries = entries_.data();
    return true;
}

bool MapHost::Command(const kspcore_command& c) {
    switch (c.kind) {
        case KSPCORE_CMD_MAP_WARP_TO:  // AutoWarpToUT.cs OnSelect
            if (TimeWarp::fetch != nullptr) TimeWarp::fetch->WarpTo(c.d0);
            return true;
        case KSPCORE_CMD_WAYPOINT_NAVIGATE: {  // WaypointNavigation.cs OnSelect
            Waypoint site;
            Waypoint* w = nullptr;
            if (c.i0 >= 1 && c.i0 <= static_cast<int>(siteCache_.size())) {
                // SiteNode.cs SetupWaypoint
                const MapSite& s = siteCache_[static_cast<size_t>(c.i0 - 1)];
                CelestialBody* home = seams.home ? seams.home() : nullptr;
                if (home == nullptr) return true;
                site.celestialName = home->GetName();
                site.latitude = s.latitude;
                site.longitude = s.longitude;
                site.name = s.displayName;
                site.id = s.nodeType == 2 ? "ksc" : s.nodeType == 1 ? "runway" : "launchsite";
                site.seed = -1;
                site.isOnSurface = site.isNavigatable = true;
                w = &site;
            } else if (WaypointEntry* e = FindEntry(c.i0)) {
                w = e->wp;
            }
            if (w == nullptr || !w->isNavigatable || !HighLogic::LoadedSceneIsFlight) return true;
            if (R().nav.active && Using(*w)) {
                if (seams.screenMessage) seams.screenMessage(Localization::Format("#autoLOC_465864"), 2.5f);
                R().nav = NavState();  // Clear and Deactivate
            } else {
                if (seams.screenMessage) seams.screenMessage(Localization::Format("#autoLOC_7003247", {FullName(*w)}), 2.5f);
                NavigateTo(*w);
                R().nav.active = true;
            }
            return true;
        }
        case KSPCORE_CMD_WAYPOINT_DELETE: {  // DeleteCustomWaypoint.cs OnSelect
            WaypointEntry* e = FindEntry(c.i0);
            if (e == nullptr || !e->wp->isCustom) return true;
            Waypoint* w = e->wp;
            if (R().nav.active && Using(*w)) {
                if (seams.screenMessage) seams.screenMessage(Localization::Format("#autoLOC_282620"), 2.5f);
                Deactivate();
            }
            if (seams.screenMessage) seams.screenMessage(Localization::Format("#autoLOC_7003245", {FullName(*w)}), 2.5f);
            ScenarioCustomWaypoints::RemoveWaypoint(w);
            return true;
        }
        case KSPCORE_CMD_MAP_TRACKING_STATION: return true;
        case KSPCORE_CMD_OVERLAY_SELECT: {  // KbApp_PlanetResources.cs ResourceListAndPiechart_select
            if (c.text == nullptr || ResourceMap::Instance() == nullptr) return true;
            std::string name = c.text;
            for (const std::string& n : ResourceMap::Instance()->FetchAllResourceNames(HarvestTypes::Planetary)) {
                const PartResourceDefinition* def = PartResourceLibrary::Instance()->GetDefinition(n);
                if (def != nullptr && def->displayName() == name) name = n;
            }
            SelectOverlayBody();
            if (overlayActive_ && overlayResource_ == name) {
                ClearOverlay();
                return true;
            }
            overlayResource_ = name;
            overlayActive_ = true;
            GenerateOverlay();
            return true;
        }
        case KSPCORE_CMD_OVERLAY_STYLE:
            overlayStyle_ = std::clamp(c.i0, 1, 3);
            break;
        case KSPCORE_CMD_OVERLAY_COLOR:
            colorMode_ = std::clamp(c.i0, 0, 3);
            break;
        case KSPCORE_CMD_OVERLAY_CUTOFF:  // ResourcesCtrlCutoff
            cutoff_ = std::clamp(c.i0, 0, 100);
            break;
        default: return false;
    }
    if (overlayActive_) GenerateOverlay();
    return true;
}

// the body the map looks at, as OverlayGenerator follows the map focus (OverlayGenerator.cs:143)
void MapHost::SelectOverlayBody() {
    CelestialBody* body = FocusBody();
    if (body == nullptr) return;
    if (body->flightGlobalsIndex != overlayBody_) {
        ClearOverlay();
        overlayBody_ = body->flightGlobalsIndex;
    }
    if (overlayStyle_ == 0) {
        const ResourceSetup::ResourceConfig* config = ResourceSetup::Instance().ResConfig();
        overlayStyle_ = config != nullptr && config->OverlayStyle > 0 ? config->OverlayStyle : 1;
    }
}

void MapHost::ClearOverlay() {
    if (overlayActive_) ++revision_;
    overlayActive_ = false;
    texture_ = {};
}

const PartResourceDefinition* MapHost::OverlayResource() {
    if (ResourceMap::Instance() == nullptr) return nullptr;
    std::string name = overlayResource_;
    if (name.empty()) {
        const std::vector<std::string> names = ResourceMap::Instance()->FetchAllResourceNames(HarvestTypes::Planetary);
        if (names.empty()) return nullptr;
        name = names.front();
    }
    return PartResourceLibrary::Instance()->GetDefinition(name);
}

// The cheat screen's "biomes visible in map" (the toggle of BiomesVisibleInMap.cs:30): the body's biome map (CompileToTexture: its pixels as they
// are) takes the place of the resource overlay; whichever of the two is set last stays
void MapHost::ShowBiomes() {
    CelestialBody* body = CheatOptions::BiomesVisible ? FocusBody() : nullptr;
    const BiomeRaster* raster = body != nullptr && body->BiomeMap ? biome_maps::Find(body->BiomeMap->origin.name) : nullptr;
    if (raster == nullptr) {
        if (biomeBody_ >= 0) ClearOverlay();
        biomeBody_ = -1;
        return;
    }
    if (biomeBody_ == body->flightGlobalsIndex) return;
    biomeBody_ = overlayBody_ = body->flightGlobalsIndex;
    const std::vector<uint8_t> rgb = raster->Decode();
    texture_ = {};
    texture_.width = raster->Width();
    texture_.height = raster->Height();
    texture_.rgba.resize(rgb.size() / 3 * 4);
    for (size_t i = 0, j = 0; i < rgb.size(); i += 3, j += 4) {
        texture_.rgba[j] = rgb[i];
        texture_.rgba[j + 1] = rgb[i + 1];
        texture_.rgba[j + 2] = rgb[i + 2];
        texture_.rgba[j + 3] = 255;
    }
    overlayActive_ = true;
    ++revision_;
}

// OverlayGenerator.cs:391 GenerateOverlay
void MapHost::GenerateOverlay() {
    CelestialBody* body = nullptr;
    for (CelestialBody* b : FlightGlobals::Bodies())
        if (b->flightGlobalsIndex == overlayBody_) body = b;
    ResourceMap* map = ResourceMap::Instance();
    const PartResourceDefinition* resource = OverlayResource();
    ResourceScenario* scenario = ResourceScenario::Instance();
    if (body == nullptr || map == nullptr || resource == nullptr || scenario == nullptr) {
        ClearOverlay();
        return;
    }
    if (!map->IsPlanetScanned(overlayBody_)) {
        if (seams.screenMessage) seams.screenMessage(Localization::Format("#autoLOC_6001070", {body->displayName()}), 5.0f);
        ClearOverlay();
        return;
    }
    const resources::OverlayConfig config = LoadOverlayConfig(overlayStyle_);
    if (config.MapResolution <= 0) {
        ClearOverlay();
        return;
    }
    resources::OverlayRequest request;
    request.style = overlayStyle_;
    request.mode = static_cast<resources::MapDisplayTypes>(colorMode_);
    request.cutoff = cutoff_;
    request.resourceColor = resource->color();
    request.seed = scenario->gameSettings()->Seed;
    float high = 0.0f, low = 1.0f;  // OverlayGenerator.cs:419, :448
    bool any = false;
    for (const auto& summary : ResourceCache::Instance().AbundanceCache()) {
        if (summary->BodyId != overlayBody_ || summary->ResourceName != resource->name() || summary->HarvestType != HarvestTypes::Planetary) continue;
        if (summary->Abundance > high) high = summary->Abundance;
        if (static_cast<double>(summary->Abundance) > 1E-09) {
            any = true;
            if (summary->Abundance < low) low = summary->Abundance;
        }
    }
    request.maxAbundance = high;
    request.minAbundance = any ? low : 0.0f;
    AbundanceRequest ask;
    ask.BodyId = overlayBody_;
    ask.CheckForLock = true;
    ask.ResourceName = resource->name();
    ask.ResourceType = HarvestTypes::Planetary;
    request.abundance = [&](double latitude, double longitude, bool bypass) {
        ask.Latitude = latitude;
        ask.Longitude = longitude;
        ask.ExcludeVariance = bypass;
        return map->GetAbundance(ask);
    };
    texture_ = resources::CreateOverlayTexture(config, request);
    ++revision_;
}

bool MapHost::Overlay(kspcore_overlay_view& out) {
    out = kspcore_overlay_view{};
    out.struct_size = sizeof(out);
    const PartResourceDefinition* resource = overlayResource_.empty() ? nullptr : PartResourceLibrary::Instance()->GetDefinition(overlayResource_);
    overlayName_ = resource != nullptr ? resource->displayName() : std::string();
    out.active = overlayActive_ ? 1 : 0;
    out.body_id = overlayBody_;
    out.scanned = ResourceMap::Instance() != nullptr && overlayBody_ >= 0 && ResourceMap::Instance()->IsPlanetScanned(overlayBody_) ? 1 : 0;
    out.resource = overlayName_.c_str();
    out.style = overlayStyle_;
    out.color_mode = colorMode_;
    out.cutoff = cutoff_;
    out.width = texture_.width;
    out.height = texture_.height;
    out.rgba = texture_.rgba.empty() ? nullptr : texture_.rgba.data();
    out.revision = revision_;
    return true;
}

// NavWaypoint.cs: NavigationVector, UpdateVisualPosition, UpdateVisualAppearance, IsVisible
bool MapHost::Nav(const float attitude[4], kspcore_nav_waypoint& out) {
    out = kspcore_nav_waypoint{};
    out.struct_size = sizeof(out);
    NavState& n = R().nav;
    navIcon_ = n.icon, navName_ = n.name;
    out.icon = navIcon_.c_str();
    out.name = navName_.c_str();
    Put4(out.color, n.color);
    out.active = n.active ? 1 : 0;
    Vessel* v = FlightGlobals::ActiveVessel;
    if (!n.active || v == nullptr || n.body == nullptr) return true;
    const Vector3d world = n.body->GetWorldSurfacePosition(n.latitude, n.longitude, n.height + n.altitude);
    const Vector3d from = v->GetWorldPos3D();
    out.distance = (world - from).magnitude();
    const Vector3f direction = (world.ToVector3f() - from.ToVector3f()).normalized();
    const Quaternionf gymbal(attitude[0], attitude[1], attitude[2], attitude[3]);
    const float scale = 112.0f, cutoff = 2.0f;  // NavBall.vectorUnitScale, vectorUnitCutoff (prefab values)
    const Vector3f at = gymbal * Vector3f(direction.x * scale, direction.y * scale, direction.z * scale);
    out.position[0] = at.x, out.position[1] = at.y, out.position[2] = at.z;
    const bool ghosted = FinePrint::ContractDefs::SurveyNavigationGhosting || GameSettings::NAVIGATION_GHOSTING;
    const bool blink = !n.blinking || Mathf::Repeat(Time::time * 2.0f, 2.0f) > 0.5f;
    out.visible = (ghosted || at.z >= cutoff) && blink ? 1 : 0;
    const Vector3f unit = at.normalized();
    out.opacity = std::clamp(unit.z, ghosted ? 0.3f : 0.0f, 1.0f);
    return true;
}

}  // namespace ksp::host
