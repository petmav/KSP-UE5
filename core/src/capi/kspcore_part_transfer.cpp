// C ABI v2, "part transfer" domain (include/kspcore/kspcore_part_transfer.h, WP-43b).
#include <algorithm>
#include <string>
#include <vector>

#include "../host/part_transfer_host.hpp"
#include "capi_internal.hpp"
#include "kspcore/kspcore_part_transfer.h"

using kspcore_capi::Guard;
using ksp::host::PartTransferHost;

namespace {

PartTransferHost* Host(kspcore_sim* sim, const char* where) {
    if (sim == nullptr) {
        kspcore_capi::SetError(where, "null handle");
        return nullptr;
    }
    PartTransferHost* host = sim->host ? sim->host->PartTransfer() : nullptr;
    if (host == nullptr) kspcore_capi::SetError(where, "no flight scene");
    return host;
}

}  // namespace

extern "C" {

int kspcore_part_windows(kspcore_sim* sim, const uint32_t* part_ids, size_t count) {
    return Guard("kspcore_part_windows", 0, [&] {
        PartTransferHost* host = Host(sim, "kspcore_part_windows");
        if (host == nullptr) return 0;
        if (part_ids == nullptr && count != 0) {
            kspcore_capi::SetError("kspcore_part_windows", "null argument");
            return 0;
        }
        host->SetWindows(part_ids, count);
        return 1;
    });
}

size_t kspcore_resource_transfers(kspcore_sim* sim, uint32_t part_id, kspcore_resource_transfer* out, size_t capacity) {
    return Guard("kspcore_resource_transfers", static_cast<size_t>(0), [&]() -> size_t {
        PartTransferHost* host = Host(sim, "kspcore_resource_transfers");
        if (host == nullptr) return 0;
        static thread_local std::vector<PartTransferHost::RowView> rows;
        rows = host->Rows(part_id);
        for (size_t i = 0; out != nullptr && i < std::min(rows.size(), capacity); ++i) {
            out[i] = kspcore_resource_transfer{};
            out[i].struct_size = sizeof(kspcore_resource_transfer);
            out[i].part_id = rows[i].partId;
            out[i].resource_id = rows[i].resourceId;
            out[i].state = static_cast<int32_t>(rows[i].state);
            out[i].name = rows[i].name.c_str();
        }
        return rows.size();
    });
}

int kspcore_crew_transfer_state(kspcore_sim* sim, kspcore_crew_transfer* out) {
    return Guard("kspcore_crew_transfer_state", -1, [&] {
        PartTransferHost* host = Host(sim, "kspcore_crew_transfer_state");
        if (host == nullptr) return -1;
        if (out == nullptr || out->struct_size != sizeof(kspcore_crew_transfer)) {
            kspcore_capi::SetError("kspcore_crew_transfer_state", "bad struct_size");
            return -1;
        }
        static thread_local PartTransferHost::CrewView view;
        view = PartTransferHost::CrewView{};
        if (!host->Crew(view)) return 0;
        out->part_id = view.partId;
        out->crew_name = view.crewName.c_str();
        out->instruction = view.instruction.c_str();
        out->free_parts = view.freeParts.data();
        out->free_count = view.freeParts.size();
        out->full_parts = view.fullParts.data();
        out->full_count = view.fullParts.size();
        return 1;
    });
}

}  // extern "C"
