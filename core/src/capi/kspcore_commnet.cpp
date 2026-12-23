// WP-39c: include/kspcore/kspcore_commnet.h over ksp::host::CommNetHost.
#include <algorithm>
#include <cstring>
#include <vector>

#include "capi_internal.hpp"
#include "kspcore/kspcore_commnet.h"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/commnet/comm_net_vessel.hpp"
#include "ksp/commnet/commnet_scene.hpp"
#include "ksp/host/commnet_host.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/vessel.hpp"

using kspcore_capi::Guard;
using kspcore_capi::SetError;
namespace CN = ksp::CommNet;

namespace {

ksp::Game* CurrentGameOf(kspcore_sim* sim, const char* where) {
    if (sim == nullptr || !sim->host || ksp::HighLogic::CurrentGame() == nullptr || !ksp::HighLogic::CurrentGame()->Parameters) {
        SetError(where, "no game");
        return nullptr;
    }
    return ksp::HighLogic::CurrentGame();
}

void CopyName(char (&out)[KSPCORE_COMMNET_NAME], const std::string& s) {
    size_t n = std::min(s.size(), sizeof out - 1);
    while (n > 0 && n < s.size() && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;  // not inside a UTF-8 sequence
    std::memcpy(out, s.data(), n);
    out[n] = 0;
}

}  // namespace

int kspcore_commnet_set_stations(kspcore_sim* sim, const char* config_text) {
    return Guard("kspcore_commnet_set_stations", -1, [&] {
        if (sim == nullptr || !sim->host || config_text == nullptr) {
            SetError("kspcore_commnet_set_stations", "no game or no text");
            return -1;
        }
        sim->host->CommNet().SetStations(config_text);
        return 0;
    });
}

int kspcore_commnet_available(kspcore_sim* sim) {
    return Guard("kspcore_commnet_available", -1, [&] {
        if (sim == nullptr || !sim->host) return -1;
        return sim->host->CommNet().HasStations() ? 1 : 0;
    });
}

int kspcore_commnet_get_settings(kspcore_sim* sim, kspcore_commnet_settings* out) {
    return Guard("kspcore_commnet_get_settings", -1, [&] {
        ksp::Game* game = CurrentGameOf(sim, "kspcore_commnet_get_settings");
        if (game == nullptr || out == nullptr || out->struct_size < sizeof *out) return -1;
        const CN::CommNetParams& p = game->Parameters->CustomParams<CN::CommNetParams>();
        out->enabled = game->Parameters->Difficulty.EnableCommNet;
        out->require_signal_for_control = p.requireSignalForControl;
        out->plasma_blackout = p.plasmaBlackout;
        out->ground_stations = p.enableGroundStations;
        out->range_modifier = p.rangeModifier;
        out->dsn_modifier = p.DSNModifier;
        out->occlusion_vacuum = p.occlusionMultiplierVac;
        out->occlusion_atmosphere = p.occlusionMultiplierAtm;
        return 0;
    });
}

int kspcore_commnet_set_settings(kspcore_sim* sim, const kspcore_commnet_settings* in) {
    return Guard("kspcore_commnet_set_settings", -1, [&] {
        ksp::Game* game = CurrentGameOf(sim, "kspcore_commnet_set_settings");
        if (game == nullptr || in == nullptr || in->struct_size < sizeof *in) return -1;
        CN::CommNetParams& p = game->Parameters->CustomParams<CN::CommNetParams>();
        game->Parameters->Difficulty.EnableCommNet = in->enabled != 0;
        p.requireSignalForControl = in->require_signal_for_control != 0;
        p.plasmaBlackout = in->plasma_blackout != 0;
        p.enableGroundStations = in->ground_stations != 0;
        p.rangeModifier = in->range_modifier;
        p.DSNModifier = in->dsn_modifier;
        p.occlusionMultiplierVac = in->occlusion_vacuum;
        p.occlusionMultiplierAtm = in->occlusion_atmosphere;
        if (CN::CommNetNetwork::Initialized()) CN::CommNetNetwork::Reset();  // as onGameSettingsApplied does
        return 0;
    });
}

int kspcore_commnet_get_state(kspcore_sim* sim, kspcore_commnet_state* out) {
    return Guard("kspcore_commnet_get_state", -1, [&] {
        if (sim == nullptr || !sim->host || out == nullptr || out->struct_size < sizeof *out) {
            SetError("kspcore_commnet_get_state", "no game or a struct that is too small");
            return -1;
        }
        const uint32_t size = out->struct_size;
        std::memset(out, 0, sizeof *out);
        out->struct_size = size;
        const ksp::host::CommNetHost& net = sim->host->CommNet();
        out->running = net.Running();
        out->stations = net.ActiveStations();
        ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
        if (!net.Running() || v == nullptr || v->connection == nullptr || v->connection->Comm() == nullptr) return 0;
        CN::CommNetVessel& c = *v->connection;
        out->has_vessel = 1;
        out->connected = c.IsConnected;
        out->connected_home = c.IsConnectedHome;
        out->signal = static_cast<int32_t>(c.Signal());
        out->control_state = static_cast<int32_t>(c.ControlState());
        out->control_level = static_cast<int32_t>(v->CurrentControlLevel());
        out->in_plasma = c.InPlasma();
        out->hops = c.ControlPath().Count();
        out->strength = c.SignalStrengthValue();
        return 0;
    });
}

int kspcore_commnet_get_lines(kspcore_sim* sim, int path_only, kspcore_commnet_line* out, int capacity) {
    return Guard("kspcore_commnet_get_lines", -1, [&] {
        if (sim == nullptr || !sim->host || (out == nullptr && capacity > 0)) {
            SetError("kspcore_commnet_get_lines", "no game or no buffer");
            return -1;
        }
        const ksp::host::CommNetHost& net = sim->host->CommNet();
        ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
        std::vector<ksp::host::CommNetHost::Line> lines;
        if (!path_only)
            lines = net.Links();
        else if (v != nullptr)
            lines = net.ControlPath(*v);
        const int n = static_cast<int>(lines.size());
        // the snapshot's frame: relative to the dominant body's centre
        const ksp::Vector3d origin = ksp::FlightGlobals::currentMainBody != nullptr ? ksp::FlightGlobals::currentMainBody->position : ksp::Vector3d();
        for (int i = 0; i < std::min(n, capacity); ++i) {
            const ksp::host::CommNetHost::Line& l = lines[static_cast<size_t>(i)];
            kspcore_commnet_line& o = out[i];
            o = {};
            const ksp::Vector3d from = l.from - origin, to = l.to - origin;
            o.from[0] = from.x, o.from[1] = from.y, o.from[2] = from.z;
            o.to[0] = to.x, o.to[1] = to.y, o.to[2] = to.z;
            o.strength = l.strength;
            o.kind = l.kind;
            o.on_path = l.onPath;
            CopyName(o.from_name, l.fromName);
            CopyName(o.to_name, l.toName);
        }
        return n;
    });
}
