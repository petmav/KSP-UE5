// WP-UE-16c: see ksp/fx/fx_prefab_data.hpp.
#include "ksp/fx/fx_prefab_data.hpp"

#include <fstream>
#include <memory>
#include <vector>

#include "nlohmann/json.hpp"

#include "ksp/core/log.hpp"
#include "ksp/fx/effects.hpp"
#include "ksp/fx/fx_group.hpp"

namespace ksp {
namespace {

struct Object {
    std::string path;
    bool active = true;  // activeInHierarchy below the root (GetComponentsInChildren skips inactive objects)
    Vector3f position{};
    Quaternionf rotation = Quaternionf::identity();
    Vector3f scale{1.0f, 1.0f, 1.0f};
    bool hasParticles = false, hasLight = false;
    float startSizeMin = 0.0f, startSizeMax = 0.0f, startLifetimeMin = 0.0f, startLifetimeMax = 0.0f, rateOverTime = 0.0f, intensity = 0.0f;
    int burstCount = 0;
    Vector3f velocity{};
};
struct Prefab {
    std::vector<Object> objects;  // preorder, the root first
};
using Data = std::map<std::string, Prefab>;

float Num(const nlohmann::json& v) { return static_cast<float>(v.get<double>()); }
Vector3f Vec(const nlohmann::json& v) { return Vector3f(Num(v.at(0)), Num(v.at(1)), Num(v.at(2))); }

Data Parse(const nlohmann::json& doc) {
    Data data;
    for (const auto& [name, p] : doc.at("prefabs").items()) {
        Prefab& prefab = data[name];
        for (const auto& o : p.at("objects")) {
            Object x;
            x.path = o.at("path").get<std::string>();
            x.active = o.at("active").get<bool>();
            x.position = Vec(o.at("position"));
            const auto& r = o.at("rotation");
            x.rotation = Quaternionf(Num(r.at(0)), Num(r.at(1)), Num(r.at(2)), Num(r.at(3)));
            x.scale = Vec(o.at("scale"));
            if (const auto ps = o.find("particleSystem"); ps != o.end() && !ps->is_null()) {
                const auto& b = ps->at("base");
                x.hasParticles = true;
                x.startSizeMin = Num(b.at("startSizeMin"));
                x.startSizeMax = Num(b.at("startSizeMax"));
                x.startLifetimeMin = Num(b.at("startLifetimeMin"));
                x.startLifetimeMax = Num(b.at("startLifetimeMax"));
                x.rateOverTime = Num(b.at("rateOverTime"));
                x.burstCount = b.at("burstCount").get<int>();
                x.velocity = Vec(b.at("velocityOverLifetime"));
            }
            if (const auto l = o.find("light"); l != o.end() && !l->is_null()) {
                x.hasLight = true;
                x.intensity = Num(l->at("intensity"));
            }
            prefab.objects.push_back(std::move(x));
        }
    }
    return data;
}

void Place(FXObject& out, const Object& o, const Prefab& prefab) {
    out.path = o.path;
    out.position = o.position;
    out.rotation = o.rotation;
    out.scale = o.scale;
    if (!prefab.objects.empty()) out.holderScale = prefab.objects.front().scale;
}

FXParticleSystem Template(const Object& o, const Prefab& prefab) {
    FXParticleSystem s;
    Place(s, o, prefab);
    s.startSizeMin = o.startSizeMin;
    s.startSizeMax = o.startSizeMax;
    s.startLifetimeMin = o.startLifetimeMin;
    s.startLifetimeMax = o.startLifetimeMax;
    return s;
}

// PartLoader.cs:838 ff.: GetComponent<ParticleSystem>() on the root object, else GetComponentsInChildren<ParticleSystem>()
std::vector<FXParticleSystem> Systems(const Data& data, const std::string& name) {
    std::vector<FXParticleSystem> out;
    const auto it = data.find(name);
    if (it == data.end()) {
        out.emplace_back();
        out.back().resolved = false;
        return out;
    }
    const Prefab& p = it->second;
    if (!p.objects.empty() && p.objects.front().hasParticles) {
        out.push_back(Template(p.objects.front(), p));
        return out;
    }
    for (const Object& o : p.objects)
        if (o.hasParticles && o.active) out.push_back(Template(o, p));
    return out;
}

// GetComponent<Light>() on the root object, reached only when there is no ParticleSystem (Part::ApplyFxLine applies that rule)
std::vector<FXLight> Lights(const Data& data, const std::string& name) {
    std::vector<FXLight> out;
    const auto it = data.find(name);
    if (it == data.end() || it->second.objects.empty() || !it->second.objects.front().hasLight) return out;
    FXLight l;
    Place(l, it->second.objects.front(), it->second);
    l.intensity = it->second.objects.front().intensity;
    out.push_back(l);
    return out;
}

// PrefabParticleFX.cs:66: GetComponentInChildren<ParticleSystem>() of the activated instance
PrefabParticleInfo Particle(const Data& data, const std::string& name) {
    PrefabParticleInfo info;  // unknown prefab: found, has a ParticleSystem, base values unknown
    const auto it = data.find(name);
    if (it == data.end()) return info;
    for (const Object& o : it->second.objects) {
        if (!o.hasParticles || !(o.active || o.path.empty())) continue;
        info.baseKnown = true;
        info.burstCount = o.burstCount;
        info.rateOverTime = o.rateOverTime;
        info.startLifetimeMin = o.startLifetimeMin;
        info.startLifetimeMax = o.startLifetimeMax;
        info.velocityOverLifetime = o.velocity;
        return info;
    }
    info.hasParticleSystem = false;
    return info;
}

}  // namespace

bool InstallFxPrefabData(const std::string& file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    std::shared_ptr<const Data> data;
    try {
        const nlohmann::json doc = nlohmann::json::parse(f);
        if (doc.at("schema").get<std::string>() != kFxPrefabDataSchema) {
            log::Error("FX prefab data: unknown schema in " + file);
            return false;
        }
        data = std::make_shared<const Data>(Parse(doc));
    } catch (const nlohmann::json::exception& e) {
        log::Error("FX prefab data: " + file + ": " + e.what());
        return false;
    }
    FXGroupEnvironment::fxPrefabParticleSystems = [data](const std::string& n) { return Systems(*data, n); };
    FXGroupEnvironment::fxPrefabLights = [data](const std::string& n) { return Lights(*data, n); };
    EffectEnvironment::prefabParticle = [data](const std::string& n) { return Particle(*data, n); };
    return true;
}

}  // namespace ksp
