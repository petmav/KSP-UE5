// C ABI v2, "view" domain (include/kspcore/kspcore_view.h, WP-UE-04): copies ksp::ui::Hud() into the C structs, once per revision of
// the state, into storage that lives until the next one. Every entry point catches all C++ exceptions.
#include "../host/map_host.hpp"  // WP-UE-71
#include <cstring>
#include <string>
#include <vector>

#include "capi_internal.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/ui/map_view_filter.hpp"
#include "ksp/ui/hud_host.hpp"
#include "kspcore/kspcore_view.h"

namespace {

using kspcore_capi::Guard;
using kspcore_capi::SetError;

struct Cache {
    uint64_t revision = 0;
    const kspcore_snapshot_view* owner = nullptr;
    kspcore_navball_view navball{};
    kspcore_readouts_view readouts{};
    std::vector<kspcore_orbit_view> orbits;
    std::vector<ksp::ui::OrbitLine> orbitData;
    std::vector<kspcore_screen_message> messages;
    std::vector<std::string> messageText;
    kspcore_staging_view staging{};
    std::vector<kspcore_staging_stage> stages;
    std::vector<kspcore_staging_icon> icons;
    ksp::ui::StagingState stagingData;
    std::vector<ksp::KSP::UI::Screens::ResourceItem> resourceData;
    std::vector<kspcore_resource_row> resources;
    kspcore_flight_view flight{};
    std::vector<ksp::ui::PatchView> patchData;
    std::vector<std::vector<double>> patchPoints;
    std::vector<kspcore_patch_view> patches;
    std::vector<kspcore_maneuver_view> maneuvers;
    kspcore_burn_view burn{};
    std::vector<kspcore_burn_stage_marker> burnMarkers;
    std::vector<std::string> burnLabels;
    kspcore_target_view target{};
    std::vector<kspcore_target_marker> targetMarkers;
};

// UTF-8, NUL terminated, cut at a character boundary
template <size_t N>
void Copy(char (&out)[N], const std::string& s) {
    size_t n = s.size() < N - 1 ? s.size() : N - 1;
    if (n < s.size())
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    std::memcpy(out, s.data(), n);
    out[n] = '\0';
}

void Copy3(float* out, const ksp::Vector3f& v) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}
void Copy3(double* out, const ksp::Vector3d& v) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}
void Copy4(float* out, const ksp::Quaternionf& q) {
    out[0] = q.x;
    out[1] = q.y;
    out[2] = q.z;
    out[3] = q.w;
}

void FillStaging(Cache& c, const ksp::ui::StagingState& state) {
    c.stagingData = state;
    for (const ksp::ui::StagingStageState& s : c.stagingData.stages) {
        kspcore_staging_stage o{};
        o.struct_size = sizeof o;
        o.inverse_stage = s.inverseStage;
        o.first_icon = static_cast<uint32_t>(c.icons.size());
        o.icon_count = static_cast<uint32_t>(s.icons.size());
        o.has_delta_v = s.hasDeltaV ? 1 : 0;
        o.dv_vac = s.dvVac;
        o.dv_asl = s.dvAsl;
        o.dv_actual = s.dvActual;
        o.twr_vac = s.twrVac;
        o.twr_asl = s.twrAsl;
        o.twr_actual = s.twrActual;
        o.start_mass = s.startMass;
        o.end_mass = s.endMass;
        o.burn_time = s.burnTime;
        c.stages.push_back(o);
        for (const ksp::ui::StagingIconState& i : s.icons) {
            kspcore_staging_icon k{};
            k.struct_size = sizeof k;
            k.part_id = i.partId;
            k.icon = i.icon.c_str();
            k.inverse_stage = i.inverseStage;
            k.group_lead_id = i.groupLeadId;
            k.grouped_count = i.groupedCount;
            k.grouped = i.grouped ? 1 : 0;
            k.expanded = i.expanded ? 1 : 0;
            k.active = i.active ? 1 : 0;
            c.icons.push_back(k);
        }
    }
    c.staging.valid = c.stagingData.valid ? 1 : 0;
    c.staging.current_stage = c.stagingData.currentStage;
    c.staging.stage_count = static_cast<uint32_t>(c.stages.size());
    c.staging.stages = c.stages.empty() ? nullptr : c.stages.data();
    c.staging.icon_count = static_cast<uint32_t>(c.icons.size());
    c.staging.icons = c.icons.empty() ? nullptr : c.icons.data();
    c.staging.delta_v_ready = c.stagingData.deltaVReady ? 1 : 0;
    c.staging.total_dv_vac = c.stagingData.totalDvVac;
    c.staging.total_dv_asl = c.stagingData.totalDvAsl;
    c.staging.total_dv_actual = c.stagingData.totalDvActual;
    c.staging.total_burn_time = c.stagingData.totalBurnTime;
}

