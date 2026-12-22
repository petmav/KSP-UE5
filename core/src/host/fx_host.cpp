// WP-UE-16b: see include/ksp/host/fx_host.hpp.
#include "ksp/host/fx_host.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fx/effect_classes.hpp"
#include "ksp/fx/effects.hpp"
#include "ksp/fx/fx_group.hpp"
#include "ksp/fx/fx_prefab_data.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/parts/mu_model.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace {

template <class F>
void ForLoadedParts(F&& f) {
    for (size_t i = 0; i < FlightGlobals::Vessels.size(); ++i) {
        Vessel* v = FlightGlobals::Vessels[i];
        if (v == nullptr || !v->loaded || v->state == Vessel::State::DEAD) continue;
        for (Part* p : v->parts)
            if (p != nullptr) f(*p);
    }
}

const mu::Node* FirstEmitter(const mu::Node& n) {  // GetComponentInChildren<KSPParticleEmitter>: preorder
    if (!n.particleEmitters.empty()) return &n;
    for (const mu::Node& c : n.children)
        if (const mu::Node* f = FirstEmitter(c)) return f;
    return nullptr;
}

uint32_t LittleEndian(const unsigned char* p, int bytes) {
    uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

void Put3(float* out, const Vector3f& v) { out[0] = v.x, out[1] = v.y, out[2] = v.z; }
void Put4(float* out, const Quaternionf& q) { out[0] = q.x, out[1] = q.y, out[2] = q.z, out[3] = q.w; }
Vector3f Scaled(const Vector3f& a, const Vector3f& b) { return Vector3f(a.x * b.x, a.y * b.y, a.z * b.z); }
void ResetGroupSeams() {
    FXGroupEnvironment::fxPrefabParticleSystems = nullptr;
    FXGroupEnvironment::fxPrefabLights = nullptr;
    FXGroupEnvironment::nextObjectId = 1;
}

}  // namespace

// AudioClip.length = samples / frequency. RIFF: the data chunk over the fmt chunk's byte rate. Ogg Vorbis: the last page's granule
// position over the identification header's sample rate.
float FxHost::ClipFileLength(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return 0.0f;
    const std::vector<unsigned char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() > 12 && std::memcmp(d.data(), "RIFF", 4) == 0 && std::memcmp(d.data() + 8, "WAVE", 4) == 0) {
        uint32_t byteRate = 0;
        for (size_t at = 12; at + 8 <= d.size();) {
            const uint32_t size = LittleEndian(&d[at + 4], 4);
            if (std::memcmp(&d[at], "fmt ", 4) == 0 && at + 20 <= d.size()) byteRate = LittleEndian(&d[at + 16], 4);
            if (std::memcmp(&d[at], "data", 4) == 0 && byteRate != 0)
                return static_cast<float>(static_cast<double>(std::min<size_t>(size, d.size() - at - 8)) / byteRate);
            at += 8 + size + (size & 1u);
        }
        return 0.0f;
    }
    if (d.size() > 58 && std::memcmp(d.data(), "OggS", 4) == 0) {
        const size_t body = 27 + d[26];
        if (body + 16 > d.size() || std::memcmp(&d[body], "\x01vorbis", 7) != 0) return 0.0f;
        const uint32_t rate = LittleEndian(&d[body + 12], 4);
        for (size_t at = d.size() - 27; at > 0; --at)
            if (std::memcmp(&d[at], "OggS", 4) == 0) {
                const uint64_t granule = LittleEndian(&d[at + 6], 4) | (static_cast<uint64_t>(LittleEndian(&d[at + 10], 4)) << 32);
                return rate != 0 ? static_cast<float>(static_cast<double>(granule) / rate) : 0.0f;
            }
    }
    return 0.0f;
}

