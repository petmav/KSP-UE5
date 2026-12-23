// WP-44c: see include/ksp/ui/tracking_station.hpp. Our own screen: nothing here is a port of SpaceTracking.cs or of the KbApp_* panels.
// Where a rule of what the player may do is the game's, the line is cited.
#include "ksp/ui/tracking_station.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_enums.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui::ts {
namespace {

// ---- the one table of texts ------------------------------------------------------------------------------------------------------

struct Entry {
    const char* key;
    const char* value;
};

const Entry kTexts[] = {
    {"screen.title", "Tracking"},
    {"list.title", "Vessels"},
    {"list.empty", "Nothing to show. Clear the search or the filters."},
    {"list.search", "Search by name"},
    {"list.filter_type", "Type"},
    {"list.filter_body", "Body"},
    {"list.all_bodies", "All bodies"},
    {"sort.name", "Name"},
    {"sort.newest", "Newest"},
    {"sort.next_event", "Next event"},
    {"sort.distance", "Distance"},
    {"type.debris", "Debris"},
    {"type.spaceobject", "Space object"},
    {"type.unknown", "Unknown"},
    {"type.probe", "Probe"},
    {"type.relay", "Relay"},
    {"type.rover", "Rover"},
    {"type.lander", "Lander"},
    {"type.ship", "Ship"},
    {"type.plane", "Plane"},
    {"type.station", "Station"},
    {"type.base", "Base"},
    {"type.eva", "Kerbal outside"},
    {"type.flag", "Flag"},
    {"type.science_controller", "Science controller"},
    {"type.science_part", "Science equipment"},
    {"type.dropped_part", "Dropped part"},
    {"type.ground_part", "Placed part"},
    {"type.unknown_object", "Unknown object"},
    {"name.unknown_object", "Unknown object"},
    {"place.prelaunch", "Waiting to launch on {0}"},
    {"place.prelaunch_site", "Waiting to launch at {1}, {0}"},
    {"place.landed", "Landed on {0}"},
    {"place.landed_site", "Landed at {1}, {0}"},
    {"place.splashed", "Splashed down on {0}"},
    {"place.flying", "Flying in the atmosphere of {0}"},
    {"place.suborbital", "On a sub-orbital path over {0}"},
    {"place.orbiting", "In orbit around {0}"},
    {"place.escaping", "Leaving {0}"},
    {"place.docked", "Docked near {0}"},
    {"place.unknown", "Somewhere around {0}"},
    {"event.none", "Nothing coming up"},
    {"event.maneuver", "Manoeuvre"},
    {"event.periapsis", "Lowest point of the orbit"},
    {"event.apoapsis", "Highest point of the orbit"},
    {"panel.orbit", "Orbit"},
    {"panel.apoapsis", "Highest point"},
    {"panel.periapsis", "Lowest point"},
    {"panel.inclination", "Inclination"},
    {"panel.eccentricity", "Eccentricity"},
    {"panel.period", "One orbit takes"},
    {"panel.position", "Position"},
    {"panel.mass", "Mass"},
    {"panel.parts", "Parts"},
    {"panel.crew", "Crew"},
    {"panel.no_crew", "Nobody aboard"},
    {"panel.resources", "Resources"},
    {"panel.maneuver", "Next manoeuvre"},
    {"panel.mission_time", "Mission time"},
    {"panel.object_size", "Size class"},
    {"body.radius", "Radius"},
    {"body.mass", "Mass"},
    {"body.gravity", "Surface gravity"},
    {"body.day", "Length of a day"},
    {"body.rotation", "Turns once in"},
    {"body.no_rotation", "Does not turn"},
    {"body.locked", "Always shows its parent the same face"},
    {"body.atmosphere", "Atmosphere up to"},
    {"body.atmosphere_oxygen", "Air with oxygen up to"},
    {"body.no_atmosphere", "No atmosphere"},
    {"body.soi", "Gravity reaches"},
    {"body.orbit", "Orbits"},
    {"body.vessels", "Vessels here"},
    {"action.fly", "Fly"},
    {"action.rename", "Rename"},
    {"action.type", "Change type"},
    {"action.recover", "Recover"},
    {"action.end", "End mission"},
    {"action.track", "Start tracking"},
    {"action.stop_tracking", "Stop tracking"},
    {"action.confirm", "Yes, do it"},
    {"action.cancel", "Keep it"},
    {"confirm.end", "End the mission of {0}? The craft is destroyed and its crew is lost."},
    {"done.renamed", "Renamed to {0}."},
    {"done.type", "{0} is now listed as: {1}."},
    {"done.recovered", "{0} was recovered."},
    {"done.ended", "The mission of {0} is over."},
    {"done.tracking", "Now tracking {0}."},
    {"done.stopped", "No longer tracking {0}."},
    {"reason.no_vessel", "No vessel is selected."},
    {"reason.untracked", "This object is not one of your craft."},
    {"reason.fly_disabled", "This game does not allow flying from here."},
    {"reason.name_empty", "A vessel needs a name."},
    {"reason.type_fixed", "A kerbal, a flag or placed equipment keeps its type."},
    {"reason.type_not_allowed", "This craft cannot be given that type."},
    {"reason.not_landed_home", "Only a craft landed or splashed down on {0} can be recovered."},
    {"reason.recover_instead", "This craft can be brought back: recover it instead."},
    {"reason.end_disabled", "This game does not allow ending missions."},
    {"reason.tracking_level", "Upgrade the tracking station to track objects."},
    {"reason.owned", "This is already your craft."},
    {"reason.not_tracked", "This object is not being tracked."},
    {"reason.already_tracked", "This object is already being tracked."},
    {"reason.save_failed", "The game could not be saved."},
};
constexpr int kTextCount = static_cast<int>(sizeof(kTexts) / sizeof(kTexts[0]));

std::map<std::string, std::string>& Overrides() {
    static std::map<std::string, std::string> overrides;
    return overrides;
}

const Entry* Find(const std::string& key) {
    for (const Entry& e : kTexts)
        if (key == e.key) return &e;
    return nullptr;
}

std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

const char* TypeKey(VesselType t) {
    switch (t) {
        case VesselType::Debris: return "type.debris";
        case VesselType::SpaceObject: return "type.spaceobject";
        case VesselType::Probe: return "type.probe";
        case VesselType::Relay: return "type.relay";
        case VesselType::Rover: return "type.rover";
        case VesselType::Lander: return "type.lander";
        case VesselType::Ship: return "type.ship";
        case VesselType::Plane: return "type.plane";
        case VesselType::Station: return "type.station";
        case VesselType::Base: return "type.base";
        case VesselType::EVA: return "type.eva";
        case VesselType::Flag: return "type.flag";
        case VesselType::DeployedScienceController: return "type.science_controller";
        case VesselType::DeployedSciencePart: return "type.science_part";
        case VesselType::DroppedPart: return "type.dropped_part";
        case VesselType::DeployedGroundPart: return "type.ground_part";
        default: return "type.unknown";
    }
}

const Orbit* OrbitOf(const Vessel& v) {
    if (!v.orbitDriver || !v.orbitDriver->orbit || v.orbitDriver->orbit->referenceBody == nullptr) return nullptr;
    return v.orbitDriver->orbit.get();
}

bool Has(Vessel& v, DiscoveryLevels l) { return v.GetDiscoveryInfo().HaveKnowledgeAbout(l); }

}  // namespace

