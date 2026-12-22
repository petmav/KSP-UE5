// WP-UE-04: see hud_probe.h. Reads FlightHudView field by field, independently of src/capi/kspcore_view.cpp's copy.
#include "hud_probe.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_list.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/ui/hud_host.hpp"
#include "ksp/vessel/vessel.hpp"

namespace {

struct Probe {
    int bad = 0;
    unsigned long long n = 0;
    template <class A, class B>
    void Bits(const A& a, const B& b, const char* what) {
        static_assert(sizeof(A) == sizeof(B), "same width");
        ++n;
        if (std::memcmp(&a, &b, sizeof(A)) != 0 && ++bad <= 10) std::printf("view mismatch: %s\n", what);
    }
    void Flag(uint8_t a, bool b, const char* what) { Bits(a, static_cast<uint8_t>(b ? 1 : 0), what); }
    void Text(const char* a, const std::string& b, const char* what) {
        ++n;
        if (b != a && ++bad <= 10) std::printf("view mismatch: %s: '%s' != '%s'\n", what, a, b.c_str());
    }
    void Vec(const float* a, const ksp::Vector3f& b, const char* what) {
        Bits(a[0], b.x, what);
        Bits(a[1], b.y, what);
        Bits(a[2], b.z, what);
    }
    void Vec(const double* a, const ksp::Vector3d& b, const char* what) {
        Bits(a[0], b.x, what);
        Bits(a[1], b.y, what);
        Bits(a[2], b.z, what);
    }
    void Quat(const float* a, const ksp::Quaternionf& b, const char* what) {
        Bits(a[0], b.x, what);
        Bits(a[1], b.y, what);
        Bits(a[2], b.z, what);
        Bits(a[3], b.w, what);
    }
};

}  // namespace

