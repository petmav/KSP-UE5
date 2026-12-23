// WP-49b: see include/ksp/host/audio_host.hpp.
#include "ksp/host/audio_host.hpp"

#include <cmath>

#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_frame.h"

namespace ksp::host {

namespace {

// C# Sun.cs:280-302 (GetLocalTimeAtPosition of the space center, MusicLogic.cs:398) for the body's equatorial plane, from the orbit
// and the rotation period: the space center scene keeps no body transforms. 0.5 = noon, 0 and 1 = midnight.
double SpaceCenterLocalTime() {
    if (Planetarium::fetch == nullptr || Planetarium::fetch->Home == nullptr) return 0.5;  // without SpaceCenter.Instance
    const CelestialBody& home = *Planetarium::fetch->Home;
    if (home.rotationPeriod == 0.0) return 0.5;
    const Orbit* orbit = BodyOrbit(&home);
    if (orbit == nullptr) return 0.5;
    const PQSCityPrefab* ksc = nullptr;
    for (const PQSCityPrefab& p : StockPQSCities())
        if (std::string(p.bodyName) == "Kerbin" && std::string(p.name) == "KSC") ksc = &p;
    if (ksc == nullptr) return 0.5;
    const double ut = Planetarium::fetch->time;
    const Vector3d fromHome = orbit->getRelativePositionAtUT(ut);  // z up: the Sun lies opposite
    const double sun = dotnet::Math::Atan2(-fromHome.y, -fromHome.x);
    const double longitude = dotnet::Math::Atan2(static_cast<double>(ksc->repositionRadial[2]), static_cast<double>(ksc->repositionRadial[0]));
    constexpr double kDeg = 3.141592653589793 / 180.0;
    const double rotation = std::fmod(home.initialRotation + 360.0 * ut / home.rotationPeriod, 360.0) * kDeg;  // std-math-ok (exact)
    const double turns = (longitude + rotation - sun) / (2.0 * 3.141592653589793) + 0.5;
    return turns - std::floor(turns);  // std-math-ok (exact)
}

// C# AmbienceControl.cs:147-159 and MusicLogic.cs:452-484: what the two read of the flight
void ReadFlight(GameHost& game, audio::AudioInput& in) {
    in.flightReady = FlightGlobals::ready;
    Vessel* v = FlightGlobals::ActiveVessel;
    if (v == nullptr) {
        in.flightReady = false;
        return;
    }
    in.hasVessel = v->state != Vessel::State::DEAD;
    if (v->orbitDriver != nullptr && v->orbitDriver->orbit != nullptr) in.homeBody = v->mainBody()->isHomeWorld;
    in.altitude = v->altitude;
    in.vesselPacked = v->packed;
    in.srfSpeed = v->srfSpeed;
    in.geeForce = v->geeForce;
    in.mapEnabled = game.Snapshot().camera.map_valid != 0;
    const CelestialBody* body = FlightGlobals::currentMainBody;
    if (body == nullptr || FlightCamera::fetch == nullptr || Planetarium::fetch == nullptr || Planetarium::fetch->Home == nullptr) {
        in.flightReady = false;
        return;
    }
    in.atmosphere = body->atmosphere;
    in.atmosphereDepth = body->atmosphereDepth;
    in.seaLevelPressure = Planetarium::fetch->Home->atmospherePressureSeaLevel;
    if (in.atmosphere) {
        const double altitude = body->GetAltitude(Vector3d(FlightCamera::fetch->GetCameraTransform().position()));
        in.cameraAltitude = static_cast<float>(altitude);
        in.staticPressure = altitude >= body->atmosphereDepth ? 0.0 : body->GetPressure(altitude);
    }
}

}  // namespace

AudioHost::AudioHost(audio::AudioMap map) : audio_(std::move(map)) {
    GameEvents::onGamePause.Add(this, &AudioHost::OnPause);
    GameEvents::onGameUnpause.Add(this, &AudioHost::OnUnpause);
    GameEvents::OnGameSettingsApplied.Add(this, &AudioHost::OnSettingsApplied);
    GameEvents::onGameSceneLoadRequested.Add(this, &AudioHost::OnSceneLoad);
    view_.struct_size = sizeof(kspcore_audio_view);
}

AudioHost::~AudioHost() {
    GameEvents::onGamePause.Remove(this, &AudioHost::OnPause);
    GameEvents::onGameUnpause.Remove(this, &AudioHost::OnUnpause);
    GameEvents::OnGameSettingsApplied.Remove(this, &AudioHost::OnSettingsApplied);
    GameEvents::onGameSceneLoadRequested.Remove(this, &AudioHost::OnSceneLoad);
}

void AudioHost::Update(GameHost* game, const kspcore_audio_frame& frame) {
    const int scene = frame.scene >= 0 ? frame.scene : (game != nullptr ? game->CurrentScene() : -1);
    audio::AudioInput in;
    in.unscaledDeltaTime = frame.unscaled_delta_time;
    in.deltaTime = frame.unscaled_delta_time * Time::timeScale;
    milliseconds_ += 1000.0 * static_cast<double>(frame.unscaled_delta_time);
    // WP-FIX-11: the tick count runs from the host's start only for a repeatable run (GameConfig.guidSeed), else every session would seek
    // the music to the same places. In the game it is the time since the system started:
    const bool repeatable = GameProcess::Config().guidSeed != 0;
    // C#: KSPRandom() is this(Environment.TickCount), line 21 of KSPRandom.cs
    in.tickCount = repeatable ? static_cast<int32_t>(milliseconds_) : SaveEnvironment::Current().TickCount();
    in.outputPeak = frame.output_peak;
    in.editorFacility = frame.editor_facility;
    in.loadedScene = scene >= 0 ? scene : scene_;

    if (scene >= 0 && (scene != scene_ || reload_)) {
        if (scene_ >= 0) audio_.OnSceneSwitchRequested(scene_, scene);
        audio_.OnSceneLoadRequested(scene);
        audio_.OnSceneLoaded(scene);
        scene_ = scene;
        reload_ = false;
    } else if (scene_ == 6 && editorFacility_ != 0 && frame.editor_facility != 0 && frame.editor_facility != editorFacility_) {
        audio_.HandleEditorSwitch(frame.editor_facility);
    }
    editorFacility_ = frame.editor_facility;

    if (game != nullptr && frame.scene < 0) {
        if (scene == 7) ReadFlight(*game, in);
        const kspcore_snapshot_view& s = game->Snapshot();
        for (uint32_t i = 0; i < s.event_count; ++i) {
            const kspcore_event& e = s.events[i];
            if (e.kind == KSPCORE_EVENT_SOUND_CUE && e.text != nullptr) audio_.Cue(e.text);
        }
    }
    if (in.loadedScene == 5) {
        in.sunLocalTime = SpaceCenterLocalTime();
        const TimeWarp* warp = TimeWarp::fetch;
        in.warpAtMax = warp != nullptr && warp->Mode == TimeWarp::Modes::HIGH &&
                       warp->current_rate_index == static_cast<int>(warp->warpRates.size()) - 1;
    }
    audio_.Update(in);
    shots_ = audio_.TakeOneShots();
}

const kspcore_audio_view& AudioHost::View() {
    names_.clear();
    auto keep = [this](const std::string& s) { return names_.emplace_back(s).c_str(); };
    static_assert(static_cast<int>(audio::kSourceCount) == KSPCORE_AUDIO_SOURCES);
    for (int i = 0; i < KSPCORE_AUDIO_SOURCES; ++i) {
        const audio::AudioSource& s = audio_.source(static_cast<audio::SourceId>(i));
        kspcore_audio_source& out = view_.sources[i];
        out.clip = keep(s.clip);
        out.file = keep(i == KSPCORE_AUDIO_SOURCE_ALARM ? audio_.alarmFile() : std::string());
        out.playing = s.playing ? 1 : 0;
        out.paused = s.paused ? 1 : 0;
        out.loop = s.loop ? 1 : 0;
        out.volume = s.volume;
        out.pitch = s.pitch;
        out.position = s.position;
        out.plays = s.plays;
    }
    shotViews_.clear();
    for (const audio::OneShot& o : shots_) shotViews_.push_back({keep(o.cue), keep(o.clip), o.volume, o.pitch});
    view_.one_shots = shotViews_.empty() ? nullptr : shotViews_.data();
    view_.one_shot_count = static_cast<uint32_t>(shotViews_.size());
    view_.listener_volume = audio_.listenerVolume();
    view_.muted = audio_.muted() ? 1 : 0;
    view_.alarm_playing = audio_.alarmPlaying() ? 1 : 0;
    return view_;
}

}  // namespace ksp::host
