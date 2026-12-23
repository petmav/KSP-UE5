// WP-49b: feeds ksp::audio::AudioSystem from the running game (scene, vessel, camera, warp, pause, sound cues) and keeps the C ABI's
// view of it (include/kspcore/kspcore_audio.h).
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "ksp/audio/audio_system.hpp"
#include "ksp/save/save_enums.hpp"
#include "kspcore/kspcore_audio.h"

namespace ksp::host {

class GameHost;

class AudioHost {
public:
    explicit AudioHost(audio::AudioMap map);  // subscribes to the pause, settings and scene load events
    ~AudioHost();
    AudioHost(const AudioHost&) = delete;
    AudioHost& operator=(const AudioHost&) = delete;

    audio::AudioSystem& System() { return audio_; }
    void Update(GameHost* game, const kspcore_audio_frame& frame);  // `game` may be null (no game started)
    const kspcore_audio_view& View();

private:
    void OnPause() { audio_.OnGamePause(); }
    void OnUnpause() { audio_.OnGameUnpause(); }
    void OnSettingsApplied() { audio_.OnSettingsApplied(); }
    void OnSceneLoad(GameScenes) { reload_ = true; }

    audio::AudioSystem audio_;
    int scene_ = -1, editorFacility_ = 0;
    bool reload_ = false;
    double milliseconds_ = 0.0;
    std::vector<audio::OneShot> shots_;
    std::vector<kspcore_audio_one_shot> shotViews_;
    std::deque<std::string> names_;
    kspcore_audio_view view_{};
};

}  // namespace ksp::host
