// WP-49: the game's music, ambience and interface sounds as state machines: MusicLogic (MusicLogic.cs), PauseAudioFadeHandler,
// AmbienceControl, AlarmClockScenarioAudio, VolumeNormalizer and the one-shot interface sounds. Engine independent: the caller says
// what the scene is doing (AudioInput, scene events) and reads the AudioSources back as plain state. Which clip belongs to which
// component field comes from the player's own game (ue5/Tools/extract_audio_map.py), never from code.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ksp/unity/animation_curve.hpp"

namespace ksp::audio {

struct ClipInfo {
    float length = 0.0f;  // AudioClip.length, seconds
    std::string file;     // "" = a clip of the game's Resources (the shell's GameAssets/sounds/<name>.wav)
};

struct SourceScene {  // the serialized AudioSource of an AmbienceControl field
    std::string clip;
    float volume = 1.0f, pitch = 1.0f;
};

// Ambience sources in AmbienceControl's field order (AmbienceControl.cs:5-13)
enum AmbienceSource { kEditorAmbience, kFlightHigh, kFlightLow, kAirspeed, kGForce, kAmbienceCount };

struct AudioMap {
    std::string menuTheme, menuAmbience, credits, trackingAmbience, spaceCenterAmbienceDay, spaceCenterAmbienceNight, vabAmbience,
        sphAmbience, astroComplexAmbience, researchComplexAmbience, missionControlAmbience, adminFacilityAmbience;
    std::vector<std::string> constructionPlaylist, spacePlaylist, missionBuilderPlayList;
    AnimationCurve dayVolumeCurve, nightVolumeCurve, flightLowAltitudeCurve, flightHighAltitudeCurve;
    double flightMusicSpaceAltitude = 70000.0;  // MusicLogic.cs:97
    float ambienceGain = 2.5f;                  // AmbienceControl.cs:27
    std::array<SourceScene, kAmbienceCount> ambience;
    std::map<std::string, std::string> cues;    // "EditorLogic.attachClip" -> clip
    std::map<std::string, ClipInfo> clips;
    std::vector<std::string> missing;           // what the extraction did not find

    // audio_map.json. Throws std::runtime_error when the file cannot be read or is not such a map.
    static AudioMap Load(const std::string& path);
    static AudioMap Parse(const std::string& json);
};

// What one frame of the game looks like to the sound components.
struct AudioInput {
    int loadedScene = 0;       // HighLogic.LoadedScene (GameScenes)
    int editorFacility = 0;    // EditorDriver.editorFacility: 1 VAB, 2 SPH
    float unscaledDeltaTime = 0.0f;
    float deltaTime = 0.0f;    // Time.deltaTime: 0 while paused, multiplied by physics warp
    bool warpAtMax = false;    // TimeWarp Mode HIGH at its last rate (MusicLogic.cs:391)
    double sunLocalTime = 0.5; // Sun.GetLocalTimeAtPosition of the space center, 0.5 without both (MusicLogic.cs:398)
    // flight music (MusicLogic.cs:452-484)
    bool hasVessel = false;    // FlightGlobals.ActiveVessel != null && state != DEAD
    bool homeBody = false;
    double altitude = 0.0;
    // AmbienceControl.Update (AmbienceControl.cs:143-192)
    bool flightReady = false;
    bool atmosphere = false;
    float cameraAltitude = 0.0f;
    double atmosphereDepth = 0.0, staticPressure = 0.0, seaLevelPressure = 101.325;
    bool vesselPacked = false;
    double srfSpeed = 0.0, geeForce = 1.0;
    bool mapEnabled = false;
    int32_t tickCount = 0;     // Environment.TickCount, the seed of `new KSPRandom()`
    float outputPeak = 0.0f;   // largest |sample| of the mixed output, 0 when the shell does not measure it (VolumeNormalizer.cs:29-32)
};

enum SourceId { kMusic1, kMusic2, kEditorSource, kFlightHighSource, kFlightLowSource, kAirspeedSource, kGForceSource, kAlarmSource,
                kSourceCount };

// A Unity AudioSource, as far as the sound components use it.
struct AudioSource {
    std::string clip;  // "" = null
    bool loop = false, playing = false, paused = false;
    float volume = 1.0f, pitch = 1.0f;
    double position = 0.0;  // AudioSource.time
    uint32_t plays = 0;     // Play() calls that started the clip
    bool isPlaying() const { return playing && !paused; }
};

struct OneShot {
    std::string cue, clip;
    float volume = 1.0f, pitch = 1.0f;
};

struct Volumes {
    float master, ship, ambience, music, ui, voice;
};

class AudioSystem {
public:
    explicit AudioSystem(AudioMap map);

