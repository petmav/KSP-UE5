// WP-49b: runs a script of game events and frames through ksp::audio::AudioSystem and prints every source's state after every
// frame. tools/wp49b/audio_reference.py, written from the C# on its own, runs the same script and compares.
//   audio_trace <audio_map.json> <script.txt>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "ksp/audio/audio_system.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/unity/random.hpp"

int main(int argc, char** argv) {
    using namespace ksp::audio;
    if (argc != 3) return 2;
    ksp::UnityRandom::Global().InitState(1234);
    ksp::GameSettings::MASTER_VOLUME = 0.8f;
    ksp::GameSettings::SHIP_VOLUME = 0.6f;
    ksp::GameSettings::AMBIENCE_VOLUME = 0.5f;
    ksp::GameSettings::MUSIC_VOLUME = 0.4f;
    ksp::GameSettings::UI_VOLUME = 0.7f;
    ksp::GameSettings::VOICE_VOLUME = 0.3f;
    ksp::GameSettings::SOUND_NORMALIZER_ENABLED = false;
    AudioSystem audio(AudioMap::Load(argv[1]));
    AudioInput in;
    std::ifstream script(argv[2]);
    if (!script) return 2;
    std::string line;
    int frame = 0;
    while (std::getline(script, line)) {
        std::istringstream s(line);
        std::string op;
        if (!(s >> op) || op[0] == '#') continue;
        if (op == "in") {
            std::string key;
            double v = 0.0;
            s >> key >> v;
            const bool b = v != 0.0;
            const float f = static_cast<float>(v);
            const int i = static_cast<int>(v);
            if (key == "scene") in.loadedScene = i;
            else if (key == "facility") in.editorFacility = i;
            else if (key == "udt") in.unscaledDeltaTime = f;
            else if (key == "dt") in.deltaTime = f;
            else if (key == "warp") in.warpAtMax = b;
            else if (key == "localtime") in.sunLocalTime = v;
            else if (key == "vessel") in.hasVessel = b;
            else if (key == "home") in.homeBody = b;
            else if (key == "altitude") in.altitude = v;
            else if (key == "ready") in.flightReady = b;
            else if (key == "atmosphere") in.atmosphere = b;
            else if (key == "camalt") in.cameraAltitude = f;
            else if (key == "depth") in.atmosphereDepth = v;
            else if (key == "pressure") in.staticPressure = v;
            else if (key == "packed") in.vesselPacked = b;
            else if (key == "srf") in.srfSpeed = v;
            else if (key == "gee") in.geeForce = v;
            else if (key == "map") in.mapEnabled = b;
            else if (key == "tick") in.tickCount = i;
            else if (key == "peak") in.outputPeak = f;
            else if (key == "normalizer") ksp::GameSettings::SOUND_NORMALIZER_ENABLED = b;
            else if (key == "threshold") ksp::GameSettings::SOUND_NORMALIZER_THRESHOLD = f;
            else if (key == "response") ksp::GameSettings::SOUND_NORMALIZER_RESPONSIVENESS = f;
            else return std::fprintf(stderr, "unknown input %s\n", key.c_str()), 2;
        } else if (op == "request") {
            int scene = 0;
            s >> scene;
            audio.OnSceneLoadRequested(scene);
        } else if (op == "switch") {
            int from = 0, to = 0;
            s >> from >> to;
            audio.OnSceneSwitchRequested(from, to);
        } else if (op == "loaded") {
            int scene = 0;
            s >> scene;
            audio.OnSceneLoaded(scene);
        } else if (op == "pause") {
            audio.OnGamePause();
        } else if (op == "unpause") {
            audio.OnGameUnpause();
        } else if (op == "volumes") {
            Volumes v{};
            s >> v.master >> v.ship >> v.ambience >> v.music >> v.ui >> v.voice;
            audio.ApplyVolumes(v);
        } else if (op == "facility") {
            int theme = 0;
            s >> theme;
            audio.SetFacility(theme);
        } else if (op == "editorswitch") {
            int f = 0;
            s >> f;
            audio.HandleEditorSwitch(f);
        } else if (op == "cue") {
            std::string name;
            s >> name;
            std::printf("C %d %d\n", frame, audio.Cue(name) ? 1 : 0);
        } else if (op == "alarm") {
            std::string name;
            float length = 0.0f;
            int repeats = 0;
            s >> name >> length >> repeats;
            audio.PlayAlarm(name, length, name + ".ogg", repeats);
        } else if (op == "stopalarm") {
            audio.StopAlarm();
        } else if (op == "frames") {
            int n = 0;
            s >> n;
            for (int k = 0; k < n; ++k, ++frame) {
                audio.Update(in);
                std::printf("F %d %.9g %d %d\n", frame, audio.listenerVolume(), audio.muted() ? 1 : 0, audio.alarmPlaying() ? 1 : 0);
                for (int i = 0; i < kSourceCount; ++i) {
                    const AudioSource& a = audio.source(static_cast<SourceId>(i));
                    std::printf("S %d %d %s %d %d %d %.9g %.9g %.12g %u\n", frame, i, a.clip.empty() ? "-" : a.clip.c_str(), a.playing,
                                a.paused, a.loop, a.volume, a.pitch, a.position, a.plays);
                }
                for (const OneShot& o : audio.TakeOneShots())
                    std::printf("O %d %s %s %.9g\n", frame, o.cue.c_str(), o.clip.c_str(), o.volume);
            }
        } else {
            return std::fprintf(stderr, "unknown op %s\n", op.c_str()), 2;
        }
    }
    return 0;
}