const char* Text(const std::string& key) {
    const auto it = Overrides().find(key);
    if (it != Overrides().end()) return it->second.c_str();
    if (const Entry* e = Find(key)) return e->value;
    return "";
}

bool SetText(const std::string& key, const std::string& value) {
    if (Find(key) == nullptr) return false;
    Overrides()[key] = value;
    return true;
}

int TextCount() { return kTextCount; }
const char* TextKey(int index) { return index >= 0 && index < kTextCount ? kTexts[index].key : nullptr; }
void ResetTexts() { Overrides().clear(); }

std::string Format(const std::string& key, const std::string& a, const std::string& b) {
    std::string s = Text(key);
    if (s.empty() && Find(key) == nullptr) return key;
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '{' && i + 2 < s.size() && s[i + 2] == '}' && (s[i + 1] == '0' || s[i + 1] == '1')) {
            out += s[i + 1] == '0' ? a : b;
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

// MapViewFiltering.cs: the filter bits of the vessel types (the KSPCORE_FILTER_* values of kspcore_view.h)
int FilterBit(int vesselType) {
    switch (static_cast<VesselType>(vesselType)) {
        case VesselType::Debris: return 0x1;
        case VesselType::Unknown: return 0x2;
        case VesselType::SpaceObject: return 0x4;
        case VesselType::Probe: return 0x8;
        case VesselType::Rover: return 0x10;
        case VesselType::Lander: return 0x20;
        case VesselType::Ship: return 0x40;
        case VesselType::Station: return 0x80;
        case VesselType::Base: return 0x100;
        case VesselType::EVA: return 0x200;
        case VesselType::Flag: return 0x400;
        case VesselType::Plane: return 0x800;
        case VesselType::Relay: return 0x1000;
        case VesselType::DeployedScienceController:
        case VesselType::DeployedSciencePart: return 0x4000;
        default: return 0x2;
    }
}

Vector3d Position(const Vessel& v) {
    const Orbit* o = OrbitOf(v);
    if (o != nullptr && !v.LandedOrSplashed()) return o->referenceBody->position + o->pos.xzy();
    return Vector3d(v.vesselTransform.position);
}

std::string BodyDisplayName(const CelestialBody& b) {
    std::string n = KSP::Localization::Localizer::Format(b.displayName());
    const size_t caret = n.find('^');  // the grammatical gender tag of the localization
    if (caret != std::string::npos) n.resize(caret);
    return n;
}

bool Unknown(const Vessel& v) { return !Has(const_cast<Vessel&>(v), DiscoveryLevels::StateVectors); }
bool Owned(const Vessel& v) { return const_cast<Vessel&>(v).GetDiscoveryInfo().Level() == DiscoveryLevels::Owned; }

std::pair<double, double> NextManeuver(const Vessel& v, double ut) {
    std::pair<double, double> best(-1.0, 0.0);
    for (const ConfigNode* n : v.flightPlanNode.GetNodes("MANEUVER")) {
        const auto t = n->GetValue("UT");
        const auto dv = n->GetValue("dV");
        if (!t) continue;
        const double at = dotnet::ParseDouble(*t);
        if (at < ut || (best.first >= 0.0 && at >= best.first)) continue;
        double magnitude = 0.0;
        if (dv) {
            const std::string s = *dv;
            const size_t c1 = s.find(','), c2 = c1 == std::string::npos ? c1 : s.find(',', c1 + 1);
            if (c2 != std::string::npos) {
                const double x = dotnet::ParseDouble(s.substr(0, c1)), y = dotnet::ParseDouble(s.substr(c1 + 1, c2 - c1 - 1)),
                             z = dotnet::ParseDouble(s.substr(c2 + 1));
                magnitude = std::sqrt(x * x + y * y + z * z);
            }
        }
        best = {at, magnitude};
    }
    return best;
}

NextEvent FindNextEvent(const Vessel& v, double ut) {
    NextEvent e;
    auto offer = [&e](EventKind kind, double at) {
        if (e.kind == EventKind::None || at < e.ut) e = {kind, at};
    };
    const std::pair<double, double> node = NextManeuver(v, ut);
    if (node.first >= 0.0) offer(EventKind::Maneuver, node.first);
    const Orbit* o = OrbitOf(v);
    const auto s = v.situation;
    if (o != nullptr && !v.LandedOrSplashed() &&
        (s == Vessel::Situations::ORBITING || s == Vessel::Situations::SUB_ORBITAL || s == Vessel::Situations::ESCAPING)) {
        const bool closed = o->eccentricity < 1.0;
        if (o->timeToPe > 0.0 && o->PeA() > 0.0) offer(EventKind::Periapsis, ut + o->timeToPe);
        if (closed && o->timeToAp > 0.0) offer(EventKind::Apoapsis, ut + o->timeToAp);
    }
    return e;
}

std::string PlaceText(const Vessel& v, bool unknown) {
    const Orbit* o = OrbitOf(v);
    const std::string body = o != nullptr ? BodyDisplayName(*o->referenceBody) : std::string();
    if (unknown) return Format("place.unknown", body);
    std::string site;
    if (!v.landedAt.empty())
        site = v.displaylandedAt.empty() ? std::string() : KSP::Localization::Localizer::Format(v.displaylandedAt);
    switch (v.situation) {
        case Vessel::Situations::PRELAUNCH: return site.empty() ? Format("place.prelaunch", body) : Format("place.prelaunch_site", body, site);
        case Vessel::Situations::LANDED: return site.empty() ? Format("place.landed", body) : Format("place.landed_site", body, site);
        case Vessel::Situations::SPLASHED: return Format("place.splashed", body);
        case Vessel::Situations::FLYING: return Format("place.flying", body);
        case Vessel::Situations::SUB_ORBITAL: return Format("place.suborbital", body);
        case Vessel::Situations::ESCAPING: return Format("place.escaping", body);
        case Vessel::Situations::DOCKED: return Format("place.docked", body);
        default: return Format("place.orbiting", body);
    }
}

namespace {
std::vector<KerbalRoster::PCM> CrewOf(Vessel& v) {
    if (v.loaded) return v.GetVesselCrew();
    return v.protoVessel != nullptr ? v.protoVessel->GetVesselCrew() : std::vector<KerbalRoster::PCM>();
}
}  // namespace

Row MakeRow(Vessel& v, double ut, const CelestialBody& home) {
    Row r;
    r.vesselId = v.persistentId;
    r.type = static_cast<int>(v.vesselType);
    r.situation = static_cast<int>(v.situation);
    r.unknown = Unknown(v);
    const Orbit* o = OrbitOf(v);
    if (o != nullptr) {
        r.bodyId = o->referenceBody->flightGlobalsIndex;
        r.bodyName = BodyDisplayName(*o->referenceBody);
    }
    r.name = Has(v, DiscoveryLevels::Name) ? v.GetDisplayName() : std::string(Text("name.unknown_object"));
    r.typeText = r.unknown ? Text("type.unknown_object") : Text(TypeKey(v.vesselType));
    r.placeText = PlaceText(v, r.unknown);
    if (r.unknown) return r;
    r.recoverable = Owned(v) && v.IsRecoverable();
    r.crewCount = static_cast<int>(CrewOf(v).size());
    r.launchTime = v.launchTime;
    r.missionTime = v.missionTime;
    r.nextManeuverUT = NextManeuver(v, ut).first;
    r.next = FindNextEvent(v, ut);
    r.distance = Vector3d::Distance(Position(v), home.position);
    return r;
}

std::vector<Row> BuildRows(const std::vector<Vessel*>& vessels, const Options& options, double ut, const CelestialBody& home) {
    std::vector<Row> rows;
    const std::string search = Lower(options.search);
    for (Vessel* v : vessels) {
        if (v == nullptr || v->state == Vessel::State::DEAD) continue;
        Row r = MakeRow(*v, ut, home);
        if ((options.typeMask & FilterBit(r.type)) == 0) continue;
        if (options.bodyId >= 0 && r.bodyId != options.bodyId) continue;
        if (!search.empty() && Lower(r.name).find(search) == std::string::npos) continue;
        rows.push_back(std::move(r));
    }
    // the natural order of each key; a vessel without the value goes last in both directions; ties by name, then id
    auto value = [&options](const Row& r, bool& known) -> double {
        known = true;
        switch (options.sort) {
            case SortKey::Newest: known = !r.unknown; return -r.launchTime;
            case SortKey::NextEvent: known = r.next.kind != EventKind::None; return r.next.ut;
            case SortKey::Distance: known = r.distance >= 0.0; return r.distance;
            default: return 0.0;
        }
    };
    const bool desc = options.descending;
    std::sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        bool ka = false, kb = false;
        const double va = value(a, ka), vb = value(b, kb);
        if (ka != kb) return ka;
        if (ka && va != vb) return desc ? va > vb : va < vb;
        const std::string la = Lower(a.name), lb = Lower(b.name);
        if (la != lb) return desc && options.sort == SortKey::Name ? la > lb : la < lb;
        return a.vesselId < b.vesselId;
    });
    return rows;
}

