// WP-49: MusicLogic (MusicLogic.cs) and PauseAudioFadeHandler (PauseAudioFadeHandler.cs). Unity's coroutines are tasks that run to
// their first yield when started and resume once per frame after the components' Update, in start order. MusicLogic stops its
// coroutines by name (StopCoroutine("PlayList") ...) although it starts them from IEnumerators, which Unity does not match: they end
// only by their own loop conditions, and so do these.
#include <cstdlib>

#include "audio_task.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/random.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/random.hpp"

namespace ksp::audio {

namespace {
constexpr int kMainMenu = 2, kSettings = 3, kCredits = 4, kSpaceCenter = 5, kEditor = 6, kFlight = 7, kTrackStation = 8,
              kMissionBuilder = 21;
}

// C# MusicLogic.cs:99-107
void AudioSystem::SetMusicVolume(float v1, float v2) {
    setVolume_[0] = v1;
    setVolume_[1] = v2;
    SetVolume(kMusic1, v1);
    SetVolume(kMusic2, v2);
}

// C# MusicLogic.cs:177-194
void AudioSystem::GetSettings() {
    switch (currentScene_) {
        case kEditor: SetMusicVolume(GameSettings::MUSIC_VOLUME, GameSettings::AMBIENCE_VOLUME); break;
        default: SetMusicVolume(GameSettings::MUSIC_VOLUME, GameSettings::MUSIC_VOLUME); break;
        case kSpaceCenter:
            if (!facilityOpen()) SetMusicVolume(GameSettings::AMBIENCE_VOLUME, GameSettings::AMBIENCE_VOLUME);
            break;
    }
}

// C# MusicLogic.cs:131-175
void AudioSystem::OnGamePause() {
    FlightAmbienceStop();  // AmbienceControl.cs:36: onGamePause -> flightAmbienceStop
    if (facilityOpen()) {
        playingBeforePause_[0] = playingBeforePause_[1] = false;
        return;
    }
    playingBeforePause_[0] = src(kMusic1).isPlaying();
    playingBeforePause_[1] = src(kMusic2).isPlaying();
    Pause(kMusic1);
    Pause(kMusic2);
    SetMusicVolume(0.0f, 0.0f);
    gamePaused_ = true;
}

void AudioSystem::OnGameUnpause() {
    FlightAmbienceGo();  // AmbienceControl.cs:37, in every scene
    if (playingBeforePause_[0]) Play(kMusic1);
    if (playingBeforePause_[1]) Play(kMusic2);
    GetSettings();
    gamePaused_ = false;
}

void AudioSystem::OnSettingsApplied() { GetSettings(); }  // MusicLogic.cs:120

// C# MusicLogic.cs:196-219; AudioMuter.cs:19
void AudioSystem::OnSceneLoadRequested(int scene) {
    muted_ = true;
    gamePaused_ = false;
    currentScene_ = scene;
    GetSettings();
    switch (scene) {
        default:
            Stop(kMusic1);
            Stop(kMusic2);
            break;
        case kMainMenu:
            if (!backFromSettings_) {
                ResetConstValues();
                Stop(kMusic1);
                Stop(kMusic2);
            }
            break;
        case kSettings: break;
    }
}

// C# MusicLogic.cs:221-224 (sceneLoaded), AmbienceControl.cs:56-67 (onLevelWasLoaded), AudioMuter.cs:24
void AudioSystem::OnSceneLoaded(int scene) {
    facility_ = -1;  // the facility screens are part of the space center scene
    auto t = std::make_shared<Task>();
    t->kind = Task::LevelLoaded;
    t->level = scene;
    Start(std::move(t));
    if (scene == kFlight) FlightAmbienceGo();
    if (scene == kEditor) EditorAmbienceGo();
    if (scene != kMissionBuilder) muted_ = false;
}

// C# MusicLogic.cs:226-289
bool AudioSystem::StepLevelLoaded(Task& t) {
    switch (t.phase++) {
        case 0:
            if (t.level >= 10 && t.level <= 17) return false;
            gamePaused_ = false;
            if (t.level != kSettings && t.level != kMainMenu) {
                Stop(kMusic1);
                Stop(kMusic2);
            }
            return true;
        case 1: return true;  // the second `yield return null`
        default: break;
    }
    switch (t.level) {
        default: break;  // ResetSpaceCenterValues / ResetFlightValues: StopCoroutine by name, which stops nothing
        case kMissionBuilder: {  // MissionBuilderMusic, MusicLogic.cs:431-435
            Stop(kMusic1);
            auto list = std::make_shared<Task>();
            list->kind = Task::PlayList;
            list->list = 1;
            Start(std::move(list));
            break;
        }
        case kMainMenu:
            if (!backFromSettings_) MenuMusic();
            else backFromSettings_ = false;
            break;
        case kSettings:
            backFromSettings_ = true;
            if (!src(kMusic1).isPlaying()) Play(kMusic1);
            break;
        case kCredits: PlayTheme(kMusic1, map_.credits); break;
        case kSpaceCenter:
            ResetConstValues();
            SpaceCenterMusic();
            break;
        case kEditor: ConstructionMusic(in_.editorFacility); break;
        case kFlight:
            ResetConstValues();
            FlightSpaceMusic();
            break;
        case kTrackStation: PlayAmbienceLoop(kMusic1, map_.trackingAmbience, false); break;  // TrackingStMusic, :359-362
    }
    return false;
}

// C# MusicLogic.cs:291-297
void AudioSystem::PlayTheme(SourceId id, const std::string& clip) {
    SetClip(id, clip);
    src(id).loop = false;
    src(id).position = 0.0;
    Play(id);
}

// C# MusicLogic.cs:299-312
void AudioSystem::PlayAmbienceLoop(SourceId id, const std::string& clip, bool randomize) {
    SetClip(id, clip);
    src(id).loop = true;
    float time = 0.0f;
    if (randomize) time = f32store(fx(static_cast<float>(KSPRandom(in_.tickCount).NextDouble())) * fx(Length(clip)));
    src(id).position = time;
    Play(id);
}

// C# MusicLogic.cs:345-357
void AudioSystem::MenuMusic() {
    if (!menuThemePlayedOnce_) {
        PlayTheme(kMusic1, map_.menuTheme);
        auto t = std::make_shared<Task>();  // WaitandPlayLoop, MusicLogic.cs:314-323
        t->kind = Task::WaitAndPlayLoop;
        t->wake = time_ + static_cast<double>(Length(map_.menuTheme));
        Start(std::move(t));
        menuThemePlayedOnce_ = true;
    } else {
        PlayAmbienceLoop(kMusic1, map_.menuAmbience, false);
    }
}

// C# MusicLogic.cs:364-369
void AudioSystem::SpaceCenterMusic() {
    PlayAmbienceLoop(kMusic1, map_.spaceCenterAmbienceDay, true);
    PlayAmbienceLoop(kMusic2, map_.spaceCenterAmbienceNight, true);
    auto t = std::make_shared<Task>();
    t->kind = Task::PlaySpaceCenter;
    Start(std::move(t));
}

// C# MusicLogic.cs:371-406
bool AudioSystem::StepPlaySpaceCenter(Task& t) {
    if (t.phase == 0) {
        if (in_.loadedScene != kSpaceCenter) return false;
        if (gamePaused_) {
            t.phase = 1;
            return true;
        }
    }
    t.phase = 0;
    if (in_.warpAtMax) {
        const float step = f32store(fx(in_.unscaledDeltaTime) * fx(2.0f));
        SetVolume(kMusic1, Mathf::MoveTowards(src(kMusic1).volume, 0.0f, step));
        SetVolume(kMusic2, Mathf::MoveTowards(src(kMusic2).volume, 0.0f, step));
        return true;
    }
    const float localTime = static_cast<float>(in_.sunLocalTime);
    if (src(kMusic1).isPlaying() && !handlers_[0].isPaused && !handlers_[0].isFading)
        SetVolume(kMusic1, f32store(fx(setVolume_[0]) * fx(map_.dayVolumeCurve.Evaluate(localTime))));
    if (src(kMusic2).isPlaying() && !handlers_[1].isPaused && !handlers_[1].isFading)
        SetVolume(kMusic2, f32store(fx(setVolume_[1]) * fx(map_.nightVolumeCurve.Evaluate(localTime))));
    return true;
}

// C# MusicLogic.cs:408-416
void AudioSystem::ConstructionMusic(int facility) {
    if (constructionThemeFirstTime_) return;
    Stop(kMusic1);
    PlayEditorAmbience(facility);
    auto t = std::make_shared<Task>();
    t->kind = Task::PlayList;
    t->list = 0;
    Start(std::move(t));
    constructionThemeFirstTime_ = true;
}

// C# MusicLogic.cs:418-429
void AudioSystem::PlayEditorAmbience(int facility) {
    if (facility == 1) PlayAmbienceLoop(kMusic2, map_.vabAmbience, true);
    else if (facility == 2) PlayAmbienceLoop(kMusic2, map_.sphAmbience, true);
}

// C# MusicLogic.cs:543-547 (EditorDriver.cs:438)
void AudioSystem::HandleEditorSwitch(int facility) {
    in_.editorFacility = facility;
    Stop(kMusic2);
    PlayEditorAmbience(facility);
}

// C# MusicLogic.cs:325-343
bool AudioSystem::StepPlayList(Task& t) {
    const std::vector<std::string>& list = t.list == 0 ? map_.constructionPlaylist : map_.missionBuilderPlayList;
    if (list.empty()) return false;
    if (t.phase == 1 && !playList_) return false;
    t.phase = 1;
    playList_ = in_.loadedScene == kEditor || in_.loadedScene == kMissionBuilder;
    if (!src(kMusic1).isPlaying() && playList_) {
        const int index = UnityRandom::Global().Range(0, static_cast<int>(list.size()));
        PlayTheme(kMusic1, list[static_cast<size_t>(index)]);
    }
    return true;
}

// C# MusicLogic.cs:437-443
void AudioSystem::FlightSpaceMusic() {
    Stop(kMusic1);
    Stop(kMusic2);
    auto t = std::make_shared<Task>();
    t->kind = Task::PlayFlight;
    t->wake = time_ + 2.0;
    Start(std::move(t));
}

// C# MusicLogic.cs:445-496
bool AudioSystem::StepPlayFlight(Task& t) {
    if (t.phase == 0) {
        t.phase = 1;
        return true;  // WaitForSeconds(2)
    }
    if (t.phase == 1) {
        if (time_ < t.wake) return true;
        t.phase = 2;
    }
    if (t.phase == 2) {
        if (in_.loadedScene != kFlight) return false;
    }
    if (gamePaused_) {
        t.phase = 3;
        return true;
    }
    t.phase = 2;
    const std::vector<std::string>& list = map_.spacePlaylist;
    const int count = static_cast<int>(list.size());
    auto theme = [&](int index) {
        if (index < count) PlayTheme(kMusic1, list[static_cast<size_t>(index)]);
    };
    if (in_.hasVessel) {
        if (in_.homeBody) {
            if (in_.altitude > map_.flightMusicSpaceAltitude && count > 0) {
                const int index = UnityRandom::Global().Range(0, count);  // drawn every frame, used only when nothing plays
                if (!src(kMusic1).isPlaying()) theme(index);
            } else if (src(kMusic1).isPlaying()) {
                Stop(kMusic1);
            }
        } else if (!src(kMusic1).isPlaying()) {
            theme(UnityRandom::Global().Range(0, count));
        }
    } else {
        Stop(kMusic1);
    }
    return true;
}

// C# MusicLogic.cs:498-504 (StopCoroutine("PlayList") stops nothing: the loop ends on playList)
void AudioSystem::ResetConstValues() {
    Stop(kMusic2);
    constructionThemeFirstTime_ = false;
    playList_ = false;
}

// C# MusicLogic.cs:516-541
void AudioSystem::SetFacility(int theme) {
    const std::string* clips[4] = {&map_.astroComplexAmbience, &map_.researchComplexAmbience, &map_.missionControlAmbience,
                                   &map_.adminFacilityAmbience};
    if (theme >= 0 && theme < 4) {
        facility_ = theme;
        PauseWithFade(0, 0.5f, *clips[theme], GameSettings::MUSIC_VOLUME, 0.0f, true);
        PauseWithFade(1, 0.5f, std::string(), setVolume_[1], 0.0f, true);
    } else if (facility_ >= 0) {
        facility_ = -1;
        UnpauseWithFade(0);
        UnpauseWithFade(1);
    }
}

// C# PauseAudioFadeHandler.cs:24-33
void AudioSystem::PauseWithFade(int handler, float duration, const std::string& clip, float volume, float time, bool loop) {
    Handler& h = handlers_[handler];
    if (h.routine != 0) h.isFading = false;  // StopCoroutine
    h.isPaused = true;
    StartFade(handler, duration, clip, volume, time, loop);
}

// C# PauseAudioFadeHandler.cs:65-77
void AudioSystem::UnpauseWithFade(int handler) {
    Handler& h = handlers_[handler];
    if (h.routine != 0) h.isFading = false;
    h.isPaused = false;
    if (!h.pausedClip.empty()) {
        const std::string clip = h.pausedClip;
        StartFade(handler, 0.5f, clip, h.pausedVolume, h.pausedTime, h.pausedLoop);
    } else {
        h.routine = 0;
    }
}

void AudioSystem::StartFade(int handler, float duration, const std::string& clip, float volume, float time, bool loop) {
    auto t = std::make_shared<Task>();
    t->kind = Task::Fade;
    t->handler = handler;
    t->duration = duration;
    t->clip = clip;
    t->volume = volume;
    t->time = time;
    t->loop = loop;
    handlers_[handler].routine = t->id = nextTask_++;  // a routine that is no longer the handler's was stopped
    Start(std::move(t));
}

// C# PauseAudioFadeHandler.cs:35-63
bool AudioSystem::StepFade(Task& t) {
    Handler& h = handlers_[t.handler];
    if (h.routine != t.id) return false;
    const SourceId id = t.handler == 0 ? kMusic1 : kMusic2;
    if (t.phase == 0) {
        h.isFading = true;
        h.pausedClip = src(id).clip;
        h.pausedVolume = src(id).volume;
        h.pausedLoop = src(id).loop;
        t.elapsed = 0.0f;
        t.phase = 1;
    }
    if (t.phase == 1) {
        if (t.elapsed < t.duration) {
            SetVolume(id, f32store(fx(h.pausedVolume) * fx(Mathf::Clamp01(f32store(fx(1.0f) - fx(t.elapsed) / fx(t.duration))))));
            t.elapsed = f32store(fx(t.elapsed) + fx(in_.unscaledDeltaTime));
            return true;
        }
        SetVolume(id, 0.0f);
        h.pausedTime = static_cast<float>(src(id).position);
        SetClip(id, t.clip);
        src(id).position = t.time;
        src(id).loop = t.loop;
        Play(id);
        t.elapsed = 0.0f;
        t.phase = 2;
    }
    if (t.elapsed < t.duration) {
        SetVolume(id, f32store(fx(t.volume) * fx(Mathf::Clamp01(f32store(fx(t.elapsed) / fx(t.duration))))));
        t.elapsed = f32store(fx(t.elapsed) + fx(in_.unscaledDeltaTime));
        return true;
    }
    SetVolume(id, t.volume);
    h.routine = 0;
    h.isFading = false;
    return false;
}

void AudioSystem::Start(std::shared_ptr<Task> t) {
    if (Step(*t)) tasks_.push_back(std::move(t));
}

bool AudioSystem::Step(Task& t) {
    switch (t.kind) {
        case Task::LevelLoaded: return StepLevelLoaded(t);
        case Task::WaitAndPlayLoop:
            if (t.phase == 0) {
                t.phase = 1;
                return true;
            }
            if (time_ < t.wake) return true;
            if (in_.loadedScene == kMainMenu || in_.loadedScene == kSettings) {
                SetClip(kMusic1, map_.menuAmbience);
                src(kMusic1).loop = true;
                Play(kMusic1);
            }
            return false;
        case Task::PlaySpaceCenter: return StepPlaySpaceCenter(t);
        case Task::PlayFlight: return StepPlayFlight(t);
        case Task::PlayList: return StepPlayList(t);
        case Task::Fade: return StepFade(t);
    }
    return false;
}

}  // namespace ksp::audio
