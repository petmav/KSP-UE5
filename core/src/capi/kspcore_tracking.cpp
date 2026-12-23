// C ABI v2, "tracking" domain (include/kspcore/kspcore_tracking.h, WP-44c): copies the tracking station's state into the C structs.
#include <deque>
#include <string>
#include <vector>

#include "capi_internal.hpp"
#include "../host/tracking_station_host.hpp"
#include "kspcore/kspcore_tracking.h"

namespace {

using kspcore_capi::Guard;
using ksp::host::TrackingState;
namespace ts = ksp::ui::ts;

static_assert(KSPCORE_TRACKING_ACTION_COUNT == static_cast<int>(ts::Action::Count), "the action list of the header");

struct Cache {
    const kspcore_sim* owner = nullptr;
    uint64_t revision = ~0ull;
    std::deque<std::string> text;
    std::vector<kspcore_tracking_row> rows;
    std::vector<kspcore_tracking_resource> resources;
    std::vector<kspcore_tracking_crew> crew;
    kspcore_tracking_view view{};
    kspcore_tracking_vessel vessel{};

    const char* Keep(const std::string& s) {
        text.push_back(s);
        return text.back().c_str();
    }
};

kspcore_tracking_row Row(Cache& c, const ts::Row& r, const TrackingState& s) {
    kspcore_tracking_row o{};
    o.struct_size = sizeof o;
    o.vessel_id = r.vesselId;
    o.flags = (r.vesselId == s.selected ? KSPCORE_TRACKING_ROW_SELECTED : 0u) |
              (r.vesselId == s.focusVessel ? KSPCORE_TRACKING_ROW_FOCUSED : 0u) | (r.unknown ? KSPCORE_TRACKING_ROW_UNKNOWN : 0u) |
              (r.recoverable ? KSPCORE_TRACKING_ROW_RECOVERABLE : 0u);
    o.type = r.type;
    o.body_id = r.bodyId;
    o.situation = r.situation;
    o.crew_count = r.crewCount;
    o.next_event = static_cast<int32_t>(r.next.kind);
    o.mission_time = r.missionTime;
    o.launch_time = r.launchTime;
    o.next_maneuver_ut = r.nextManeuverUT;
    o.next_event_ut = r.next.ut;
    o.distance = r.distance;
    o.name = c.Keep(r.name);
    o.type_text = c.Keep(r.typeText);
    o.place_text = c.Keep(r.placeText);
    o.body_name = c.Keep(r.bodyName);
    return o;
}

void Fill(Cache& c, const TrackingState* s) {
    c.text.clear();
    c.rows.clear();
    c.resources.clear();
    c.crew.clear();
    c.view = kspcore_tracking_view{};
    c.vessel = kspcore_tracking_vessel{};
    kspcore_tracking_view& v = c.view;
    kspcore_tracking_vessel& p = c.vessel;
    v.struct_size = sizeof v;
    p.struct_size = sizeof p;
    p.row.struct_size = sizeof p.row;
    v.filter_body = v.focus_body = -1;
    v.search = v.confirm_text = v.message = "";
    p.row.name = p.row.type_text = p.row.place_text = p.row.body_name = "";
    for (const char*& r : p.refusal) r = "";
    if (s == nullptr) return;
    v.valid = 1;
    v.ut = s->ut;
    for (const ts::Row& r : s->rows) c.rows.push_back(Row(c, r, *s));
    v.row_count = static_cast<uint32_t>(c.rows.size());
    v.total_count = static_cast<uint32_t>(s->totalCount);
    v.rows = c.rows.empty() ? nullptr : c.rows.data();
    v.filter_types = s->options.typeMask;
    v.filter_body = s->options.bodyId;
    v.sort_key = static_cast<int32_t>(s->options.sort);
    v.sort_descending = s->options.descending ? 1 : 0;
    v.search = c.Keep(s->options.search);
    v.selected_vessel = s->selected;
    v.focus_vessel = s->focusVessel;
    v.focus_body = s->focusBody;
    v.confirm_vessel = s->confirmEnd;
    v.confirm_text = c.Keep(s->confirmText);
    v.last_command = s->lastCommand;
    v.last_ok = s->lastOk ? 1 : 0;
    v.message = c.Keep(s->message);
    v.message_serial = s->messageSerial;
    if (!s->hasSelected) return;
    const ts::VesselPanel& d = s->panel;
    p.valid = 1;
    p.row = Row(c, d.row, *s);
    p.has_orbit = d.hasOrbit ? 1 : 0;
    p.part_count = d.partCount;
    p.apoapsis_altitude = d.apoapsisAltitude;
    p.periapsis_altitude = d.periapsisAltitude;
    p.inclination = d.inclination;
    p.eccentricity = d.eccentricity;
    p.semi_major_axis = d.semiMajorAxis;
    p.period = d.period;
    p.time_to_apoapsis = d.timeToApoapsis;
    p.time_to_periapsis = d.timeToPeriapsis;
    p.latitude = d.latitude;
    p.longitude = d.longitude;
    p.altitude = d.altitude;
    p.mass = d.mass;
    p.maneuver_delta_v = d.maneuverDeltaV;
    p.object_size_class = d.objectSizeClass;
    for (const ts::CrewMember& m : d.crew) c.crew.push_back({c.Keep(m.name), c.Keep(m.trait)});
    for (const ts::ResourceTotal& r : d.resources) c.resources.push_back({c.Keep(r.name), c.Keep(r.title), r.amount, r.maxAmount});
    p.crew_count = static_cast<uint32_t>(c.crew.size());
    p.resource_count = static_cast<uint32_t>(c.resources.size());
    p.crew = c.crew.empty() ? nullptr : c.crew.data();
    p.resources = c.resources.empty() ? nullptr : c.resources.data();
    p.allowed_types = s->allowedTypes;
    for (int a = 0; a < KSPCORE_TRACKING_ACTION_COUNT; ++a) p.refusal[a] = c.Keep(s->refusals[a]);
}

const Cache* Read(const kspcore_sim* sim, const char* where) {
    if (sim == nullptr) {
        kspcore_capi::SetError(where, "no sim");
        return nullptr;
    }
    thread_local Cache cache;
    ksp::host::TrackingStationHost* station = sim->host ? sim->host->Tracking() : nullptr;
    const TrackingState* s = station != nullptr ? &station->State() : nullptr;
    const uint64_t revision = s != nullptr ? s->revision : 0;
    if (cache.owner != sim || cache.revision != revision) {
        Fill(cache, s);
        cache.owner = sim;
        cache.revision = revision;
    }
    return &cache;
}

}  // namespace