VesselPanel BuildVesselPanel(Vessel& v, double ut, const CelestialBody& home) {
    VesselPanel p;
    p.row = MakeRow(v, ut, home);
    if (!Owned(v)) p.objectSizeClass = static_cast<int>(v.GetDiscoveryInfo().objectSize());
    if (p.row.unknown) return p;
    const Orbit* o = OrbitOf(v);
    if (o != nullptr && !v.LandedOrSplashed()) {
        p.hasOrbit = true;
        p.apoapsisAltitude = o->ApA();
        p.periapsisAltitude = o->PeA();
        p.inclination = o->inclination;
        p.eccentricity = o->eccentricity;
        p.semiMajorAxis = o->semiMajorAxis;
        p.period = o->eccentricity < 1.0 ? o->period : std::numeric_limits<double>::infinity();
        p.timeToApoapsis = o->timeToAp;
        p.timeToPeriapsis = o->timeToPe;
    }
    p.latitude = v.latitude;
    p.longitude = v.longitude;
    p.altitude = v.altitude;
    p.maneuverDeltaV = NextManeuver(v, ut).second;
    for (const KerbalRoster::PCM& c : CrewOf(v)) p.crew.push_back({c->name().value_or(std::string()), c->trait.value_or(std::string())});
    // Vessel.cs:3441 GetUnloadedVesselMass: every part snapshot's mass plus amount x density of its resources
    auto add = [&p](const std::string& name, const std::string& title, double amount, double maxAmount) {
        for (ResourceTotal& t : p.resources)
            if (t.name == name) {
                t.amount += amount;
                t.maxAmount += maxAmount;
                return;
            }
        p.resources.push_back({name, title, amount, maxAmount});
    };
    if (v.protoVessel != nullptr && !v.loaded) {
        p.partCount = static_cast<int>(v.protoVessel->protoPartSnapshots.size());
        for (const auto& part : v.protoVessel->protoPartSnapshots) {
            p.mass += static_cast<double>(part->mass);
            for (const auto& res : part->resources) {
                if (res == nullptr || res->definition == nullptr) continue;
                p.mass += res->amount * static_cast<double>(res->definition->density());
                add(res->definition->name(), res->definition->displayName(), res->amount, res->maxAmount);
            }
        }
    }
    return p;
}