void Fill(Cache& c, const ksp::ui::HudState& h, bool owned) {
    c.navball = kspcore_navball_view{};
    c.navball.struct_size = sizeof c.navball;
    c.readouts = kspcore_readouts_view{};
    c.readouts.struct_size = sizeof c.readouts;
    c.orbits.clear();
    c.orbitData.clear();
    c.messages.clear();
    c.messageText.clear();
    c.staging = kspcore_staging_view{};
    c.staging.struct_size = sizeof c.staging;
    c.stages.clear();
    c.icons.clear();
    c.stagingData = ksp::ui::StagingState{};
    c.resourceData.clear();
    c.resources.clear();
    c.flight = kspcore_flight_view{};
    c.flight.struct_size = sizeof c.flight;
    c.patchData.clear();
    c.patchPoints.clear();
    c.patches.clear();
    c.maneuvers.clear();
    c.burn = kspcore_burn_view{};
    c.burn.struct_size = sizeof c.burn;
    c.burnMarkers.clear();
    c.burnLabels.clear();
    c.target = kspcore_target_view{};
    c.target.struct_size = sizeof c.target;
    c.target.target_body_id = -1;
    c.targetMarkers.clear();
    if (!owned) return;

    c.messageText.reserve(h.messages.activeMessages.size());
    for (const ksp::ui::ScreenMessage& m : h.messages.activeMessages) {
        c.messageText.push_back(m.message);
        kspcore_screen_message o{};
        o.struct_size = sizeof o;
        o.style = m.style;
        o.duration = m.duration;
        o.start_time = m.startTime;
        o.text = c.messageText.back().c_str();
        c.messages.push_back(o);
    }
    // WP-44c: the orbit lines are filled before the flight test, the tracking station has them too (empty in every other scene)
    c.orbitData = h.orbits;
    for (const ksp::ui::OrbitLine& l : c.orbitData) {
        kspcore_orbit_view o{};
        o.struct_size = sizeof o;
        o.vessel_id = l.vesselId;
        o.body_id = l.bodyId;
        o.vessel_type = l.vesselType;
        o.reference_body_id = l.referenceBodyId;
        o.point_count = static_cast<uint32_t>(l.sampleE.size());
        o.points = l.points.data();
        o.sample_e = l.sampleE.data();
        o.draw_end = l.drawEnd;
        Copy3(o.ap, l.ap);
        Copy3(o.pe, l.pe);
        Copy3(o.an, l.an);
        Copy3(o.dn, l.dn);
        o.ap_visible = l.apVisible ? 1 : 0;
        o.pe_visible = l.peVisible ? 1 : 0;
        Copy(o.ap_caption, l.apCaption);
        Copy(o.pe_caption, l.peCaption);
        Copy(o.an_caption, l.anCaption);
        Copy(o.dn_caption, l.dnCaption);
        Copy(o.caption_line1, l.captionLine1);
        Copy(o.caption_line2, l.captionLine2);
        o.line_opacity = l.lineOpacity;
        o.opacity_known = l.opacityKnown ? 1 : 0;
        o.line_active = l.lineActive ? 1 : 0;
        o.icon_visible = l.iconVisible ? 1 : 0;
        c.orbits.push_back(o);
    }

    if (!h.valid) {
        FillStaging(c, h.staging);  // the editor's staging stack (WP-41a)
        return;
    }

    const ksp::ui::FlightHudView& f = h.flight;
    kspcore_navball_view& n = c.navball;
    n.valid = 1;
    Copy4(n.rotation, f.navBall.navBallRotation);
    Copy4(n.attitude, f.navBall.attitudeGymbal);
    const ksp::KSP::UI::Screens::Flight::NavBallMarker* markers[KSPCORE_MARKER_COUNT] = {
        &f.navBall.progradeVector, &f.navBall.retrogradeVector, &f.navBall.normalVector,     &f.navBall.antiNormalVector,
        &f.navBall.radialInVector, &f.navBall.radialOutVector,  &f.navBall.progradeWaypoint, &f.navBall.retrogradeWaypoint};
    for (int i = 0; i < KSPCORE_MARKER_COUNT; ++i) {
        n.markers[i].active = markers[i]->active ? 1 : 0;
        Copy3(n.markers[i].local_position, markers[i]->localPosition);
        n.markers[i].opacity = markers[i]->opacity;
    }
    Copy(n.heading, f.navBall.headingText);
    n.maneuver_active = f.burnVector.gaugeActive ? 1 : 0;
    n.maneuver_vector_active = f.burnVector.vectorProgr.active ? 1 : 0;
    n.maneuver_arrow_active = f.burnVector.indicationArrowActive ? 1 : 0;
    Copy3(n.maneuver_vector, f.burnVector.vectorProgr.localPosition);
    Copy3(n.maneuver_arrow_position, f.burnVector.indicationArrowLocalPosition);
    Copy4(n.maneuver_arrow_rotation, f.burnVector.indicationArrowLocalRotation);
    n.maneuver_dv_remaining = f.burnVector.dVremaining;
    Copy(n.maneuver_readout, f.burnVector.readoutText);

    kspcore_readouts_view& r = c.readouts;
    r.valid = 1;
    r.speed_mode = static_cast<uint32_t>(f.lastSpeedMode);
    r.speed_alignment = static_cast<uint32_t>(f.speedDisplay.titleAlignment);
    Copy(r.speed_title, f.speedDisplay.textTitle);
    Copy(r.speed_text, f.speedDisplay.textSpeed);
    r.altimeter_mode = static_cast<uint32_t>(f.altitudeTumbler.aglMode);
    r.altitude_valid = f.altitudeValue ? 1 : 0;
    r.altitude_value = f.altitudeValue.value_or(0.0);
    const auto& digits = f.altitudeDigits.tumblers;
    r.drum_count = static_cast<uint32_t>(digits.size() < KSPCORE_MAX_DRUMS ? digits.size() : KSPCORE_MAX_DRUMS);
    for (uint32_t i = 0; i < r.drum_count; ++i) {
        r.drums[i].tgt_rot = digits[i].tgtRot;
        r.drums[i].curr_rot = digits[i].currRot;
        r.drums[i].n = digits[i].N;
        Copy4(r.drums[i].local_rotation, digits[i].localRotation);
    }
    if (f.altitudeDigits.unitTumbler) {
        const auto& u = *f.altitudeDigits.unitTumbler;
        r.has_unit_drum = 1;
        r.unit_drum.tgt_rot = u.tgtRot;
        r.unit_drum.curr_rot = u.currRot;
        r.unit_drum.n = u.N;
        r.unit_drum.local_rotation[3] = 1.0f;  // the unit drum moves its labels, not its transform
        r.unit_label_index = u.labelIndex;
        r.unit_label_offset = u.labelOffset;
    }
    r.negative = f.altitudeDigits.negative ? 1 : 0;
    r.vertical_speed = f.verticalSpeed.gaugeValue;
    r.sink_rate_led = f.verticalSpeed.sinkRateLEDOn ? 1 : 0;

    FillStaging(c, h.staging);

    c.flight.valid = 1;
    c.flight.throttle = h.status.throttle;
    c.flight.g_force = h.status.gForce;
    c.flight.sas_enabled = h.status.sas ? 1 : 0;
    c.flight.rcs_enabled = h.status.rcs ? 1 : 0;
    c.flight.sas_ui_visible = h.status.sasUiVisible ? 1 : 0;
    c.flight.sas_mode = h.status.sasMode;
    c.flight.sas_shown = h.status.sasShown;
    c.flight.sas_usable = h.status.sasUsable;
    c.flight.sas_lit = h.status.sasLit;
    c.flight.ctrl_pitch = h.status.pitch, c.flight.ctrl_yaw = h.status.yaw, c.flight.ctrl_roll = h.status.roll;
    c.flight.ctrl_x = h.status.x, c.flight.ctrl_y = h.status.y, c.flight.ctrl_z = h.status.z;
    c.flight.precision_mode = h.status.precisionMode ? 1 : 0;
    c.flight.atmosphere = h.status.atmosphere;

    c.patchData = h.patches;
    c.patchPoints.reserve(c.patchData.size());
    for (const ksp::ui::PatchView& p : c.patchData) {
        std::vector<double>& points = c.patchPoints.emplace_back();
        for (const ksp::Vector3d& q : p.points) points.insert(points.end(), {q.x, q.y, q.z});
        kspcore_patch_view o{};
        o.struct_size = sizeof o;
        o.index = p.index;
        o.flight_plan = p.flightPlan ? 1 : 0;
        o.visible = p.visible ? 1 : 0;
        o.color_index = p.colorIndex;
        o.reference_body_id = p.referenceBodyId;
        o.next_body_id = p.nextBodyId;
        o.start_transition = p.startTransition;
        o.end_transition = p.endTransition;
        o.relativity = static_cast<int32_t>(p.relativity);
        o.start_ut = p.startUT;
        o.end_ut = p.endUT;
        o.point_count = static_cast<uint32_t>(p.points.size());
        o.points = points.data();
        Copy3(o.ap, p.ap);
        Copy3(o.pe, p.pe);
        Copy3(o.start, p.start);
        Copy3(o.end, p.end);
        Copy3(o.ref_body, p.refBody);
        o.nodes_visible = (p.nodes.ap ? KSPCORE_PATCH_NODE_AP : 0) | (p.nodes.pe ? KSPCORE_PATCH_NODE_PE : 0) |
                          (p.nodes.end ? KSPCORE_PATCH_NODE_END : 0) | (p.nodes.refBody ? KSPCORE_PATCH_NODE_REF_BODY : 0);
        Copy(o.ap_caption, p.apCaption);
        Copy(o.pe_caption, p.peCaption);
        Copy(o.end_caption, p.endCaption);
        Copy(o.ref_body_caption, p.refBodyCaption);
        c.patches.push_back(o);
    }
    for (const ksp::ui::ManeuverView& m : h.maneuvers) {
        kspcore_maneuver_view o{};
        o.struct_size = sizeof o;
        o.ut = m.ut;
        Copy3(o.delta_v, m.deltaV);
        o.burn_dv = m.burnDv;
        o.time_to = m.timeTo;
        c.maneuvers.push_back(o);
    }

    c.resourceData = h.resources.resourceItems;
    for (const ksp::KSP::UI::Screens::ResourceItem& i : c.resourceData) {
        kspcore_resource_row o{};
        o.struct_size = sizeof o;
        o.resource_id = i.resourceID;
        o.stage_mode = h.resources.showStage ? 1 : 0;
        o.amount = i.vesselResourceCurrent;
        o.max_amount = i.vesselResourceTotal;
        o.bar = i.barValue;
        o.rate = i.deltaSmoothed;
        o.name = i.nameText.c_str();
        o.amount_text = i.amountText.c_str();
        o.max_text = i.maxText.c_str();
        o.rate_text = i.deltaText.c_str();
        c.resources.push_back(o);
    }

    const ksp::ui::BurnReadouts& b = h.burn;
    kspcore_burn_view& bv = c.burn;
    bv.valid = 1;
    bv.burn_before_percent = b.burnBeforePercent;
    Copy(bv.percent_text, b.percentText);
    if (b.shown) {
        bv.shown = 1;
        bv.gauge_value = b.gaugeValue;
        bv.gauge_max = b.gaugeMax;
        bv.red_gauge_active = b.redGaugeActive ? 1 : 0;
        bv.red_gauge_value = b.redGaugeValue;
        bv.red_gauge_max = b.redGaugeMax;
        bv.dv_remaining = f.burnVector.dVremaining;
        bv.estimated_burn_time = b.estimatedBurnTime;
        bv.start_burn_time = b.startBurnTime;
        bv.start_burn_in = b.startBurnIn;
        bv.accuracy = b.accuracy;
        bv.enough_dv = b.enoughDeltaV ? 1 : 0;
        bv.start_burn_shown = b.sbtShown ? 1 : 0;
        bv.burn_before_shown = b.burnBeforeShown ? 1 : 0;
        bv.percent_buttons_enabled = b.percentButtonsInteractable ? 1 : 0;
        bv.accept_shown = b.acceptShown ? 1 : 0;
        bv.dismiss_shown = b.dismissShown ? 1 : 0;
        bv.dismiss_enabled = b.dismissInteractable ? 1 : 0;
        bv.warp_to_enabled = b.warpToInteractable ? 1 : 0;
        Copy(bv.burn_time_text, b.ebtText);
        Copy(bv.node_time_text, b.tdnText);
        Copy(bv.start_burn_text, b.sbtText);
        c.burnLabels.reserve(b.markers.size());
        for (const ksp::ui::BurnStageMarker& m : b.markers) {
            kspcore_burn_stage_marker o{};
            o.struct_size = sizeof o;
            o.stage = m.stage;
            o.stage_dv = m.stageDV;
            o.value = m.value;
            o.max_value = m.maxValue;
            o.offset_marker = m.offsetMarker ? 1 : 0;
            c.burnLabels.push_back(m.label);
            o.label = c.burnLabels.back().c_str();
            c.burnMarkers.push_back(o);
        }
        bv.marker_count = static_cast<uint32_t>(c.burnMarkers.size());
        bv.markers = c.burnMarkers.empty() ? nullptr : c.burnMarkers.data();
    }

    kspcore_target_view& t = c.target;
    t.valid = 1;
    t.target_vessel_id = h.targetVesselId;
    t.target_body_id = h.targetBodyId;
    t.map_filter = h.mapFilter;
    const kspcore_snapshot_view* snapshot = h.owner;
    ksp::Vector3d centre;
    for (const ksp::CelestialBody* body : ksp::FlightGlobals::Bodies())
        if (body->flightGlobalsIndex == snapshot->frame.dominant_body_id) centre = body->position;
    for (const ksp::ui::TargetMarker& m : h.targetMarkers) {
        kspcore_target_marker o{};
        o.struct_size = sizeof o;
        o.kind = static_cast<int32_t>(m.kind);
        Copy3(o.pos, m.pos - centre);
        if (m.line) Copy3(o.pos2, m.pos2 - centre);
        o.line = m.line ? 1 : 0;
        o.separation = m.separation;
        o.rel_speed = m.relSpeed;
        o.ut = m.ut;
        o.relative_inclination = m.relativeInclination;
        Copy(o.header, m.header);
        Copy(o.line1, m.line1);
        Copy(o.line2, m.line2);
        Copy(o.line3, m.line3);
        c.targetMarkers.push_back(o);
    }
    t.marker_count = static_cast<uint32_t>(c.targetMarkers.size());
    t.markers = c.targetMarkers.empty() ? nullptr : c.targetMarkers.data();
}

