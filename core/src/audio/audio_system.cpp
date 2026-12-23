// WP-49: the AudioSources, the alarm sound (AlarmClockScenarioAudio.cs), the output normalizer (VolumeNormalizer.cs), the interface
// sounds and the volume settings (AudioFXSettings.cs).
#include <algorithm>
#include <cmath>

#include "audio_task.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::audio {

AudioSystem::AudioSystem(AudioMap map) : map_(std::move(map)) {
    for (int i = 0; i < kAmbienceCount; ++i) {
        AudioSource& s = sources_[static_cast<size_t>(kEditorSource + i)];
        s.clip = map_.ambience[static_cast<size_t>(i)].clip;
        s.volume = map_.ambience[static_cast<size_t>(i)].volume;
        s.pitch = map_.ambience[static_cast<size_t>(i)].pitch;
    }
    listener_ = GameSettings::MASTER_VOLUME;  // GameSettings.cs:2022
}

float AudioSystem::Length(const std::string& clip) const {
    const auto it = map_.clips.find(clip);
    return it == map_.clips.end() ? 0.0f : it->second.length;
}

void AudioSystem::Advance(float dt) {
    for (size_t i = 0; i < sources_.size(); ++i) {
        AudioSource& s = sources_[i];
        if (!s.isPlaying()) continue;
        const double length = i == kAlarmSource ? alarmLength_ : Length(s.clip);
        s.position += static_cast<double>(dt) * std::fabs(static_cast<double>(s.pitch));
        if (s.position < length) continue;
        if (s.loop && length > 0.0) {
            s.position = std::fmod(s.position, length);  // std-math-ok (fmod is exact)
        } else {
            s.playing = false;
            s.position = 0.0;
        }
    }
}

void AudioSystem::SetClip(SourceId id, const std::string& clip) {
    AudioSource& s = src(id);
    if (s.clip == clip) return;
    s.clip = clip;
    Stop(id);
}

void AudioSystem::Play(SourceId id) {
    AudioSource& s = src(id);
    if (s.clip.empty()) return;
    if (s.paused) {
        s.paused = false;
        return;
    }
    s.playing = true;
    ++s.plays;
}

void AudioSystem::Stop(SourceId id) {
    AudioSource& s = src(id);
    s.playing = s.paused = false;
    s.position = 0.0;
}

void AudioSystem::Pause(SourceId id) {
    if (src(id).playing) src(id).paused = true;
}

void AudioSystem::SetVolume(SourceId id, float v) { src(id).volume = Mathf::Clamp01(v); }
void AudioSystem::SetPitch(SourceId id, float v) { src(id).pitch = std::clamp(v, -3.0f, 3.0f); }

void AudioSystem::Update(const AudioInput& in) {
    in_ = in;
    time_ += static_cast<double>(in.deltaTime);
    Advance(in.unscaledDeltaTime);
    UpdateAmbience();
    UpdateNormalizer();
    UpdateAlarm();
    // the coroutines started before this frame; one started while they run has had its first step
    const size_t count = tasks_.size();
    std::vector<size_t> done;
    for (size_t i = 0; i < count; ++i) {
        const std::shared_ptr<Task> t = tasks_[i];  // Step may grow the list
        if (!Step(*t)) done.push_back(i);
    }
    for (size_t i = done.size(); i-- > 0;) tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(done[i]));
}

// C# VolumeNormalizer.cs:20-48 (component defaults threshold 1, sharpness 8; the field keeps the last setting it was given)
void AudioSystem::UpdateNormalizer() {
    float target = GameSettings::MASTER_VOLUME;
    if (GameSettings::SOUND_NORMALIZER_ENABLED) {
        const float threshold = GameSettings::SOUND_NORMALIZER_THRESHOLD;
        sharpness_ = GameSettings::SOUND_NORMALIZER_RESPONSIVENESS;
        const float level = std::fabs(in_.outputPeak);
        const float volume = level > threshold ? f32store(fx(threshold) / fx(level)) : 1.0f;
        target = f32store(fx(volume) * fx(GameSettings::MASTER_VOLUME));
    }
    listener_ = Mathf::Clamp01(Mathf::Lerp(listener_, target, f32store(fx(sharpness_) * fx(in_.deltaTime))));
}

