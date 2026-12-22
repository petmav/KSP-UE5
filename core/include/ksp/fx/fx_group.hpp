// WP-UE-16a: FXGroup.cs, the legacy per-part effect group (the particle systems / lights / sound a part cfg's `fx_*` and `sound_*` lines put
// into a named group; the old ModuleEngines / ModuleRCS / decouplers / parachutes drive groups by name).
//
// The Unity objects the group drives (ParticleSystem, Light, AudioSource) are plain state structs here: FXParticleSystem keeps the
// initial `main.startSize` / `main.startLifetime` constants (what FXGroup.begin reads) and the values SetPower writes back; FXLight the
// intensity; the AudioSource is an AudioSourceState (possibly shared with the part, `audio` is a pointer). The volume fade coroutine
// (setActiveWithAudioFade) runs through StepFade(): called once when the coroutine starts and then by Update() every frame.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/fx/effects.hpp"
#include "ksp/unity/quaternion.hpp"

namespace ksp {

// WP-UE-16c: what a particle system and a light of a `fx_*` prefab have in common: the GameObject. One object per `fx_*` line (PartLoader.cs:826),
// shared by every group the line names. Position / rotation / scale are the object's local values under its parent: the part transform, the
// thrust transform AutoPlaceFXGroup / ModuleRCS.SetupFX put it under (`parentTransform`, `parentIndex`), or nothing (`detached`: a clone
// Instantiate left at the scene root). A child object of a prefab hangs under the prefab's root object (`holder`) until it is cloned or moved.
struct FXObject {
    uint32_t id = 0;       // stable: assigned when the object is instantiated
    std::string prefab;    // Resources "Effects/<prefab>"
    std::string path;      // child names from the prefab's root object, "" = the root object
    bool resolved = true;  // false: the prefab's data is not available (no value of it is meaningful)
    Vector3f position{};
    Quaternionf rotation = Quaternionf::identity();
    Vector3f scale{1.0f, 1.0f, 1.0f};
    bool hasHolder = false;
    Vector3f holderPosition{};
    Quaternionf holderRotation = Quaternionf::identity();
    Vector3f holderScale{1.0f, 1.0f, 1.0f};
    bool keepPos = false;    // the name carries "(Keep Pos)"
    bool detached = false;   // no parent: not on the part
    bool placed = false;     // moved under a thrust transform
    bool destroyed = false;  // Object.Destroy (SetupFXGroups' originals)
    std::string parentTransform;
    int parentIndex = -1;
    float power = 0.0f;      // of the group whose SetPower / SetPowerLatch last wrote the object
};
struct FXParticleSystem : FXObject {
    bool playing = false;
    // main.startSize / main.startLifetime as MinMaxCurve constants (constantMin / constantMax); `mode` is TwoConstants after SetPower
    float startSizeMin = 0.0f, startSizeMax = 0.0f, startLifetimeMin = 0.0f, startLifetimeMax = 0.0f;
    bool twoConstants = false;
    int playCount = 0;  // Play() calls (Burst / setActive)
    bool sizesWritten = false;  // SetPower / SetPowerLatch have written startSize / startLifetime
};
struct FXLight : FXObject {
    bool enabled = true;
    float intensity = 1.0f;
};

// The published state of a group
struct FXGroupState {
    std::string name;
    bool valid = false, active = false, activeLatch = false, clampVisualPower = false;
    float power = 0.0f, powerVariation = 0.0f, minVisualPower = 0.0f, maxVisualPower = 1.0f;
    std::vector<FXParticleSystem> emitters;
    std::vector<FXLight> lights;
    std::string sfx;
    bool hasAudio = false;
    AudioSourceState audio;
    int oneShots = 0;  // AudioSource.PlayOneShot(sfx) calls (Burst)
};

// Seams of the legacy group construction (PartLoader.cs:826 `fx_*` lines instantiate Resources "Effects/<name>" prefabs)
struct FXGroupEnvironment {
    // the ParticleSystems / Lights a `fx_*` line adds from the prefab `Effects/<fxName>` (PartLoader.cs:826: the root object's ParticleSystem,
    // else the children's, else the root object's Light). Unset: one unresolved ParticleSystem.
    static inline std::function<std::vector<FXParticleSystem>(const std::string& fxName)> fxPrefabParticleSystems;
    static inline std::function<std::vector<FXLight>(const std::string& fxName)> fxPrefabLights;
    // UnityEngine.Random.Range(min, max) of `audio.time = Random.Range(0f, audio.clip.length)` (unset: the global UnityRandom)
    static inline std::function<float(float, float)> randomRange;
    static inline uint32_t nextObjectId = 1;
};

// FXGroup.cs:8
class FXGroup {
public:
    std::vector<std::shared_ptr<FXParticleSystem>> fxEmittersNewSystem;  // :10
    std::vector<std::shared_ptr<FXLight>> lights;                        // :12
    std::string sfx;                                    // :14 (AudioClip name, empty = null)
    AudioSourceState* audio = nullptr;                  // :16 (null = no AudioSource)
    std::string name;                                   // :34
    bool clampVisualPower = false;                      // :44
    float powerVariation = 0.0f;                        // :54
    bool activeLatch = false;                           // :56
    EffectList* eventSink = nullptr;                    // the part's EffectList (Burst records an event there)
    static inline float unscaledTime = 0.0f;            // Time.unscaledTime (the host sets it per frame)

