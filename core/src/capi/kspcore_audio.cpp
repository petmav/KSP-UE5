// WP-49b: include/kspcore/kspcore_audio.h over ksp::host::AudioHost.
#include <stdexcept>

#include "capi_internal.hpp"
#include "ksp/host/audio_host.hpp"
#include "kspcore/kspcore_audio.h"

namespace {

using kspcore_capi::Guard;

ksp::host::AudioHost& Audio(kspcore_sim* sim) {
    if (sim == nullptr || !sim->audio) throw std::logic_error("no audio map loaded (kspcore_audio_load)");
    return *sim->audio;
}

template <class F>
int Call(kspcore_sim* sim, const char* where, F&& f) {
    return Guard(where, 0, [&] { return f(Audio(sim)); });
}

}  // namespace

extern "C" {

int kspcore_audio_load(kspcore_sim* sim, const char* audio_map_path) {
    return Guard("kspcore_audio_load", 0, [&]() -> int {
        if (sim == nullptr || audio_map_path == nullptr) throw std::invalid_argument("sim or path is NULL");
        ksp::audio::AudioMap map = ksp::audio::AudioMap::Load(audio_map_path);
        sim->audio.reset();
        sim->audio = std::make_shared<ksp::host::AudioHost>(std::move(map));
        return 1;
    });
}

int kspcore_audio_update(kspcore_sim* sim, const kspcore_audio_frame* frame) {
    return Call(sim, "kspcore_audio_update", [&](ksp::host::AudioHost& a) {
        if (frame == nullptr || frame->struct_size < sizeof(kspcore_audio_frame)) throw std::invalid_argument("frame");
        a.Update(sim->host.get(), *frame);
        return 1;
    });
}

const kspcore_audio_view* kspcore_audio_view_get(kspcore_sim* sim) {
    return Guard("kspcore_audio_view_get", static_cast<const kspcore_audio_view*>(nullptr), [&] { return &Audio(sim).View(); });
}

int kspcore_audio_cue(kspcore_sim* sim, const char* name) {
    return Call(sim, "kspcore_audio_cue", [&](ksp::host::AudioHost& a) { return name != nullptr && a.System().Cue(name) ? 1 : 0; });
}

int kspcore_audio_facility(kspcore_sim* sim, int theme) {
    return Call(sim, "kspcore_audio_facility", [&](ksp::host::AudioHost& a) {
        a.System().SetFacility(theme);
        return 1;
    });
}

int kspcore_audio_volumes_get(kspcore_sim* sim, kspcore_audio_volumes* out) {
    return Call(sim, "kspcore_audio_volumes_get", [&](ksp::host::AudioHost&) {
        if (out == nullptr || out->struct_size < sizeof(*out)) throw std::invalid_argument("out");
        const ksp::audio::Volumes v = ksp::audio::AudioSystem::CurrentVolumes();
        out->master = v.master;
        out->ship = v.ship;
        out->ambience = v.ambience;
        out->music = v.music;
        out->ui = v.ui;
        out->voice = v.voice;
        return 1;
    });
}

int kspcore_audio_volumes_set(kspcore_sim* sim, const kspcore_audio_volumes* in) {
    return Call(sim, "kspcore_audio_volumes_set", [&](ksp::host::AudioHost& a) {
        if (in == nullptr || in->struct_size < sizeof(*in)) throw std::invalid_argument("in");
        a.System().ApplyVolumes({in->master, in->ship, in->ambience, in->music, in->ui, in->voice});
        return 1;
    });
}

int kspcore_audio_alarm(kspcore_sim* sim, const char* name, const char* file, float length, int repeats) {
    return Call(sim, "kspcore_audio_alarm", [&](ksp::host::AudioHost& a) {
        return name != nullptr && a.System().PlayAlarm(name, length, file != nullptr ? file : "", repeats) ? 1 : 0;
    });
}

int kspcore_audio_alarm_stop(kspcore_sim* sim) {
    return Call(sim, "kspcore_audio_alarm_stop", [](ksp::host::AudioHost& a) {
        a.System().StopAlarm();
        return 1;
    });
}

}  // extern "C"