FxHost::FxHost(PartModelHost& models, GameData& data) : models_(models), data_(data) {
    EffectEnvironment::Reset();
    ResetGroupSeams();
    AudioMultiPooledFX::ResetPool();
    FXGroup::unscaledTime = 0.0f;
    EffectEnvironment::findModelTransforms = [this](Part& p, const std::string& name) {
        return static_cast<int>(Nodes(Of(p), name).size());
    };
    EffectEnvironment::transformActiveInHierarchy = [this](Part& p, const std::string& name, int index) {
        const std::vector<int>& n = Nodes(Of(p), name);
        if (index < 0 || index >= static_cast<int>(n.size())) return true;
        return models_.ModelOf(p).Rig().ActiveInHierarchy(n[static_cast<size_t>(index)]);
    };
    EffectEnvironment::modelEmitter = [this](const std::string& name) { return ModelEmitter(name); };
    EffectEnvironment::audioClipExists = [this](const std::string& url) { return ClipExists(url); };
    EffectEnvironment::audioClipLength = [this](const std::string& url) { return ClipLength(url); };
    GameEvents::onGamePause.Add(this, &FxHost::OnPause);
    GameEvents::onGameUnpause.Add(this, &FxHost::OnUnpause);
    view_.struct_size = sizeof(kspcore_fx_view);
}

FxHost::~FxHost() {
    GameEvents::onGamePause.Remove(this, &FxHost::OnPause);
    GameEvents::onGameUnpause.Remove(this, &FxHost::OnUnpause);
    EffectEnvironment::Reset();
    ResetGroupSeams();
}

void FxHost::LoadPrefabData(const std::string& extractionRoot) {
    if (!extractionRoot.empty()) InstallFxPrefabData(extractionRoot + "/" + kFxPrefabDataFile);
}

FxHost::Hosted& FxHost::Of(Part& part) {
    Hosted& h = parts_[part.fields.flightID];
    if (h.part != &part) {
        h = Hosted{};
        h.part = &part;
        h.serial = nextSerial_++;
    }
    return h;
}

const std::vector<int>& FxHost::Nodes(Hosted& h, const std::string& name) {
    auto it = h.nodes.find(name);
    if (it == h.nodes.end()) it = h.nodes.emplace(name, models_.ModelOf(*h.part).FindAll(name)).first;
    return it->second;
}

void FxHost::Trace(const char* what, Part& part, float value) {
    if (traceHook) traceHook(part, what, value);
}

// Part.Awake creates the part's AudioSource (Part.cs:1698); Part.Start begins the groups with it (Part.cs:1783: fxGroups[i].begin), after
// ModulesOnStart (Part.cs:1727): the groups the modules add there (ModuleEngines, ModuleRCS) are begun too
void FxHost::Begin(Part& part) {
    Hosted& h = Of(part);
    if (h.begun) return;
    h.begun = true;
    AudioSourceState& a = part.Effects().partAudioSource;
    a.id = EffectEnvironment::nextSourceId++;
    a.loop = true;
    a.volume = GameSettings::SHIP_VOLUME;
    a.spatialBlend = 1.0f;
    Trace("begin", part, 0.0f);
    part.BeginFXGroups();
}

// the end of Part.Start calls InitializeEffects (Part.cs:1913)
void FxHost::Initialize(Part& part) {
    Hosted& h = Of(part);
    if (h.initialized) return;
    h.initialized = true;
    Trace("init", part, 0.0f);
    part.InitializeEffects();
}

void FxHost::BeginParts(Vessel& v) {
    for (Part* p : v.parts)
        if (p != nullptr) Begin(*p);
}

void FxHost::InitializeParts(Vessel& v) {
    for (Part* p : v.parts)
        if (p != nullptr) Initialize(*p);
}

// the MonoBehaviour Update of the effect components and the FXGroup coroutines (Part::UpdateFX)
void FxHost::Update(float deltaTime, float unscaledDeltaTime) {
    FXGroup::unscaledTime += unscaledDeltaTime;
    ForLoadedParts([&](Part& p) {
        if (!p.fields.started) return;
        Begin(p);
        Initialize(p);
        Trace("update", p, deltaTime);
        p.UpdateFX(deltaTime);
    });
}

// partPause mutes the part's AudioSource (Part.cs:4644); the effects have their own GameEvents.onGamePause handlers
void FxHost::OnPause() {
    ForLoadedParts([&](Part& p) {
        if (!Of(p).initialized) return;
        Trace("pause", p, 0.0f);
        p.Effects().partAudioSource.volume = 0.0f;
        p.Effects().OnGamePause();
    });
}

