// WP-44c: the view-model of a tracking station of our own design (not a port of SpaceTracking.cs / KbApp_*): the vessel list with search,
// filters and sorting, the vessel and body panels, what can be done with the selected vessel and why not, and the one table of all texts.
// What it agrees with is the simulation: every number is read from the vessels, orbits, saves and bodies core already has. The rules of the
// actions are the game's (cited at each); the wording and the layout are ours.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "ksp/math/vector3d.hpp"

namespace ksp {
class CelestialBody;
class Vessel;
}

namespace ksp::ui::ts {

// ---- texts -----------------------------------------------------------------------------------------------------------------------
// Every text of the screen, by key. `{0}` / `{1}` are replaced by Format. A translation replaces entries (SetText); an unknown key
// gives the key itself.
const char* Text(const std::string& key);
bool SetText(const std::string& key, const std::string& value);  // false: no such key
int TextCount();
const char* TextKey(int index);  // nullptr out of range
void ResetTexts();
std::string Format(const std::string& key, const std::string& a = std::string(), const std::string& b = std::string());

// ---- list ------------------------------------------------------------------------------------------------------------------------

enum class SortKey : int { Name = 0, Newest = 1, NextEvent = 2, Distance = 3 };
enum class EventKind : int { None = 0, Maneuver = 1, Periapsis = 2, Apoapsis = 3 };

struct Options {
    std::string search;             // case-insensitive substring of the name (ASCII letters)
    int typeMask = 0x7FFFFFFF;      // KSPCORE_FILTER_* bits that are shown
    int bodyId = -1;                // flightGlobalsIndex; -1: every body
    SortKey sort = SortKey::Name;
    bool descending = false;        // reverses the natural order of the key
};

struct NextEvent {
    EventKind kind = EventKind::None;
    double ut = 0.0;
};

struct Row {
    uint32_t vesselId = 0;          // Vessel.persistentId
    int type = 0;                   // VesselType
    int bodyId = -1;
    int situation = 0;              // Vessel.Situations
    bool unknown = false;           // no knowledge of its state vectors: only that something is there
    bool recoverable = false;
    int crewCount = 0;
    double missionTime = 0.0, launchTime = 0.0;
    double nextManeuverUT = -1.0;   // -1: none ahead
    NextEvent next;
    double distance = -1.0;         // metres from the home world's centre; -1: unknown
    std::string name, typeText, placeText, bodyName;
};

// Where the vessel is, in world axes: from its orbit in doubles while on one (the transform is float), else its transform
Vector3d Position(const Vessel& v);
// The filter bit of a vessel type (the KSPCORE_FILTER_* values)
int FilterBit(int vesselType);
// Every vessel of the list that passes the options, in order. `home` is the home world.
std::vector<Row> BuildRows(const std::vector<Vessel*>& vessels, const Options& options, double ut, const CelestialBody& home);
Row MakeRow(Vessel& v, double ut, const CelestialBody& home);
// The earliest node of the flight plan (FLIGHTPLAN / MANEUVER) not before `ut`: its UT and |dV|; -1 when there is none
std::pair<double, double> NextManeuver(const Vessel& v, double ut);
NextEvent FindNextEvent(const Vessel& v, double ut);
std::string PlaceText(const Vessel& v, bool unknown);
std::string BodyDisplayName(const CelestialBody& b);

// ---- panels ----------------------------------------------------------------------------------------------------------------------

struct ResourceTotal {
    std::string name, title;
    double amount = 0.0, maxAmount = 0.0;
};
struct CrewMember {
    std::string name, trait;
};

struct VesselPanel {
    Row row;
    bool hasOrbit = false;          // false: unknown object, or no orbit
    double apoapsisAltitude = 0.0, periapsisAltitude = 0.0, inclination = 0.0, eccentricity = 0.0, semiMajorAxis = 0.0;
    double period = 0.0;            // seconds; infinite for an open orbit
    double timeToApoapsis = 0.0, timeToPeriapsis = 0.0;
    double latitude = 0.0, longitude = 0.0, altitude = 0.0;
    double mass = 0.0;              // tonnes (Vessel.GetTotalMass); 0 for an unknown object
    int partCount = 0;
    double maneuverDeltaV = 0.0;    // of row.nextManeuverUT
    int objectSizeClass = -1;       // UntrackedObjectClass 0..; -1: not an unowned object
    std::vector<CrewMember> crew;
    std::vector<ResourceTotal> resources;
};
VesselPanel BuildVesselPanel(Vessel& v, double ut, const CelestialBody& home);

struct BodyPanel {
    int bodyId = -1, parentId = -1;
    std::string name, description;
    double radius = 0.0, mass = 0.0, surfaceGravity = 0.0;  // m, kg, m/s^2
    bool rotates = false, tidallyLocked = false;
    double rotationPeriod = 0.0, solarDayLength = 0.0;
    bool atmosphere = false, oxygen = false;
    double atmosphereDepth = 0.0;
    double sphereOfInfluence = 0.0;  // infinite for the root body
    bool hasOrbit = false;
    double semiMajorAxis = 0.0, orbitPeriod = 0.0, inclination = 0.0, eccentricity = 0.0, apoapsisAltitude = 0.0, periapsisAltitude = 0.0;
    int vesselCount = 0;             // tracked vessels around or on it
    std::vector<int> moons;          // body ids
};
BodyPanel BuildBodyPanel(const CelestialBody& b, const std::vector<Vessel*>& vessels);

// ---- what can be done ------------------------------------------------------------------------------------------------------------

// The game's parameters and facility state the rules read
struct Permissions {
    bool canFly = true;              // GameParameters.TrackingStation.CanFlyVessel
    bool canEnd = true;              // GameParameters.TrackingStation.CanAbortVessel
    bool canTrackObjects = true;     // GameVariables.UnlockedSpaceObjectDiscovery
};

enum class Action : int { Fly = 0, Rename = 1, ChangeType = 2, Recover = 3, End = 4, Track = 5, StopTracking = 6, Count = 7 };

// "" when the action is allowed, else the text key of the reason
std::string Refusal(Vessel& v, Action a, const Permissions& p);
// The types (bit per VesselType) the vessel may be given
unsigned AllowedTypes(const Vessel& v);
bool Unknown(const Vessel& v);  // no StateVectors knowledge
bool Owned(const Vessel& v);

}  // namespace ksp::ui::ts