// the cache of the calling thread, refreshed when the HUD state moved on; nullptr without a sim or a game
const Cache* Read(const kspcore_sim* sim, const char* where) {
    if (sim == nullptr || !sim->host) {
        SetError(where, sim == nullptr ? "sim is NULL" : "no game (kspcore_game_new / kspcore_game_load first)");
        return nullptr;
    }
    static thread_local Cache cache;
    const kspcore_snapshot_view* owner = &sim->host->Snapshot();
    const ksp::ui::HudState& h = ksp::ui::Hud();
    if (cache.owner != owner || cache.revision != h.revision) {
        Fill(cache, h, h.owner == owner);
        cache.owner = owner;
        cache.revision = h.revision;
    }
    return &cache;
}

}  // namespace

extern "C" {

const kspcore_navball_view* kspcore_view_navball(const kspcore_sim* sim) {
    return Guard("kspcore_view_navball", static_cast<const kspcore_navball_view*>(nullptr), [&]() -> const kspcore_navball_view* {
        const Cache* c = Read(sim, "kspcore_view_navball");
        return c != nullptr ? &c->navball : nullptr;
    });
}

const kspcore_burn_view* kspcore_view_burn(const kspcore_sim* sim) {
    return Guard("kspcore_view_burn", static_cast<const kspcore_burn_view*>(nullptr), [&]() -> const kspcore_burn_view* {
        const Cache* c = Read(sim, "kspcore_view_burn");
        return c != nullptr ? &c->burn : nullptr;
    });
}

const kspcore_target_view* kspcore_view_target(const kspcore_sim* sim) {
    return Guard("kspcore_view_target", static_cast<const kspcore_target_view*>(nullptr), [&]() -> const kspcore_target_view* {
        const Cache* c = Read(sim, "kspcore_view_target");
        return c != nullptr ? &c->target : nullptr;
    });
}

int32_t kspcore_view_map_filter_count(const kspcore_sim* sim, int32_t filter_bit) {
    return Guard("kspcore_view_map_filter_count", 0, [&]() -> int32_t {
        if (Read(sim, "kspcore_view_map_filter_count") == nullptr) return 0;
        if (filter_bit == 0x2000) return sim->host->Map() != nullptr ? sim->host->Map()->SiteCount() : 0;  // WP-UE-71: the site nodes
        const bool serenity = ksp::SaveEnvironment::Current().IsExpansionInstalled("Serenity");
        return ksp::ui::CountForFilter(filter_bit, serenity);
    });
}

void kspcore_view_set_body_orbit_ratios(int32_t body_id, float lower, float upper) {
    Guard("kspcore_view_set_body_orbit_ratios", 0, [&]() -> int {
        ksp::ui::SetBodyOrbitRatios(body_id, lower, upper);
        return 0;
    });
}

const kspcore_readouts_view* kspcore_view_readouts(const kspcore_sim* sim) {
    return Guard("kspcore_view_readouts", static_cast<const kspcore_readouts_view*>(nullptr), [&]() -> const kspcore_readouts_view* {
        const Cache* c = Read(sim, "kspcore_view_readouts");
        return c != nullptr ? &c->readouts : nullptr;
    });
}

uint32_t kspcore_view_orbits(const kspcore_sim* sim, const kspcore_orbit_view** out) {
    return Guard("kspcore_view_orbits", 0u, [&]() -> uint32_t {
        if (out != nullptr) *out = nullptr;
        const Cache* c = Read(sim, "kspcore_view_orbits");
        if (c == nullptr || c->orbits.empty()) return 0u;
        if (out != nullptr) *out = c->orbits.data();
        return static_cast<uint32_t>(c->orbits.size());
    });
}

uint32_t kspcore_view_screen_messages(const kspcore_sim* sim, const kspcore_screen_message** out) {
    return Guard("kspcore_view_screen_messages", 0u, [&]() -> uint32_t {
        if (out != nullptr) *out = nullptr;
        const Cache* c = Read(sim, "kspcore_view_screen_messages");
        if (c == nullptr || c->messages.empty()) return 0u;
        if (out != nullptr) *out = c->messages.data();
        return static_cast<uint32_t>(c->messages.size());
    });
}

const kspcore_staging_view* kspcore_view_staging(const kspcore_sim* sim) {
    return Guard("kspcore_view_staging", static_cast<const kspcore_staging_view*>(nullptr), [&]() -> const kspcore_staging_view* {
        const Cache* c = Read(sim, "kspcore_view_staging");
        return c != nullptr ? &c->staging : nullptr;
    });
}

uint32_t kspcore_view_resources(const kspcore_sim* sim, const kspcore_resource_row** out) {
    return Guard("kspcore_view_resources", 0u, [&]() -> uint32_t {
        if (out != nullptr) *out = nullptr;
        const Cache* c = Read(sim, "kspcore_view_resources");
        if (c == nullptr || c->resources.empty()) return 0u;
        if (out != nullptr) *out = c->resources.data();
        return static_cast<uint32_t>(c->resources.size());
    });
}

const kspcore_flight_view* kspcore_view_flight(const kspcore_sim* sim) {
    return Guard("kspcore_view_flight", static_cast<const kspcore_flight_view*>(nullptr), [&]() -> const kspcore_flight_view* {
        const Cache* c = Read(sim, "kspcore_view_flight");
        return c != nullptr ? &c->flight : nullptr;
    });
}

uint32_t kspcore_view_patches(const kspcore_sim* sim, const kspcore_patch_view** out) {
    return Guard("kspcore_view_patches", 0u, [&]() -> uint32_t {
        if (out != nullptr) *out = nullptr;
        const Cache* c = Read(sim, "kspcore_view_patches");
        if (c == nullptr || c->patches.empty()) return 0u;
        if (out != nullptr) *out = c->patches.data();
        return static_cast<uint32_t>(c->patches.size());
    });
}

uint32_t kspcore_view_maneuvers(const kspcore_sim* sim, const kspcore_maneuver_view** out) {
    return Guard("kspcore_view_maneuvers", 0u, [&]() -> uint32_t {
        if (out != nullptr) *out = nullptr;
        const Cache* c = Read(sim, "kspcore_view_maneuvers");
        if (c == nullptr || c->maneuvers.empty()) return 0u;
        if (out != nullptr) *out = c->maneuvers.data();
        return static_cast<uint32_t>(c->maneuvers.size());
    });
}

}  // extern "C"