// partUnpause restores it (Part.cs:4655)
void FxHost::OnUnpause() {
    ForLoadedParts([&](Part& p) {
        if (!Of(p).initialized) return;
        Trace("unpause", p, 0.0f);
        p.Effects().partAudioSource.volume = GameSettings::SHIP_VOLUME;
        p.Effects().OnGameUnpause();
    });
}

void FxHost::IndexDatabase() {
    if (databaseIndexed_) return;
    databaseIndexed_ = true;
    const GameDatabase& db = data_.database;
    for (size_t i = 0; i < db.databaseAudio.size() && i < db.databaseAudioFiles.size(); ++i)
        if (db.databaseAudioFiles[i] != nullptr) clipFiles_.emplace(db.databaseAudio[i].name, db.databaseAudioFiles[i]->fullPath());
    for (size_t i = 0; i < db.databaseModel.size() && i < db.databaseModelFiles.size(); ++i)
        if (db.databaseModelFiles[i] != nullptr) modelFiles_.emplace(db.databaseModel[i].name, db.databaseModelFiles[i]->fullPath());
}

// EFFECTS clips are GameDatabase urls (AudioFX.cs:91 GameDatabase.GetAudioClip). The names of the legacy sound_* lines are looked up as
// PartLoader.LoadSound does (PartLoader.cs:1507): Resources "Sounds/<name>" first (in the game's Unity data, not GameData), then
// "<dir>/Sounds/<name>". The Resources clips cannot be seen from GameData: a bare name the database does not hold counts as present,
// with no file.
const std::string& FxHost::ClipFile(const std::string& url) {
    static const std::string none;
    IndexDatabase();
    auto it = clipFiles_.find(url);
    if (it == clipFiles_.end() && url.find('/') == std::string::npos) it = clipFiles_.find("Squad/Sounds/" + url);
    return it != clipFiles_.end() ? it->second : none;
}

bool FxHost::ClipExists(const std::string& url) {
    return !url.empty() && (url.find('/') == std::string::npos || !ClipFile(url).empty());
}

float FxHost::ClipLength(const std::string& url) {
    auto it = clipLengths_.find(url);
    if (it == clipLengths_.end()) it = clipLengths_.emplace(url, ClipFileLength(ClipFile(url))).first;
    return it->second;
}

// ModelParticleFX / ModelMultiParticleFX.OnInitialize: GameDatabase.GetModel(modelName).GetComponentInChildren<KSPParticleEmitter>()
ModelEmitterInfo FxHost::ModelEmitter(const std::string& modelName) {
    IndexDatabase();
    const auto cached = emitterInfo_.find(modelName);
    if (cached != emitterInfo_.end()) return cached->second;
    ModelEmitterInfo& info = emitterInfo_[modelName];
    const auto it = modelFiles_.find(modelName);
    if (it == modelFiles_.end()) {
        info.modelFound = false;
        return info;
    }
    try {
        const mu::Model model = mu::ReadModelFile(it->second);
        const mu::Node* n = FirstEmitter(model.root);
        if (n == nullptr) {
            info.hasEmitter = false;
            return info;
        }
        const mu::ParticleEmitterChunk& p = n->particleEmitters.front();
        info.baseKnown = true;
        info.base.minEmission = static_cast<float>(p.minEmission);
        info.base.maxEmission = static_cast<float>(p.maxEmission);
        info.base.minEnergy = p.minEnergy;
        info.base.maxEnergy = p.maxEnergy;
        info.base.localVelocity = p.localVelocity;
    } catch (const std::exception&) {
        // a zero-byte stub (the repository's mirror): the emitters exist, their values stay unknown
    }
    return info;
}

const char* FxHost::Keep(const std::string& s) {
    text_.push_back(s);
    return text_.back().c_str();
}