BodyPanel BuildBodyPanel(const CelestialBody& b, const std::vector<Vessel*>& vessels) {
    BodyPanel p;
    p.bodyId = b.flightGlobalsIndex;
    p.name = BodyDisplayName(b);
    p.description = KSP::Localization::Localizer::Format(b.bodyDescription);
    p.radius = b.Radius;
    p.mass = b.Mass;
    p.surfaceGravity = b.GeeASL * PhysicsGlobals::GravitationalAcceleration;
    p.rotates = b.rotates;
    p.tidallyLocked = b.tidallyLocked;
    p.rotationPeriod = b.rotationPeriod;
    p.solarDayLength = b.solarDayLength;
    p.atmosphere = b.atmosphere;
    p.oxygen = b.atmosphereContainsOxygen;
    p.atmosphereDepth = b.atmosphere ? b.atmosphereDepth : 0.0;
    p.sphereOfInfluence = b.sphereOfInfluence;
    const CelestialBody* parent = b.referenceBody();
    if (const Orbit* orbit = BodyOrbit(&b); orbit != nullptr && parent != nullptr && parent != &b) {
        const Orbit& o = *orbit;
        p.parentId = parent->flightGlobalsIndex;
        p.hasOrbit = true;
        p.semiMajorAxis = o.semiMajorAxis;
        p.orbitPeriod = o.period;
        p.inclination = o.inclination;
        p.eccentricity = o.eccentricity;
        p.apoapsisAltitude = o.ApA();
        p.periapsisAltitude = o.PeA();
    }
    for (const CelestialBody* c : b.orbitingBodies) p.moons.push_back(c->flightGlobalsIndex);
    for (Vessel* v : vessels) {
        if (v == nullptr || v->state == Vessel::State::DEAD || Unknown(*v)) continue;
        const Orbit* o = OrbitOf(*v);
        if (o != nullptr && o->referenceBody == &b) ++p.vesselCount;
    }
    return p;
}