extern "C" int hud_probe_check(const kspcore_sim* sim, unsigned long long* compared) {
    Probe p;
    const kspcore_navball_view* nv = kspcore_view_navball(sim);
    const kspcore_readouts_view* rv = kspcore_view_readouts(sim);
    const kspcore_orbit_view* ov = nullptr;
    const uint32_t orbits = kspcore_view_orbits(sim, &ov);
    const kspcore_screen_message* mv = nullptr;
    const uint32_t messages = kspcore_view_screen_messages(sim, &mv);
    const ksp::ui::HudState& h = ksp::ui::Hud();
    if (nv == nullptr || rv == nullptr) return 1;
    p.Bits(nv->struct_size, static_cast<uint32_t>(sizeof(kspcore_navball_view)), "navball struct_size");
    p.Flag(nv->valid, h.valid, "navball valid");
    p.Flag(rv->valid, h.valid, "readouts valid");

    p.Bits(messages, static_cast<uint32_t>(h.messages.activeMessages.size()), "message count");
    for (uint32_t i = 0; i < messages && i < h.messages.activeMessages.size(); ++i) {
        const ksp::ui::ScreenMessage& m = h.messages.activeMessages[i];
        p.Text(mv[i].text, m.message, "message text");
        p.Bits(mv[i].duration, m.duration, "message duration");
        p.Bits(mv[i].start_time, m.startTime, "message start");
        p.Bits(mv[i].style, static_cast<int32_t>(m.style), "message style");
    }
    if (!h.valid) {
        p.Bits(orbits, 0u, "orbits outside flight");
        *compared += p.n;
        return p.bad;
    }

    const ksp::ui::FlightHudView& f = h.flight;
    const auto& nb = f.navBall;
    p.Quat(nv->rotation, nb.navBallRotation, "rotation");
    p.Quat(nv->attitude, nb.attitudeGymbal, "attitude");
    const ksp::KSP::UI::Screens::Flight::NavBallMarker* markers[KSPCORE_MARKER_COUNT] = {
        &nb.progradeVector, &nb.retrogradeVector, &nb.normalVector,     &nb.antiNormalVector,
        &nb.radialInVector, &nb.radialOutVector,  &nb.progradeWaypoint, &nb.retrogradeWaypoint};
    for (int i = 0; i < KSPCORE_MARKER_COUNT; ++i) {
        p.Flag(nv->markers[i].active, markers[i]->active, "marker active");
        p.Vec(nv->markers[i].local_position, markers[i]->localPosition, "marker position");
        p.Bits(nv->markers[i].opacity, markers[i]->opacity, "marker opacity");
    }
    p.Text(nv->heading, nb.headingText, "heading");
    p.Flag(nv->maneuver_active, f.burnVector.gaugeActive, "maneuver active");
    p.Flag(nv->maneuver_vector_active, f.burnVector.vectorProgr.active, "maneuver vector active");
    p.Flag(nv->maneuver_arrow_active, f.burnVector.indicationArrowActive, "maneuver arrow active");
    p.Vec(nv->maneuver_vector, f.burnVector.vectorProgr.localPosition, "maneuver vector");
    p.Vec(nv->maneuver_arrow_position, f.burnVector.indicationArrowLocalPosition, "arrow position");
    p.Quat(nv->maneuver_arrow_rotation, f.burnVector.indicationArrowLocalRotation, "arrow rotation");
    p.Bits(nv->maneuver_dv_remaining, f.burnVector.dVremaining, "dv remaining");
    p.Text(nv->maneuver_readout, f.burnVector.readoutText, "maneuver readout");

    p.Bits(rv->speed_mode, static_cast<uint32_t>(f.lastSpeedMode), "speed mode");
    p.Bits(rv->speed_alignment, static_cast<uint32_t>(f.speedDisplay.titleAlignment), "speed alignment");
    p.Text(rv->speed_title, f.speedDisplay.textTitle, "speed title");
    p.Text(rv->speed_text, f.speedDisplay.textSpeed, "speed text");
    p.Bits(rv->altimeter_mode, static_cast<uint32_t>(f.altitudeTumbler.aglMode), "altimeter mode");
    p.Flag(rv->altitude_valid, f.altitudeValue.has_value(), "altitude valid");
    p.Bits(rv->altitude_value, f.altitudeValue.value_or(0.0), "altitude value");
    p.Bits(rv->drum_count, static_cast<uint32_t>(f.altitudeDigits.tumblers.size()), "drum count");
    for (uint32_t i = 0; i < rv->drum_count && i < f.altitudeDigits.tumblers.size(); ++i) {
        const auto& d = f.altitudeDigits.tumblers[i];
        p.Bits(rv->drums[i].tgt_rot, d.tgtRot, "drum tgt");
        p.Bits(rv->drums[i].curr_rot, d.currRot, "drum curr");
        p.Bits(rv->drums[i].n, d.N, "drum n");
        p.Quat(rv->drums[i].local_rotation, d.localRotation, "drum rotation");
    }
    p.Flag(rv->has_unit_drum, f.altitudeDigits.unitTumbler.has_value(), "unit drum");
    if (f.altitudeDigits.unitTumbler) {
        p.Bits(rv->unit_drum.curr_rot, f.altitudeDigits.unitTumbler->currRot, "unit drum curr");
        p.Bits(rv->unit_label_index, static_cast<int32_t>(f.altitudeDigits.unitTumbler->labelIndex), "unit label");
        p.Bits(rv->unit_label_offset, f.altitudeDigits.unitTumbler->labelOffset, "unit offset");
    }
    p.Flag(rv->negative, f.altitudeDigits.negative, "negative");
    p.Bits(rv->vertical_speed, f.verticalSpeed.gaugeValue, "vertical speed");
    p.Flag(rv->sink_rate_led, f.verticalSpeed.sinkRateLEDOn, "sink rate led");

    // the staging stack against StageManager itself
    const kspcore_staging_view* sv = kspcore_view_staging(sim);
    ksp::StageManager* sm = ksp::StageManager::Instance;
    p.Flag(sv->valid, sm != nullptr, "staging valid");
    if (sm != nullptr) {
        const std::vector<ksp::StageGroup*> groups = sm->Stages();
        p.Bits(sv->current_stage, static_cast<int32_t>(ksp::StageManager::CurrentStage()), "current stage");
        p.Bits(sv->stage_count, static_cast<uint32_t>(groups.size()), "stage count");
        for (uint32_t i = 0; i < sv->stage_count && i < groups.size(); ++i) {
            const kspcore_staging_stage& s = sv->stages[i];
            p.Bits(s.inverse_stage, static_cast<int32_t>(groups[i]->inverseStageIndex), "stage number");
            p.Bits(s.icon_count, static_cast<uint32_t>(groups[i]->Icons().size()), "icons in stage");
            for (uint32_t k = 0; k < s.icon_count && k < groups[i]->Icons().size(); ++k) {
                const ksp::StageIcon* icon = groups[i]->Icons()[k];
                const kspcore_staging_icon& o = sv->icons[s.first_icon + k];
                p.Bits(o.part_id, icon->part->fields.flightID, "icon part");
                p.Text(o.icon, icon->part->fields.stagingIcon.value_or(std::string()), "icon name");
                p.Bits(o.inverse_stage, static_cast<int32_t>(icon->part->fields.inverseStage), "icon stage");
                p.Bits(o.grouped_count, static_cast<uint32_t>(icon->groupedIcons.size()), "grouped count");
                p.Flag(o.grouped, icon->grouped, "grouped");
                p.Flag(o.active, icon->active, "icon active");
            }
        }
    }

    // the resource rows against the panel's items, and the vessel view's sums against the parts' own amounts
    const kspcore_resource_row* rr = nullptr;
    const uint32_t rows = kspcore_view_resources(sim, &rr);
    p.Bits(rows, static_cast<uint32_t>(h.resources.resourceItems.size()), "resource rows");
    for (uint32_t i = 0; i < rows && i < h.resources.resourceItems.size(); ++i) {
        const ksp::KSP::UI::Screens::ResourceItem& item = h.resources.resourceItems[i];
        p.Bits(rr[i].resource_id, static_cast<int32_t>(item.resourceID), "resource id");
        p.Bits(rr[i].amount, item.vesselResourceCurrent, "resource amount");
        p.Bits(rr[i].max_amount, item.vesselResourceTotal, "resource max");
        p.Bits(rr[i].bar, item.barValue, "resource bar");
        p.Bits(rr[i].rate, item.deltaSmoothed, "resource rate");
        p.Text(rr[i].name, item.nameText, "resource name");
        p.Text(rr[i].amount_text, item.amountText, "amount text");
        p.Text(rr[i].max_text, item.maxText, "max text");
        p.Text(rr[i].rate_text, item.deltaText, "rate text");
        ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
        if (rr[i].stage_mode == 0 && v != nullptr) {
            double amount = 0.0, max = 0.0;
            for (size_t k = v->parts.size(); k-- > 0;) {
                if (const auto* r = v->parts[k]->ResourceList().Get(item.resourceID)) {
                    amount += r->amount;
                    max += r->maxAmount;
                }
            }
            p.Bits(rr[i].amount, amount, "amount against the parts");
            p.Bits(rr[i].max_amount, max, "max against the parts");
        }
    }

    // the orbit lines: the active vessel's line against the FlightHudView's OrbitRendererBase, the others against the host's lines
    p.Bits(orbits, static_cast<uint32_t>(h.orbits.size()), "orbit count");
    for (uint32_t i = 0; i < orbits && i < h.orbits.size(); ++i) {
        const ksp::ui::OrbitLine& l = h.orbits[i];
        const kspcore_orbit_view& o = ov[i];
        p.Bits(o.vessel_id, l.vesselId, "orbit vessel");
        p.Bits(o.body_id, l.bodyId, "orbit body");
        p.Bits(o.reference_body_id, l.referenceBodyId, "orbit reference");
        p.Bits(o.point_count, static_cast<uint32_t>(l.sampleE.size()), "orbit points");
        for (uint32_t k = 0; k < o.point_count && k < l.sampleE.size(); ++k) {
            p.Bits(o.sample_e[k], l.sampleE[k], "sample E");
            for (int c = 0; c < 3; ++c) p.Bits(o.points[3 * k + c], l.points[3 * k + c], "orbit point");
        }
        p.Bits(o.draw_end, static_cast<int32_t>(l.drawEnd), "draw end");
        p.Vec(o.ap, l.ap, "ap");
        p.Vec(o.pe, l.pe, "pe");
        p.Vec(o.an, l.an, "an");
        p.Vec(o.dn, l.dn, "dn");
        p.Flag(o.ap_visible, l.apVisible, "ap visible");
        p.Flag(o.pe_visible, l.peVisible, "pe visible");
        p.Text(o.ap_caption, l.apCaption, "ap caption");
        p.Text(o.pe_caption, l.peCaption, "pe caption");
        p.Text(o.an_caption, l.anCaption, "an caption");
        p.Text(o.dn_caption, l.dnCaption, "dn caption");
        p.Text(o.caption_line1, l.captionLine1, "caption 1");
        p.Text(o.caption_line2, l.captionLine2, "caption 2");
    }
    if (orbits > 0) p.Bits(ov[0].point_count, static_cast<uint32_t>(f.activeOrbit.sampleE.size()), "active orbit samples");
    *compared += p.n;
    return p.bad;
}
