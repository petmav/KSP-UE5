// WP-38e: see ksp/modules/space_object_prefabs.hpp
#include "ksp/modules/space_object_prefabs.hpp"

#include <filesystem>
#include <map>

#include "ksp/config/config_node.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/enum.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/dotnet/random.hpp"
#include "ksp/modules/comet_vessel.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/game.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/simplex.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {
namespace {

struct Store {
    std::string root;
    bool read = false, warned = false;
    std::map<std::string, SpaceObjectPrefab> prefabs;
} store;

float F(const ConfigNode& n, const char* name) {
    float v = 0.0f;
    dotnet::TryParseSingle(n.GetValue(name).value_or(""), v);
    return v;
}
double D(const ConfigNode& n, const char* name) {
    double v = 0.0;
    dotnet::TryParseDouble(n.GetValue(name).value_or(""), v);
    return v;
}

void Read() {
    store.read = true;
    if (store.root.empty()) return;
    const std::filesystem::path path = std::filesystem::u8path(store.root) / "space_objects" / "prefabs.cfg";
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;
    const ConfigNode::NodePtr file = ConfigNode::Load(path.string());
    if (!file) return;
    std::map<std::string, std::vector<Vector3f>> spheres;
    for (const ConfigNode* s : file->GetNodes("SPHERE")) {
        std::vector<Vector3f>& verts = spheres[s->GetValue("name").value_or("")];
        for (const std::string& text : s->GetValues("v")) verts.push_back(ConfigNode::ParseVector3(text));
    }
    for (const ConfigNode* n : file->GetNodes("PREFAB")) {
        SpaceObjectPrefab p;
        p.radius = F(*n, "radius");
        p.verts = spheres[n->GetValue("visualSphere").value_or("")];
        for (const ConfigNode* m : n->GetNodes("MOD")) {
            SpaceObjectPrefab::Mod mod;
            mod.type = m->GetValue("type").value_or("");
            mod.enabled = m->GetValue("modEnabled").value_or("") != "False";
            mod.seed = static_cast<int>(D(*m, "seed"));
            mod.deformity = D(*m, "deformity");
            mod.cutoff = D(*m, "cutoff");
            mod.octaves = D(*m, "octaves");
            mod.persistence = D(*m, "persistence");
            mod.frequency = D(*m, "frequency");
            for (const ConfigNode* v : m->GetNodes("VALUE"))
                mod.values.push_back({v->GetValue("name").value_or(""), v->GetValue("type").value_or(""), F(*v, "minValue"), F(*v, "maxValue"), F(*v, "radiusFactor")});
            p.mods.push_back(std::move(mod));
        }
        store.prefabs[n->GetValue("name").value_or("")] = std::move(p);
    }
}

// ProceduralAsteroid.cs:51 `field.SetValue(modWrapper.mod, ..)`
void SetField(SpaceObjectPrefab::Mod& m, const SpaceObjectPrefab::Value& v, float value) {
    const double d = v.type == "int" ? static_cast<double>(static_cast<int>(value)) : static_cast<double>(value);
    if (v.name == "seed") m.seed = static_cast<int>(value);
    else if (v.name == "deformity") m.deformity = d;
    else if (v.name == "cutoff") m.cutoff = d;
    else if (v.name == "octaves") m.octaves = d;
    else if (v.name == "persistence") m.persistence = d;
    else if (v.name == "frequency") m.frequency = d;
}

}  // namespace

void SetSpaceObjectPrefabRoot(const std::string& extractionRoot) {
    if (store.root == extractionRoot) return;
    store = Store{};
    store.root = extractionRoot;
}

const SpaceObjectPrefab* FindSpaceObjectPrefab(const std::string& name) {
    if (!store.read) Read();
    const auto it = store.prefabs.find(name);
    return it == store.prefabs.end() || it->second.verts.empty() ? nullptr : &it->second;
}