void FxHost::Collect() {
    emitters_.clear();
    audio_.clear();
    events_.clear();
    legacy_.clear();
    text_.clear();
    std::vector<const AudioSourceState*> sources;
    ForLoadedParts([&](Part& part) {
        const auto found = parts_.find(part.fields.flightID);
        if (found == parts_.end() || found->second.part != &part || !found->second.begun) return;
        Hosted& h = found->second;
        EffectList& list = part.Effects();
        const uint32_t id = static_cast<uint32_t>(part.fields.flightID);
        auto nodeOf = [&](const std::string* name, int index) {
            if (name == nullptr) return -1;
            const std::vector<int>& n = Nodes(h, *name);
            return index >= 0 && index < static_cast<int>(n.size()) ? n[static_cast<size_t>(index)] : -1;
        };
        auto addAudio = [&](const AudioSourceState& s, int node, const char* effect, uint32_t legacy) {
            kspcore_fx_audio a{};
            a.struct_size = sizeof a;
            a.part_id = id;
            a.source_id = s.id;
            a.node = node;
            a.flags = (s.loop ? KSPCORE_FX_AUDIO_LOOP : 0u) | (s.playing ? KSPCORE_FX_AUDIO_PLAYING : 0u) | (s.paused ? KSPCORE_FX_AUDIO_PAUSED : 0u) | legacy;
            a.clip = Keep(s.clip);
            a.clip_file = Keep(ClipFile(s.clip));
            a.effect_name = effect;
            a.volume = s.volume;
            a.pitch = s.pitch;
            a.spatial_blend = s.spatialBlend;
            a.min_distance = s.minDistance;
            a.max_distance = s.maxDistance;
            a.plays = s.plays;
            audio_.push_back(a);
        };
        uint32_t ordinal = 0;
        for (const auto& entry : list.entries()) {
            const char* effectName = nullptr;
            for (const auto& b : entry.second) {
                const uint32_t behaviourId = (h.serial << 12) | (ordinal++ << 4);
                sources.clear();
                b->CollectSources(sources);
                const std::vector<EmitterState>* em = b->Emitters();
                if (sources.empty() && (em == nullptr || em->empty())) continue;
                if (effectName == nullptr) effectName = Keep(entry.first);
                for (const AudioSourceState* s : sources) {
                    const std::string* t = b->TransformName();
                    addAudio(*s, t != nullptr ? nodeOf(t, s->transformIndex) : -1, effectName, 0u);
                }
                if (em == nullptr) continue;
                const auto* model = dynamic_cast<const ModelParticleFXBase*>(b.get());
                const auto* prefab = dynamic_cast<const PrefabParticleFXBase*>(b.get());
                for (const EmitterState& e : *em) {
                    kspcore_fx_emitter o{};
                    o.struct_size = sizeof o;
                    o.part_id = id;
                    o.emitter_id = behaviourId + static_cast<uint32_t>(e.index);
                    o.emitter_index = e.index;
                    o.node = nodeOf(b->TransformName(), e.index);
                    o.flags = (e.emit ? KSPCORE_FX_EMIT : 0u) | (e.playing ? KSPCORE_FX_PLAYING : 0u) | (e.burstMode ? KSPCORE_FX_BURST : 0u) |
                              (e.resolved ? KSPCORE_FX_RESOLVED : 0u) | (prefab != nullptr ? KSPCORE_FX_PREFAB : 0u) |
                              (o.node >= 0 && !models_.ModelOf(part).Rig().ActiveInHierarchy(o.node) ? KSPCORE_FX_NODE_HIDDEN : 0u);
                    o.effect_name = effectName;
                    o.class_name = b->nodeName();
                    o.model = Keep(model != nullptr ? model->modelName : prefab != nullptr ? prefab->prefabName : std::string());
                    o.model_file = "";
                    if (model != nullptr) {
                        const auto f = modelFiles_.find(model->modelName);
                        if (f != modelFiles_.end()) o.model_file = f->second.c_str();
                    }
                    o.transform_name = Keep(b->TransformName() != nullptr ? *b->TransformName() : std::string());
                    o.min_emission = e.minEmission;
                    o.max_emission = e.maxEmission;
                    o.min_energy = e.minEnergy;
                    o.max_energy = e.maxEnergy;
                    Put3(o.velocity, e.velocity);
                    o.emission_power = e.emissionPower;
                    o.energy_power = e.energyPower;
                    o.speed_power = e.speedPower;
                    Quaternionf q = Quaternionf::identity();  // PrefabParticleFX.cs:98: AngleAxis(localRotation.w, localRotation)
                    if (model != nullptr) {
                        Put3(o.local_position, model->localPosition);
                        q = UnityNative::Euler(model->localRotation);
                        Put3(o.local_scale, model->localScale);
                    } else if (prefab != nullptr) {
                        Put3(o.local_position, prefab->localOffset);
                        q = UnityNative::AngleAxis(prefab->localRotation.w,
                                                   Vector3f(prefab->localRotation.x, prefab->localRotation.y, prefab->localRotation.z));
                        Put3(o.local_scale, prefab->localScale);
                    }
                    o.local_rotation[0] = q.x, o.local_rotation[1] = q.y, o.local_rotation[2] = q.z, o.local_rotation[3] = q.w;
                    emitters_.push_back(o);
                }
            }
        }
        CollectLegacy(part, h);
        // the legacy groups share the part's AudioSource
        const AudioSourceState& own = list.partAudioSource;
        if (!own.clip.empty()) addAudio(own, -1, "", KSPCORE_FX_AUDIO_LEGACY);
        for (const EffectEvent& e : list.TakeEvents()) {
            kspcore_fx_event o{};
            o.struct_size = sizeof o;
            o.part_id = id;
            o.emitter_index = -1;
            if (e.kind == "audioPlay")
                o.kind = KSPCORE_FX_EVENT_AUDIO_PLAY;
            else if (e.kind == "audioStop")
                o.kind = KSPCORE_FX_EVENT_AUDIO_STOP;
            else if (e.kind == "emit")
                o.kind = KSPCORE_FX_EVENT_EMIT, o.emitter_index = e.emitterIndex;
            else if (e.kind == "play")
                o.kind = KSPCORE_FX_EVENT_PARTICLE_PLAY, o.emitter_index = e.emitterIndex;
            else if (e.kind == "fxGroupBurst")
                o.kind = KSPCORE_FX_EVENT_BURST;
            else if (e.kind == "fxGroupPlay")
                o.kind = KSPCORE_FX_EVENT_LEGACY_PLAY;
            else
                continue;
            o.source_id = e.sourceId;
            o.effect_name = Keep(e.effectName);
            o.clip = Keep(e.clip);
            o.clip_file = Keep(e.clip.empty() ? std::string() : ClipFile(e.clip));
            o.volume = e.volume;
            o.pitch = e.pitch;
            o.min_distance = 1.0f;
            o.max_distance = e.maxDistance;
            o.power = e.power;
            events_.push_back(o);
        }
    });
    view_.emitters = emitters_.data();
    view_.emitter_count = static_cast<uint32_t>(emitters_.size());
    view_.audio = audio_.data();
    view_.audio_count = static_cast<uint32_t>(audio_.size());
    view_.events = events_.data();
    view_.event_count = static_cast<uint32_t>(events_.size());
    view_.legacy = legacy_.data();
    view_.legacy_count = static_cast<uint32_t>(legacy_.size());
    view_.world_shift[0] = shift_.x;
    view_.world_shift[1] = shift_.y;
    view_.world_shift[2] = shift_.z;
    view_.shift_seconds = shiftSeconds_;
    shift_ = Vector3d::zero();
    shiftSeconds_ = 0.0;
    // FlightGlobals.cs:820
    const Vessel* active = FlightGlobals::ActiveVessel;
    view_.ship_density = active != nullptr ? active->atmDensity : 0.0;
}

