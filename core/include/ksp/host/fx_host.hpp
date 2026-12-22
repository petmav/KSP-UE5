// WP-UE-16b: the effects of a hosted flight. Makes the Part-level calls Unity / KSP make (Part.Start: fxGroups[i].begin, InitializeEffects;
// per frame the effect MonoBehaviours' Update and the FXGroup coroutines; GameEvents.onGamePause / onGameUnpause), answers the
// EffectEnvironment seams from the parts' models and the GameDatabase, and builds the kspcore_fx.h view.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "kspcore/kspcore_fx.h"
#include "ksp/fx/effects.hpp"
#include "ksp/math/vector3d.hpp"

namespace ksp {
class GameData;
class Part;
class Vessel;
}  // namespace ksp

namespace ksp::host {

class PartModelHost;

class FxHost {
public:
    FxHost(PartModelHost& models, GameData& data);  // wires the seams and the pause events; before the first part starts
    ~FxHost();
    FxHost(const FxHost&) = delete;
    FxHost& operator=(const FxHost&) = delete;

    // the game's particle prefabs under <extractionRoot>/fx when they were extracted (ksp/fx/fx_prefab_data.hpp); before the first part
    void LoadPrefabData(const std::string& extractionRoot);
    void BeginParts(Vessel& v);       // Part.Start after the modules' OnStart: the part's AudioSource, fxGroups[i].begin
    void InitializeParts(Vessel& v);  // Part.Start's end: InitializeEffects
    void Update(float deltaTime, float unscaledDeltaTime);  // every loaded part: parts not seen yet start first
    // the view of this frame (drains the parts' one-shot events)
    void Collect();
    const kspcore_fx_view& View() const { return view_; }
    // WP-UE-16d: one FloatingOrigin.setOffset of the frame (FloatingOrigin.cs:181); Collect() hands the sum to the view
    void AddShift(const Vector3d& offsetNonKrakensbane, double fixedDeltaTime);

    // tests: the host's own Part calls, in order ("begin", "init", "update" (value = deltaTime), "pause", "unpause")
    static inline std::function<void(Part&, const char* what, float value)> traceHook;

    // AudioClip.length of a .wav / .ogg file, 0 when the file cannot be read
    static float ClipFileLength(const std::string& path);

private:
    struct Hosted {
        Part* part = nullptr;
        bool begun = false, initialized = false;
        uint32_t serial = 0;
        // transform name -> rig nodes of FindModelTransforms(name) when the effects initialised (they keep riding on them)
        std::map<std::string, std::vector<int>> nodes;
    };
    Hosted& Of(Part& part);
    void Begin(Part& part);
    void Initialize(Part& part);
    void OnPause();
    void OnUnpause();
    const std::vector<int>& Nodes(Hosted& h, const std::string& transformName);
    ModelEmitterInfo ModelEmitter(const std::string& modelName);
    const char* Keep(const std::string& s);
    const std::string& ClipFile(const std::string& url);
    float ClipLength(const std::string& url);
    bool ClipExists(const std::string& url);
    static void Trace(const char* what, Part& part, float value);

    PartModelHost& models_;
    GameData& data_;
    std::unordered_map<uint32_t, Hosted> parts_;  // by flightID
    std::unordered_map<std::string, std::string> clipFiles_, modelFiles_;
    std::unordered_map<std::string, float> clipLengths_;
    std::unordered_map<std::string, ModelEmitterInfo> emitterInfo_;
    bool databaseIndexed_ = false;
    void IndexDatabase();
    uint32_t nextSerial_ = 1;
    Vector3d shift_ = Vector3d::zero();  // WP-UE-16d
    double shiftSeconds_ = 0.0;
    std::vector<kspcore_fx_emitter> emitters_;
    std::vector<kspcore_fx_audio> audio_;
    std::vector<kspcore_fx_event> events_;
    std::vector<kspcore_fx_legacy> legacy_;
    void CollectLegacy(Part& part, Hosted& h);
    std::deque<std::string> text_;
    kspcore_fx_view view_{};
};

}  // namespace ksp::host
