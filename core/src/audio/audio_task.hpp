// WP-49: the coroutine record shared by the audio sources' translation units.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "ksp/audio/audio_system.hpp"

namespace ksp::audio {

struct AudioSystem::Task {
    enum Kind { LevelLoaded, WaitAndPlayLoop, PlaySpaceCenter, PlayFlight, PlayList, Fade };
    Kind kind = LevelLoaded;
    int phase = 0;           // where the coroutine resumes
    int level = 0;           // LevelLoaded
    double wake = 0.0;       // WaitForSeconds
    int list = 0;            // PlayList: 0 construction, 1 mission builder
    // Fade (PauseWithFadeRoutine's arguments and locals)
    int handler = 0;
    uint32_t id = 0;
    float duration = 0.0f, volume = 0.0f, time = 0.0f, elapsed = 0.0f;
    bool loop = false;
    std::string clip;
};

}  // namespace ksp::audio