// Sums the shifts for the shell, which moves the particles (FloatingOrigin.setOffset, FloatingOrigin.cs:181-288); not a port of a C# method.
void FxHost::AddShift(const Vector3d& offsetNonKrakensbane, double fixedDeltaTime) {
    shift_ += offsetNonKrakensbane;
    shiftSeconds_ += fixedDeltaTime;
}

// The GameObjects behind Part.fxGroups, each once (in the order the groups first hold them) with the names of its groups
void FxHost::CollectLegacy(Part& part, Hosted& h) {
    std::vector<std::pair<const FXObject*, std::string>> objects;
    std::unordered_map<const FXObject*, size_t> at;
    auto add = [&](const FXObject* o, const std::string& group) {
        if (o->destroyed) return;
        const auto found = at.emplace(o, objects.size());
        if (found.second) objects.emplace_back(o, group);
        else objects[found.first->second].second += "," + group;
    };
    for (const auto& g : part.FXGroupObjects()) {
        for (const auto& ps : g->fxEmittersNewSystem) add(ps.get(), g->name);
        for (const auto& l : g->lights) add(l.get(), g->name);
    }
    std::unordered_map<const FXObject*, const FXParticleSystem*> particles;
    std::unordered_map<const FXObject*, const FXLight*> lights;
    for (const auto& g : part.FXGroupObjects()) {
        for (const auto& ps : g->fxEmittersNewSystem) particles.emplace(ps.get(), ps.get());
        for (const auto& l : g->lights) lights.emplace(l.get(), l.get());
    }
    for (const auto& entry : objects) {
        const FXObject& x = *entry.first;
        kspcore_fx_legacy o{};
        o.struct_size = sizeof o;
        o.part_id = static_cast<uint32_t>(part.fields.flightID);
        o.object_id = x.id;
        o.node = -1;
        o.transform_index = -1;
        if (!x.parentTransform.empty()) {
            const std::vector<int>& n = Nodes(h, x.parentTransform);
            if (x.parentIndex >= 0 && x.parentIndex < static_cast<int>(n.size())) o.node = n[static_cast<size_t>(x.parentIndex)];
            o.transform_index = x.parentIndex;
        }
        o.flags = (x.keepPos ? KSPCORE_FX_LEGACY_KEEP_POS : 0u) | (x.placed ? KSPCORE_FX_LEGACY_PLACED : 0u) |
                  (x.detached ? KSPCORE_FX_LEGACY_DETACHED : 0u) | (x.resolved ? KSPCORE_FX_LEGACY_RESOLVED : 0u) |
                  (o.node >= 0 && !models_.ModelOf(part).Rig().ActiveInHierarchy(o.node) ? KSPCORE_FX_LEGACY_NODE_HIDDEN : 0u);
        o.prefab = Keep(x.prefab);
        o.object_path = Keep(x.path);
        o.groups = Keep(entry.second);
        o.transform_name = Keep(x.parentTransform);
        if (x.hasHolder) {  // a child object still under the prefab's root
            Put3(o.local_position, x.holderPosition + x.holderRotation * Scaled(x.holderScale, x.position));
            Put4(o.local_rotation, UnityNative::Multiply(x.holderRotation, x.rotation));
            Put3(o.local_scale, Scaled(x.holderScale, x.scale));
        } else {
            Put3(o.local_position, x.position);
            Put4(o.local_rotation, x.rotation);
            Put3(o.local_scale, x.scale);
        }
        o.power = x.power;
        if (const auto ps = particles.find(&x); ps != particles.end()) {
            const FXParticleSystem& s = *ps->second;
            o.kind = x.resolved ? KSPCORE_FX_LEGACY_PARTICLE : KSPCORE_FX_LEGACY_UNKNOWN;
            o.flags |= (s.playing ? KSPCORE_FX_LEGACY_PLAYING : 0u) | (s.sizesWritten ? KSPCORE_FX_LEGACY_SIZES_WRITTEN : 0u);
            o.start_size_min = s.startSizeMin;
            o.start_size_max = s.startSizeMax;
            o.start_lifetime_min = s.startLifetimeMin;
            o.start_lifetime_max = s.startLifetimeMax;
            o.plays = static_cast<uint32_t>(s.playCount);
        } else if (const auto l = lights.find(&x); l != lights.end()) {
            o.kind = KSPCORE_FX_LEGACY_LIGHT;
            o.flags |= l->second->enabled ? KSPCORE_FX_LEGACY_ENABLED : 0u;
            o.intensity = l->second->intensity;
        }
        legacy_.push_back(o);
    }
}

}  // namespace ksp::host