    const AudioMap& map() const { return map_; }
    const AudioSource& source(SourceId id) const { return sources_[static_cast<size_t>(id)]; }
    float listenerVolume() const { return listener_; }  // AudioListener.volume
    bool muted() const { return muted_; }               // AudioMuter.source.mute

    // one frame: the sources play on, the components' Update, then the coroutines
    void Update(const AudioInput& in);

    // GameEvents and Unity's scene loading
    void OnSceneLoadRequested(int scene);
    void OnSceneSwitchRequested(int from, int to);
    void OnSceneLoaded(int scene);
    void OnGamePause();
    void OnGameUnpause();
    void OnSettingsApplied();
    void HandleEditorSwitch(int facility);
    // a facility screen of the space center: 0 AC, 1 R&D, 2 MC, 3 Admin (MusicLogic.AdditionalThemes); -1 = closed
    void SetFacility(int theme);
    bool facilityOpen() const { return facility_ >= 0; }

    // AudioFXSettings.ApplySettings (AudioFXSettings.cs:117-134), with the OnGameSettingsApplied the settings screen fires after it
    void ApplyVolumes(const Volumes& v);
    static Volumes CurrentVolumes();

    // interface sounds. False when the map has no clip of that name (nothing is played).
    bool Cue(const std::string& name);
    // AlarmClockScenarioAudio.PlaySound / Stop; `length` is the clip's, `file` what the shell reads
    bool PlayAlarm(const std::string& soundName, float length, const std::string& file, int repeats);
    void StopAlarm();
    bool alarmPlaying() const { return alarmPlaying_; }
    const std::string& alarmFile() const { return alarmFile_; }

    // the one-shot sounds since the last call
    std::vector<OneShot> TakeOneShots();

private:
    struct Task;
    struct Fade;

    AudioSource& src(SourceId id) { return sources_[static_cast<size_t>(id)]; }
    float Length(const std::string& clip) const;
    void Advance(float dt);
    void SetClip(SourceId id, const std::string& clip);
    void Play(SourceId id);
    void Stop(SourceId id);
    void Pause(SourceId id);
    void SetVolume(SourceId id, float v);
    void SetPitch(SourceId id, float v);

    // MusicLogic
    void SetMusicVolume(float v1, float v2);
    void GetSettings();
    void PlayTheme(SourceId id, const std::string& clip);
    void PlayAmbienceLoop(SourceId id, const std::string& clip, bool randomize);
    void MenuMusic();
    void SpaceCenterMusic();
    void ConstructionMusic(int facility);
    void PlayEditorAmbience(int facility);
    void FlightSpaceMusic();
    void ResetConstValues();
    void Start(std::unique_ptr<Task> t);
    bool Step(Task& t);  // false = finished
    bool StepLevelLoaded(Task& t);
    bool StepPlaySpaceCenter(Task& t);
    bool StepPlayFlight(Task& t);
    bool StepPlayList(Task& t);
    bool StepFade(Task& t);

    // PauseAudioFadeHandler (one per music source)
    void PauseWithFade(int handler, float duration, const std::string& clip, float volume, float time, bool loop);
    void UnpauseWithFade(int handler);
    void StartFade(int handler, float duration, const std::string& clip, float volume, float time, bool loop);

    // AmbienceControl
    void FlightAmbienceGo();
    void FlightAmbienceStop();
    void EditorAmbienceGo();
    void UpdateAmbience();
    void UpdateNormalizer();
    void UpdateAlarm();

    AudioMap map_;
    std::array<AudioSource, kSourceCount> sources_;
    std::vector<OneShot> oneShots_;
    std::vector<std::shared_ptr<Task>> tasks_;
    AudioInput in_;
    double time_ = 0.0;  // Time.time

    // MusicLogic fields (MusicLogic.cs:75-95)
    float setVolume_[2] = {1.0f, 1.0f};
    bool menuThemePlayedOnce_ = false, backFromSettings_ = false, constructionThemeFirstTime_ = false, playList_ = false;
    bool playingBeforePause_[2] = {false, false};
    bool gamePaused_ = false;
    int currentScene_ = 2;  // GameScenes.MAINMENU

    // PauseAudioFadeHandler
    struct Handler {
        std::string pausedClip;
        float pausedVolume = 0.0f, pausedTime = 0.0f;
        bool pausedLoop = false, isPaused = false, isFading = false;
        uint32_t routine = 0;  // 0 = none
    } handlers_[2];
    uint32_t nextTask_ = 1;

    int facility_ = -1;
    bool muted_ = false;
    float listener_ = 1.0f;

    // AlarmClockScenarioAudio fields
    bool alarmPlaying_ = false;
    int repeatCounter_ = 0, repeatLimit_ = 0;
    float alarmLength_ = 0.0f;
    std::string alarmFile_;
};

}  // namespace ksp::audio
