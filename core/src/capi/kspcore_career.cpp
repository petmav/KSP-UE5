// C ABI v2, the career's dialogs (include/kspcore/kspcore_career.h, WP-46c): copies ScienceDialog::View, the editor's purchase offer and
// the recovery dialog into the C structs, into storage that lives until the next call of the same function. Every entry point catches
// all C++ exceptions.
#include <stdexcept>
#include <string>
#include <vector>

#include "../host/career_host.hpp"
#include "../host/science_dialog.hpp"
#include "capi_internal.hpp"
#include "ksp/career/scenario_misc.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/parts/part.hpp"
#include "kspcore/kspcore_career.h"

namespace {

using kspcore_capi::Guard;
using kspcore_capi::SetError;

bool HasGame(kspcore_sim* sim, const char* where) {
    if (sim != nullptr && sim->host) return true;
    SetError(where, sim == nullptr ? "sim is NULL" : "no game (kspcore_game_new / kspcore_game_load first)");
    return false;
}

}  // namespace

extern "C" {

const kspcore_science_dialog* kspcore_science_dialog_get(kspcore_sim* sim) {
    const kspcore_science_dialog* none = nullptr;
    return Guard("kspcore_science_dialog_get", none, [&]() -> const kspcore_science_dialog* {
        if (!HasGame(sim, "kspcore_science_dialog_get")) return nullptr;
        ksp::host::ScienceDialog& d = sim->host->Career().Science();
        if (!d.Visible()) return nullptr;
        static thread_local ksp::host::ScienceDialog::View v;
        static thread_local kspcore_science_dialog o;
        v = d.Current();
        o = {};
        o.open = v.open ? 1 : 0;
        o.show_reset = v.showReset ? 1 : 0;
        o.has_lab = v.hasLab ? 1 : 0;
        o.lab_available = v.labAvailable ? 1 : 0;
        o.page_index = v.pageIndex;
        o.page_count = v.pageCount;
        o.part_id = v.host != nullptr ? v.host->fields.flightID : 0;
        o.title = v.title.c_str();
        o.result_text = v.resultText.c_str();
        o.data_text = v.dataText.c_str();
        o.recovery_text = v.recoveryText.c_str();
        o.transmit_text = v.transmitText.c_str();
        o.warning = v.warning.c_str();
        o.data_size = v.dataSize;
        o.recovery_value = v.recoveryValue;
        o.transmit_value = v.transmitValue;
        o.reference_value = v.refValue;
        o.remaining_science = v.remainingScience;
        o.value_after_recovery = v.valueAfterRecovery;
        o.value_after_transmit = v.valueAfterTransmit;
        o.comm_bonus = v.commBonus;
        o.recovery_bar = v.recoveryPrimary;
        o.recovery_bar_secondary = v.recoverySecondary;
        o.transmit_bar = v.transmitPrimary;
        o.transmit_bar_secondary = v.transmitSecondary;
        o.transmit_percent = v.transmitPercent.c_str();
        o.signal_text = v.signalText.c_str();
        o.transmit_tooltip = v.transmitTooltip.c_str();
        o.lab_text = v.labText.c_str();
        o.lab_tooltip = v.labTooltip.c_str();
        o.question = static_cast<int32_t>(v.question);
        o.question_title = v.questionTitle.c_str();
        o.question_text = v.questionText.c_str();
        o.proceed_text = v.proceedText.c_str();
        o.cancel_text = v.cancelText.c_str();
        o.option_text = v.optionText.c_str();
        return &o;
    });
}

int kspcore_editor_part_purchase(kspcore_sim* sim, const char* part_name, kspcore_part_purchase* out) {
    return Guard("kspcore_editor_part_purchase", -1, [&] {
        if (!HasGame(sim, "kspcore_editor_part_purchase") || part_name == nullptr || out == nullptr) return -1;
        *out = sim->host->EditorPartPurchase(part_name);
        return 0;
    });
}

const kspcore_recovery_dialog* kspcore_recovery_dialog_get(kspcore_sim* sim) {
    const kspcore_recovery_dialog* none = nullptr;
    return Guard("kspcore_recovery_dialog_get", none, [&]() -> const kspcore_recovery_dialog* {
        if (!HasGame(sim, "kspcore_recovery_dialog_get")) return nullptr;
        const ksp::KSP::UI::Screens::MissionRecoveryDialog* d = sim->host->RecoveryDialog();
        if (d == nullptr) return nullptr;
        // a copy: the strings stay valid after a dismiss
        static thread_local ksp::KSP::UI::Screens::MissionRecoveryDialog c;
        static thread_local std::vector<kspcore_recovery_science> science;
        static thread_local std::vector<kspcore_recovery_part> parts;
        static thread_local std::vector<kspcore_recovery_resource> resources;
        static thread_local std::vector<kspcore_recovery_crew> crew;
        static thread_local kspcore_recovery_dialog o;
        c = *d;
        science.clear(), parts.clear(), resources.clear(), crew.clear();
        for (const auto& w : c.scienceWidgets) science.push_back({w.subjectID.c_str(), w.title.c_str(), w.dataGathered, w.scienceAmount});
        for (const auto& w : c.partWidgets)
            parts.push_back({w.partName.c_str(), w.title.c_str(), w.count, w.dryCost, w.fuelCost, w.totalValue});
        for (const auto& w : c.resourceWidgets)
            resources.push_back({w.resourceName.c_str(), w.title.c_str(), w.amount, w.unitCost, w.totalValue});
        for (const auto& w : c.crewWidgets)
            crew.push_back({w.name.c_str(), w.trait.c_str(), static_cast<uint8_t>(w.isTourist), static_cast<uint8_t>(w.veteran),
                            static_cast<uint8_t>(w.female), w.xpGained, w.levelsGained, w.newLevel});
        o = {};
        o.window_title = c.windowTitle.c_str();
        o.recovery_location = c.recoveryLocation.c_str();
        o.recovery_factor = c.recoveryFactor.c_str();
        o.funds_earned = c.fundsEarned;
        o.funds_total = c.totalFunds;
        o.science_earned = c.scienceEarned;
        o.science_total = c.totalScience;
        o.reputation_earned = c.reputationEarned;
        o.reputation_total = c.totalReputation;
        o.science_count = static_cast<uint32_t>(science.size());
        o.science = science.data();
        o.part_count = static_cast<uint32_t>(parts.size());
        o.parts = parts.data();
        o.resource_count = static_cast<uint32_t>(resources.size());
        o.resources = resources.data();
        o.crew_count = static_cast<uint32_t>(crew.size());
        o.crew = crew.data();
        return &o;
    });
}

}  // extern "C"
