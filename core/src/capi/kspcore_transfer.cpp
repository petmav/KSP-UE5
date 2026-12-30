// C ABI v2, "transfer" domain (include/kspcore/kspcore_transfer.h, WP-07b): copies the maneuver tool's state into the C structs.
#include <deque>
#include <string>
#include <vector>

#include "capi_internal.hpp"
#include "../host/transfer_host.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/util/ksp_util.hpp"
#include "kspcore/kspcore_transfer.h"

namespace {

using kspcore_capi::Guard;
namespace transfer = ksp::transfer;

struct Cache {
    std::deque<std::string> text;
    std::vector<kspcore_transfer_target> targets;
    std::vector<const char*> positions;
    kspcore_transfer_view view{};

    const char* Keep(std::string s) {
        text.push_back(std::move(s));
        return text.back().c_str();
    }
};

void Vec(double (&out)[3], const ksp::Vector3d& v) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

void Clear(Cache& c) {
    c.text.clear();
    c.targets.clear();
    c.positions.clear();
    kspcore_transfer_view& v = c.view;
    v = kspcore_transfer_view{};
    v.struct_size = sizeof v;
    v.source_body = v.target_body = -1;
    for (const char** s : {&v.error_text, &v.help_text, &v.state_text, &v.question_title, &v.question_message, &v.question_ok,
                           &v.question_leave, &v.question_cancel, &v.header_target, &v.header_window_start, &v.header_window_end,
                           &v.label_departure, &v.label_departure_dv, &v.label_arrival, &v.label_arrival_dv, &v.label_duration,
                           &v.departure_text, &v.arrival_text, &v.duration_text, &v.departure_offset_text, &v.arrival_offset_text,
                           &v.departure_dv_text, &v.low_circularization_text, &v.high_circularization_text})
        *s = "";
}

void Fill(Cache& c, ksp::host::TransferHost& host) {
    ksp::ui::ManeuverTool& tool = host.tool;
    kspcore_transfer_view& v = c.view;
    v.valid = 1;
    v.available = ksp::host::TransferHost::Available() ? 1 : 0;
    v.open = tool.IsOpen() ? 1 : 0;
    const transfer::Data* d = tool.Data();
    if (!tool.IsOpen() || d == nullptr) return;
    v.state = static_cast<int32_t>(d->calculationState);
    v.running = tool.Running() ? 1 : 0;
    v.progress = tool.ProgressPercent();
    v.error_state = tool.ErrorState() ? 1 : 0;
    v.found_intercept = tool.FoundIntercept() ? 1 : 0;
    v.create_enabled = tool.CreateEnabled() ? 1 : 0;
    v.node_created = tool.NodeCreated() ? 1 : 0;
    v.question = static_cast<int32_t>(tool.Question());
    v.position_index = tool.PositionIndex();
    v.source_body = d->sourceBody != nullptr ? d->sourceBody->flightGlobalsIndex : -1;
    v.target_body = d->targetBody != nullptr ? d->targetBody->flightGlobalsIndex : -1;
    v.searches = tool.Searches();
    for (const ksp::ui::ToolTarget& t : tool.Targets()) {
        kspcore_transfer_target o{};
        o.struct_size = sizeof o;
        o.body_id = t.body->flightGlobalsIndex;
        o.selected = t.body == d->targetBody ? 1 : 0;
        o.window_start = t.windowStart;
        o.window_end = t.windowEnd;
        o.label = c.Keep(t.label);
        o.window_start_text = c.Keep(t.windowStartText);
        o.window_end_text = c.Keep(t.windowEndText);
        c.targets.push_back(o);
    }
    v.target_count = static_cast<uint32_t>(c.targets.size());
    v.targets = c.targets.empty() ? nullptr : c.targets.data();
    for (int i = 0; i < tool.PositionCount(); ++i) c.positions.push_back(c.Keep(tool.PositionLabel(i)));
    v.position_count = static_cast<uint32_t>(c.positions.size());
    v.positions = c.positions.data();
    v.error_text = c.Keep(tool.ErrorText());
    v.help_text = c.Keep(tool.HelpText());
    v.state_text = c.Keep(tool.StateText());
    const auto q = tool.QuestionTexts();
    v.question_title = c.Keep(q[0]);
    v.question_message = c.Keep(q[1]);
    v.question_ok = c.Keep(q[2]);
    v.question_leave = c.Keep(q[3]);
    v.question_cancel = c.Keep(q[4]);
    const auto loc = [&](const char* tag) { return c.Keep(ksp::Localizer::Format(tag)); };
    v.header_target = loc("#autoLOC_6002693");  // TransferTypeSimple.cs:223
    v.header_window_start = loc("#autoLOC_6002691");
    v.header_window_end = loc("#autoLOC_6002692");
    v.label_departure = loc("#autoLOC_6002686");  // TransferTypeSimple.cs:1184-1196
    v.label_departure_dv = loc("#autoLOC_6002687");
    v.label_arrival = loc("#autoLOC_6002688");
    v.label_arrival_dv = loc("#autoLOC_6002689");
    v.label_duration = loc("#autoLOC_6002690");
    if (d->calculationState != transfer::CalculationState::complete) return;
    v.departure_ut = d->startBurnTime;
    v.time_to_departure = d->startBurnTime - ksp::Planetarium::GetUniversalTime();
    v.transfer_time = d->transferTime;
    v.arrival_ut = d->arrivalTime;
    v.phase_angle_current = d->phaseAngleCurrent;
    v.phase_angle_target = d->phaseAngleTarget;
    v.ejection_angle = d->ejectAngle;
    v.ejection_angle_retrograde = d->ejectAngleRetrograde ? 1 : 0;
    v.correction_required = d->correctionBurnRequired ? 1 : 0;
    v.ejection_inclination = d->ejectionInclination;
    v.ejection_velocity = d->ejectionVelocity.magnitude();
    v.capture_velocity = d->captureVelocity.magnitude();
    Vec(v.transfer_dv, d->transferdV);
    Vec(v.node_dv, tool.NodeDeltaV());
    v.departure_dv = tool.DepartureDeltaV();
    v.correction_ut = d->correctionBurnTime;
    Vec(v.correction_dv, d->correctiondV);
    v.low_circularization_dv = tool.LowCircularizationDv();
    v.low_circularization_altitude = tool.LowCircularizationAltitude();
    v.high_circularization_dv = tool.HighCircularizationDv();
    v.high_circularization_altitude = tool.HighCircularizationAltitude();
    // the texts of TransferTypeSimple.cs:778-860
    v.departure_text = c.Keep(ksp::KSPUtil::PrintDateCompact(d->startBurnTime, true, true));
    v.arrival_text = c.Keep(ksp::KSPUtil::PrintDateCompact(d->arrivalTime, true, true));
    v.duration_text = c.Keep(ksp::KSPUtil::PrintTime(d->transferTime, 3, false));
    v.departure_offset_text = c.Keep(ksp::KSPUtil::PrintTimeCompact(d->startBurnTime, true));
    v.arrival_offset_text = c.Keep(ksp::KSPUtil::PrintTimeCompact(d->arrivalTime, true));
    v.departure_dv_text = c.Keep(tool.DeltaVText());
    v.low_circularization_text = c.Keep(tool.LowCircularizationText());
    v.high_circularization_text = c.Keep(tool.HighCircularizationText());
}

}  // namespace

extern "C" const kspcore_transfer_view* kspcore_transfer_get(kspcore_sim* sim) {
    return Guard("kspcore_transfer_get", static_cast<const kspcore_transfer_view*>(nullptr), [&]() -> const kspcore_transfer_view* {
        if (sim == nullptr) {
            kspcore_capi::SetError("kspcore_transfer_get", "null handle");
            return nullptr;
        }
        static thread_local Cache cache;
        Clear(cache);
        ksp::host::TransferHost* host = sim->host ? sim->host->Transfer() : nullptr;
        if (host != nullptr) Fill(cache, *host);
        return &cache.view;
    });
}