unsigned AllowedTypes(const Vessel& v) {
    const VesselType t = v.vesselType;
    if (t == VesselType::EVA || t == VesselType::Flag || t == VesselType::DeployedScienceController ||
        t == VesselType::DeployedSciencePart || t == VesselType::DeployedGroundPart)
        return 0u;
    // Vessel.cs:4085-4111 lowestType: a craft with a space object part is offered "space object" where others are offered "debris"
    bool spaceObject = false;
    if (v.protoVessel != nullptr)
        for (const auto& part : v.protoVessel->protoPartSnapshots)
            if (part->partInfo != nullptr && part->partInfo->partPrefab && part->partInfo->partPrefab->fields.vesselType == static_cast<int>(VesselType::SpaceObject))
                spaceObject = true;
    unsigned mask = 1u << static_cast<int>(spaceObject ? VesselType::SpaceObject : VesselType::Debris);
    // the toggles of VesselRenameDialog
    for (VesselType a : {VesselType::Probe, VesselType::Relay, VesselType::Rover, VesselType::Lander, VesselType::Ship, VesselType::Plane,
                         VesselType::Station, VesselType::Base})
        mask |= 1u << static_cast<int>(a);
    return mask;
}

std::string Refusal(Vessel& v, Action a, const Permissions& p) {
    const bool owned = Owned(v);
    const bool tracked = !Unknown(v);
    switch (a) {
        case Action::Fly:  // SpaceTracking.cs:586 FlyVessel: only an owned vessel; TrackingStation.CanFlyVessel
            if (!owned) return "reason.untracked";
            return p.canFly ? "" : "reason.fly_disabled";
        case Action::Rename:
            return owned ? "" : "reason.untracked";
        case Action::ChangeType:  // Vessel.cs:4112: the type can only be changed for an owned vessel
            if (!owned) return "reason.untracked";
            return AllowedTypes(v) != 0u ? "" : "reason.type_fixed";
        case Action::Recover:  // SpaceTracking.cs:529 IsRecoverable (landed or splashed on the home world, Vessel.cs:679)
            if (!owned) return "reason.untracked";
            return v.IsRecoverable() ? "" : "reason.not_landed_home";
        case Action::End:  // SpaceTracking.cs:525-541: CanAbortVessel, and a recoverable vessel cannot be terminated
            if (!owned) return "reason.untracked";
            if (!p.canEnd) return "reason.end_disabled";
            return v.IsRecoverable() ? "reason.recover_instead" : "";
        case Action::Track:  // SpaceTracking.cs:546-563
            if (owned) return "reason.owned";
            if (!p.canTrackObjects) return "reason.tracking_level";
            return tracked ? "reason.already_tracked" : "";
        case Action::StopTracking:
            if (owned) return "reason.owned";
            return tracked ? "" : "reason.not_tracked";
        default:
            return "reason.no_vessel";
    }
}

}  // namespace ksp::ui::ts