    // tests: observes the OUTERMOST call a module makes on a group (op: "active", "fade", "power", "powerLatch", "latch", "unlatch",
    // "burst", "visualMinMax"; a, b its float arguments)
    static inline std::function<void(FXGroup&, const char* op, float a, float b)> callHook;

    explicit FXGroup(const std::string& groupID);       // :91
    bool isValid() const { return valid_; }             // :49
    float minVisualPower() const { return minVisualPower_; }  // :60
    void minVisualPower(float v) { minVisualPower_ = v; clampVisualPower = true; }
    float maxVisualPower() const { return maxVisualPower_; }  // :70
    void maxVisualPower(float v) { maxVisualPower_ = v; clampVisualPower = true; }
    bool Active() const { return active_; }             // :77
    float Power() const { return power_; }              // :82
    void Power(float v) { SetPower(v); }

    void begin(AudioSourceState* audioRef);             // :98
    void setActive(bool value);                         // :133
    void setActiveWithAudioFade(bool value, float audioFadeLength);  // :173
    void Burst();                                       // :240
    void SetVisualMinMax(float min, float max);         // :255
    void SetLatch(bool latch);                          // :262
    void SetPower(float pwr);                           // :271
    void SetPowerLatch(float pwr);                      // :310
    void Unlatch();                                     // :354
    void Update();                                      // the coroutine's per-frame step (VolumeFade)
    FXGroupState Snapshot() const;
    int oneShots() const { return oneShots_; }

private:
    bool valid_ = false;
    float minVisualPower_ = 0.0f;
    float maxVisualPower_ = 1.0f;
    bool active_ = false;
    float power_ = 0.0f;
    std::vector<float> initSizeValuesNewSystem_, initLifeValuesNewSystem_, initLightValues_, initSizeValuesNewSystemVariation_, initLifeValuesNewSystemVariation_;
    int oneShots_ = 0;
    static inline int callDepth_ = 0;
    struct Call {  // RAII: reports the outermost call to callHook
        Call(FXGroup& g, const char* op, float a = 0.0f, float b = 0.0f) {
            if (callDepth_++ == 0 && callHook) callHook(g, op, a, b);
        }
        ~Call() { --callDepth_; }
        Call(const Call&) = delete;
        Call& operator=(const Call&) = delete;
    };
    struct Fade {
        bool running = false;
        float startTime = 0.0f, startVolume = 0.0f, endVolume = 0.0f, fadeLength = 0.0f;
    } fade_;
    void StartFade(float endVolume, float fadeLength);  // VolumeFade (:222)
    void StepFade();
};

}  // namespace ksp