extern "C" {

const kspcore_tracking_view* kspcore_tracking_get(const kspcore_sim* sim) {
    return Guard("kspcore_tracking_get", static_cast<const kspcore_tracking_view*>(nullptr), [&]() -> const kspcore_tracking_view* {
        const Cache* c = Read(sim, "kspcore_tracking_get");
        return c != nullptr ? &c->view : nullptr;
    });
}

const kspcore_tracking_vessel* kspcore_tracking_selected(const kspcore_sim* sim) {
    return Guard("kspcore_tracking_selected", static_cast<const kspcore_tracking_vessel*>(nullptr), [&]() -> const kspcore_tracking_vessel* {
        const Cache* c = Read(sim, "kspcore_tracking_selected");
        return c != nullptr ? &c->vessel : nullptr;
    });
}

int kspcore_tracking_body_info(const kspcore_sim* sim, int32_t body_id, kspcore_tracking_body* out) {
    return Guard("kspcore_tracking_body_info", 0, [&]() -> int {
        ksp::host::TrackingStationHost* station = sim != nullptr && sim->host ? sim->host->Tracking() : nullptr;
        if (station == nullptr || out == nullptr) return 0;
        const ts::BodyPanel p = station->Body(body_id);
        if (p.bodyId < 0) return 0;
        thread_local std::string name, description;
        thread_local std::vector<int32_t> moons;
        name = p.name;
        description = p.description;
        moons.assign(p.moons.begin(), p.moons.end());
        kspcore_tracking_body o{};
        o.struct_size = sizeof o;
        o.body_id = p.bodyId;
        o.parent_id = p.parentId;
        o.vessel_count = p.vesselCount;
        o.name = name.c_str();
        o.description = description.c_str();
        o.radius = p.radius;
        o.mass = p.mass;
        o.surface_gravity = p.surfaceGravity;
        o.rotates = p.rotates;
        o.tidally_locked = p.tidallyLocked;
        o.atmosphere = p.atmosphere;
        o.atmosphere_oxygen = p.oxygen;
        o.rotation_period = p.rotationPeriod;
        o.solar_day_length = p.solarDayLength;
        o.atmosphere_depth = p.atmosphereDepth;
        o.sphere_of_influence = p.sphereOfInfluence;
        o.has_orbit = p.hasOrbit;
        o.moon_count = static_cast<int32_t>(moons.size());
        o.semi_major_axis = p.semiMajorAxis;
        o.orbit_period = p.orbitPeriod;
        o.inclination = p.inclination;
        o.eccentricity = p.eccentricity;
        o.apoapsis_altitude = p.apoapsisAltitude;
        o.periapsis_altitude = p.periapsisAltitude;
        o.moons = moons.empty() ? nullptr : moons.data();
        *out = o;
        return 1;
    });
}

const char* kspcore_tracking_text(const char* key) { return key != nullptr ? ts::Text(key) : ""; }
int kspcore_tracking_set_text(const char* key, const char* value) {
    return Guard("kspcore_tracking_set_text", 0, [&]() -> int { return key != nullptr && value != nullptr && ts::SetText(key, value) ? 1 : 0; });
}
int kspcore_tracking_text_count(void) { return ts::TextCount(); }
const char* kspcore_tracking_text_key(int index) { return ts::TextKey(index); }

}  // extern "C"