// C# AlarmClockScenarioAudio.cs:145-168
bool AudioSystem::PlayAlarm(const std::string& soundName, float length, const std::string& file, int repeats) {
    if (soundName.empty() || !(length > 0.0f)) return false;  // "unable to find sound"
    Stop(kAlarmSource);
    AudioSource& s = src(kAlarmSource);
    s.clip = soundName.find('/') != std::string::npos ? soundName : "Squad/Alarms/Sounds/" + soundName;  // :208
    alarmFile_ = file;
    alarmLength_ = length;
    s.loop = false;
    SetVolume(kAlarmSource, GameSettings::UI_VOLUME);
    repeatCounter_ = 0;
    repeatLimit_ = repeats;
    alarmPlaying_ = true;
    Play(kAlarmSource);
    return true;
}

// C# AlarmClockScenarioAudio.cs:170-178
void AudioSystem::StopAlarm() {
    Stop(kAlarmSource);
    alarmPlaying_ = false;
}

// C# AlarmClockScenarioAudio.cs:189-206
void AudioSystem::UpdateAlarm() {
    if (src(kAlarmSource).isPlaying() || !alarmPlaying_) return;
    if (++repeatCounter_ < repeatLimit_) {
        Play(kAlarmSource);
        return;
    }
    alarmPlaying_ = false;
}

// `name` is a KSPCORE_EVENT_SOUND_CUE text: the clip field, with or without its component ("nextStageClip",
// "EditorLogic.attachClip"). The sources that play them: EditorLogic.cs:550 and UIPartActionControllerInventory.cs:493 set UI_VOLUME, the stage list's
// (StageManager.cs:1263-1273) keeps the scene's 1. KSP's buttons are silent: "KspUi.click" is ours.
bool AudioSystem::Cue(const std::string& name) {
    const std::string wanted = name == "KspUi.click" ? std::string("EditorLogic.partGrabClip") : name;
    auto it = map_.cues.find(wanted);
    if (it == map_.cues.end() && wanted.find('.') == std::string::npos) {
        for (it = map_.cues.begin(); it != map_.cues.end(); ++it)
            if (it->first.substr(it->first.find('.') + 1) == wanted) break;
    }
    if (it == map_.cues.end()) return false;
    const bool stage = it->first.rfind("StageManager.", 0) == 0;
    oneShots_.push_back({name == "KspUi.click" ? name : it->first, it->second,
                         Mathf::Clamp01(stage ? 1.0f : GameSettings::UI_VOLUME), 1.0f});
    return true;
}

std::vector<OneShot> AudioSystem::TakeOneShots() {
    std::vector<OneShot> out;
    out.swap(oneShots_);
    return out;
}

Volumes AudioSystem::CurrentVolumes() {
    return {GameSettings::MASTER_VOLUME, GameSettings::SHIP_VOLUME, GameSettings::AMBIENCE_VOLUME, GameSettings::MUSIC_VOLUME,
            GameSettings::UI_VOLUME, GameSettings::VOICE_VOLUME};
}

// C# AudioFXSettings.cs:117-134, then SettingsScreen.cs:473
void AudioSystem::ApplyVolumes(const Volumes& v) {
    GameSettings::MASTER_VOLUME = v.master;
    GameSettings::SHIP_VOLUME = v.ship;
    GameSettings::AMBIENCE_VOLUME = v.ambience;
    GameSettings::MUSIC_VOLUME = v.music;
    GameSettings::UI_VOLUME = v.ui;
    GameSettings::VOICE_VOLUME = v.voice;
    listener_ = Mathf::Clamp01(v.master);
    SetMusicVolume(v.music, v.music);
    GameEvents::OnGameSettingsApplied.Fire();
    GetSettings();  // MusicLogic.cs:120 (the host subscribes too: harmless twice)
}

}  // namespace ksp::audio