// ProceduralAsteroid.cs:34 Generate, ProceduralSpaceObject.cs:93 CreateMeshVisual / :139 / :153
float GenerateSpaceObjectVolume(const SpaceObjectPrefab& prefab, int seed, float radius) {
    UnityRandom& random = UnityRandom::Global();
    random.InitState(seed);
    std::vector<SpaceObjectPrefab::Mod> mods = prefab.mods;
    for (SpaceObjectPrefab::Mod& m : mods)
        for (const SpaceObjectPrefab::Value& v : m.values) {
            float num2 = random.Range(v.minValue, v.maxValue);
            if (v.radiusFactor != 0.0f) num2 = f32store(fx(num2) * (fx(radius) * fx(v.radiusFactor)));
            SetField(m, v, num2);
        }
    // PQSMod_VertexSimplexHeight.cs:28 / PQSMod_VertexSimplexHeightFlatten.cs:36 OnSetup (every mod, enabled or not)
    std::vector<std::unique_ptr<Simplex>> simplex;
    for (const SpaceObjectPrefab::Mod& m : mods) {
        const bool noise = m.type == "PQSMod_VertexSimplexHeight" || m.type == "PQSMod_VertexSimplexHeightFlatten";
        simplex.push_back(noise ? std::make_unique<Simplex>(m.seed, m.octaves, m.persistence, m.frequency) : nullptr);
        if (!noise && m.enabled) log::Warning("WP-38e: the procedural mod " + m.type + " is not ported; the object's size leaves it out");
    }
    float volume = 4.18879f;
    float num = 0.0f;
    for (const Vector3f& vert : prefab.verts) {
        const Vector3d dir(vert.x, vert.y, vert.z);
        double vertHeight = static_cast<double>(radius);
        for (size_t i = 0; i < mods.size(); i++) {
            const SpaceObjectPrefab::Mod& m = mods[i];
            if (!m.enabled || !simplex[i]) continue;
            if (m.type == "PQSMod_VertexSimplexHeight") {
                vertHeight += simplex[i]->noise(dir.x, dir.y, dir.z) * m.deformity;  // PQSMod_VertexSimplexHeight.cs:34
            } else {
                const double val = simplex[i]->noiseNormalized(dir.x, dir.y, dir.z);  // PQSMod_VertexSimplexHeightFlatten.cs:43
                if (val > m.cutoff) vertHeight += m.deformity * ((val - m.cutoff) * (1.0 / m.cutoff));
            }
        }
        num = f32store(fx(num) + fx(static_cast<float>(vertHeight)));
    }
    if (num != 0.0f) {
        num = f32store(fx(num) / fx(static_cast<float>(prefab.verts.size())));
        volume = f32store(fx(4.1887903f) * fx(num) * fx(num) * fx(num));
    }
    return volume;
}

// ModuleAsteroid.cs:68 OnStart / ModuleComet.cs:183 OnStart
void StartSpaceObjectModule(PartModule& module, bool comet, float& objectMass) {
    Part* part = dynamic_cast<Part*>(module.part);
    if (part == nullptr) return;
    Vessel* vessel = part->vessel != nullptr ? dynamic_cast<Vessel*>(part->vessel) : nullptr;
    CometVessel* cometVessel = comet && vessel != nullptr ? vessel->comet : nullptr;
    UnityRandom& random = UnityRandom::Global();
    bool flag = true;
    int seed = module.Get<int32_t>("seed");
    if (cometVessel != nullptr) seed = cometVessel->Get<int32_t>("seed");
    if (seed == -1) {
        flag = false;
        seed = random.Range(-100000000, 100000000);
    }
    module.Set<int32_t>("seed", seed);
    random.InitState(seed);
    if (module.Get<int32_t>("currentState") == 0) {
        int state = 1;
        const Game* game = HighLogic::CurrentGame();
        if (!flag && game != nullptr && game->Mode != Game::Modes::SCENARIO && game->Mode != Game::Modes::SCENARIO_NON_RESUMABLE) {
            KSPRandom kspRandom(seed + 1);
            state = !(static_cast<float>(kspRandom.NextDouble()) < module.Get<float>("secondaryRate")) ? 1 : 2;
        }
        module.Set<int32_t>("currentState", state);
    }
    std::string url = module.Get<std::string>("prefabBaseURL");
    if (url.empty()) {
        if (vessel == nullptr) return;
        url = std::string(comet ? "Procedural/PC_" : "Procedural/PA_") +
              static_cast<char>('A' + static_cast<int>(vessel->GetDiscoveryInfo().objectSize()));
        module.Set<std::string>("prefabBaseURL", url);
    }
    const SpaceObjectPrefab* prefab = FindSpaceObjectPrefab(url.substr(url.find_last_of('/') + 1));
    if (prefab == nullptr) {
        if (!store.warned)
            log::Warning("WP-38e: no procedural prefab data (core/tools/wp38e/extract_space_object_prefabs.py): " + url +
                         " keeps the mass of its part config");
        store.warned = true;
        return;
    }
    const float radius =
        f32store(fx(prefab->radius) * fx(random.Range(module.Get<float>("minRadiusMultiplier"), module.Get<float>("maxRadiusMultiplier"))));
    module.Set<float>("radius", radius);
    const float mass = f32store(fx(GenerateSpaceObjectVolume(*prefab, seed, radius)) * fx(module.Get<float>("density")));
    objectMass = mass;
    part->fields.mass = mass;
    part->fields.prefabMass = mass;
}

}  // namespace ksp
