// WP-49: AmbienceControl (AmbienceControl.cs): the wind, airspeed and g-force noise of a flight and the editor's hangar loop.
#include <cmath>

#include "ksp/audio/audio_system.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::audio {

// C# AmbienceControl.cs:100-125
void AudioSystem::FlightAmbienceGo() {
    for (SourceId id : {kFlightLowSource, kFlightHighSource, kAirspeedSource, kGForceSource}) {
        src(id).loop = true;
        SetVolume(id, 0.0f);
        Play(id);
    }
}

// C# AmbienceControl.cs:127-145
void AudioSystem::FlightAmbienceStop() {
    for (SourceId id : {kFlightHighSource, kFlightLowSource, kAirspeedSource, kGForceSource}) Stop(id);
}

// C# AmbienceControl.cs:84-91
void AudioSystem::EditorAmbienceGo() {
    src(kEditorSource).loop = true;
    Play(kEditorSource);
}

// C# AmbienceControl.cs:69-82 (onGameSceneSwitchRequested)
void AudioSystem::OnSceneSwitchRequested(int from, int to) {
    (void)to;
    if (from == 7) FlightAmbienceStop();
    else if (from == 6) Stop(kEditorSource);
}

// C# AmbienceControl.cs:147-206
void AudioSystem::UpdateAmbience() {
    if (!in_.flightReady) return;
    if (!in_.atmosphere) {
        for (SourceId id : {kAirspeedSource, kFlightLowSource, kFlightHighSource, kGForceSource}) SetVolume(id, 0.0f);
        return;
    }
    const float camAlt = f32store(static_cast<double>(in_.cameraAltitude) / in_.atmosphereDepth);
    const float stPatm = f32store(in_.staticPressure / in_.seaLevelPressure);
    const float setting = in_.mapEnabled ? 0.0f : GameSettings::AMBIENCE_VOLUME;
    const float srf = static_cast<float>(in_.srfSpeed);
    // the C# assigns, then multiplies: AudioSource.volume clamps each time
    auto apply = [&](SourceId id, float value) {
        SetVolume(id, value);
        SetVolume(id, f32store(fx(src(id).volume) * fx(setting)));
    };
    if (!in_.vesselPacked) {
        SetPitch(kAirspeedSource, f32store(fx(0.3f) + fx(Mathf::Min(f32store(fx(srf) / fx(250.0f)), 2.0f))));
        apply(kAirspeedSource, f32store(fx(Mathf::Max(0.1f, Mathf::Min(f32store(fx(srf) / fx(150.0f)), 3.0f))) * fx(stPatm)));
    } else {
        SetVolume(kAirspeedSource, 0.0f);
    }
    apply(kFlightLowSource, f32store(fx(map_.flightLowAltitudeCurve.Evaluate(camAlt)) * fx(stPatm) * fx(map_.ambienceGain)));
    apply(kFlightHighSource, f32store(fx(map_.flightHighAltitudeCurve.Evaluate(camAlt)) * fx(stPatm) * fx(map_.ambienceGain)));
    if (!in_.vesselPacked) {
        const float g = std::fabs(f32store(fx(static_cast<float>(in_.geeForce)) - fx(1.0f)));
        const float shape = Mathf::Lerp(0.0f, 1.0f, Mathf::Pow(f32store(fx(g) / fx(10.0f)), 2.0f));
        apply(kGForceSource, f32store(fx(shape) * fx(stPatm) * fx(map_.ambienceGain)));
    } else {
        SetVolume(kGForceSource, 0.0f);
    }
}

}  // namespace ksp::audio
