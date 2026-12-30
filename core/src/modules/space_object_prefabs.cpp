// WP-38e: see ksp/modules/space_object_prefabs.hpp
#include "ksp/modules/space_object_prefabs.hpp"

#include <algorithm>
#include <filesystem>
#include <map>

#include "ksp/config/config_node.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/enum.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/dotnet/random.hpp"
#include "ksp/modules/resource_processing.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/modules/comet_vessel.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/game.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/mathf.hpp"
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
    std::map<std::string, SpaceObjectMaterial> materials;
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
    std::map<std::string, std::shared_ptr<SphereBase>> spheres;
    for (const ConfigNode* s : file->GetNodes("SPHERE")) {
        auto sphere = std::make_shared<SphereBase>();
        for (const std::string& text : s->GetValues("v")) sphere->verts.push_back(ConfigNode::ParseVector3(text));
        for (const std::string& text : s->GetValues("t")) {
            const Vector3f t = ConfigNode::ParseVector3(text);
            sphere->tris.push_back({static_cast<int>(t.x), static_cast<int>(t.y), static_cast<int>(t.z)});
        }
        spheres[s->GetValue("name").value_or("")] = std::move(sphere);
    }
    const auto sphereOf = [&](const ConfigNode& n, const char* key) -> std::shared_ptr<const SphereBase> {
        const auto it = spheres.find(n.GetValue(key).value_or(""));
        return it == spheres.end() || it->second->tris.empty() ? nullptr : it->second;
    };
    for (const ConfigNode* n : file->GetNodes("MATERIAL")) {
        SpaceObjectMaterial m;
        m.name = n->GetValue("name").value_or("");
        m.shader = n->GetValue("shader").value_or("");
        const auto split = [](const std::string& text, std::string& head, float* out, int count) {
            size_t at = text.find(',');
            head = text.substr(0, at);
            for (int i = 0; i < count && at != std::string::npos; ++i) {
                const size_t next = text.find(',', at + 1);
                dotnet::TryParseSingle(text.substr(at + 1, next == std::string::npos ? next : next - at - 1), out[i]);
                at = next;
            }
        };
        for (const std::string& text : n->GetValues("texture")) {
            SpaceObjectMaterial::Texture t;
            const size_t first = text.find(','), second = text.find(',', first + 1);
            if (second == std::string::npos) continue;
            t.property = text.substr(0, first);
            float numbers[4] = {1, 1, 0, 0};
            split(text.substr(first + 1), t.name, numbers, 4);
            t.scale[0] = numbers[0], t.scale[1] = numbers[1], t.offset[0] = numbers[2], t.offset[1] = numbers[3];
            m.textures.push_back(std::move(t));
        }
        for (const std::string& text : n->GetValues("float")) {
            SpaceObjectMaterial::Number f;
            split(text, f.name, f.value, 1);
            m.floats.push_back(std::move(f));
        }
        for (const std::string& text : n->GetValues("color")) {
            SpaceObjectMaterial::Number c;
            split(text, c.name, c.value, 4);
            m.colors.push_back(std::move(c));
        }
        store.materials[m.name] = std::move(m);
    }
    for (const ConfigNode* n : file->GetNodes("PREFAB")) {
        SpaceObjectPrefab p;
        p.radius = F(*n, "radius");
        const auto visual = spheres.find(n->GetValue("visualSphere").value_or(""));
        if (visual != spheres.end()) p.verts = visual->second->verts;
        p.visual = sphereOf(*n, "visualSphere");
        p.convex = sphereOf(*n, "convexSphere");
        p.optimized = sphereOf(*n, "optimizedCollider");
        p.primaryMaterial = n->GetValue("primaryMaterial").value_or("");
        p.secondaryMaterial = n->GetValue("secondaryMaterial").value_or("");
        for (const ConfigNode* m : n->GetNodes("MOD")) {
            SpaceObjectPrefab::Mod mod;
            mod.type = m->GetValue("type").value_or("");
            mod.enabled = m->GetValue("modEnabled").value_or("") != "False";
            if (m->HasValue("order")) mod.order = static_cast<int>(D(*m, "order"));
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
    // (int)num2 is int.MinValue out of range (a comet's seed with a radiusFactor)
    const double d = v.type == "int" ? static_cast<double>(dotnet::ConvToInt32(value)) : static_cast<double>(value);
    if (v.name == "seed") m.seed = dotnet::ConvToInt32(value);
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

const SpaceObjectMaterial* FindSpaceObjectMaterial(const std::string& name) {
    if (!store.read) Read();
    const auto it = store.materials.find(name);
    return it == store.materials.end() ? nullptr : &it->second;
}

namespace {

// The mods after Generate's draws (ProceduralAsteroid.cs:34, ProceduralComet.cs:30), in the order they are applied
std::vector<SpaceObjectPrefab::Mod> RandomisedMods(const SpaceObjectPrefab& prefab, bool comet, int seed, float radius) {
    UnityRandom& random = UnityRandom::Global();
    random.InitState(seed);
    std::vector<SpaceObjectPrefab::Mod> mods = prefab.mods;
    for (SpaceObjectPrefab::Mod& m : mods)
        for (const SpaceObjectPrefab::Value& v : m.values) {
            float num2 = random.Range(v.minValue, v.maxValue);
            if (v.radiusFactor != 0.0f) num2 = f32store(fx(num2) * (fx(radius) * fx(v.radiusFactor)));
            SetField(m, v, num2);
        }
    // ProceduralComet sorts by PQSMod.order after the draws (the prefabs' orders are distinct)
    if (comet) std::stable_sort(mods.begin(), mods.end(), [](const auto& a, const auto& b) { return a.order < b.order; });
    return mods;
}

// Mod_OnSetup and Mod_Build of every vertex (ProceduralSpaceObject.cs:93 / :139): the vertex heights as floats
std::vector<float> Heights(const std::vector<SpaceObjectPrefab::Mod>& mods, const std::vector<Vector3f>& verts, float radius) {
    // PQSMod_VertexSimplexHeight.cs:28 / PQSMod_VertexSimplexHeightFlatten.cs:36 OnSetup (every mod, enabled or not)
    std::vector<std::unique_ptr<Simplex>> simplex;
    for (const SpaceObjectPrefab::Mod& m : mods) {
        const bool noise = m.type == "PQSMod_VertexSimplexHeight" || m.type == "PQSMod_VertexSimplexHeightFlatten";
        simplex.push_back(noise ? std::make_unique<Simplex>(m.seed, m.octaves, m.persistence, m.frequency) : nullptr);
        if (!noise && m.enabled) log::Warning("WP-38e: the procedural mod " + m.type + " is not ported; the object's shape leaves it out");
    }
    std::vector<float> out;
    out.reserve(verts.size());
    for (const Vector3f& vert : verts) {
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
        out.push_back(static_cast<float>(vertHeight));
    }
    return out;
}

// ProceduralSpaceObject.cs:93 CreateMeshVisual's `volume` and `highestPoint`
float VolumeOf(const std::vector<float>& heights, float radius, float* highestPoint) {
    float volume = 4.18879f, highest = radius, num = 0.0f;
    for (float h : heights) {
        num = f32store(fx(num) + fx(h));
        if (h > highest) highest = h;
    }
    if (num != 0.0f) {
        num = f32store(fx(num) / fx(static_cast<float>(heights.size())));
        volume = f32store(fx(4.1887903f) * fx(num) * fx(num) * fx(num));
    }
    if (highestPoint != nullptr) *highestPoint = highest;
    return volume;
}

// ColorHSV.cs:99 ToColor
void HsvToColor(float h, float s, float v, float a, float out[4]) {
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = a;
    if (s == 0.0f) {
        out[0] = out[1] = out[2] = v;
        return;
    }
    if (v == 0.0f) {
        out[3] = 1.0f;
        return;
    }
    const float num = f32store(fx(h) * fx(6.0f));
    const int num2 = Mathf::FloorToInt(num);
    const float num3 = f32store(fx(num) - fx(static_cast<float>(num2)));
    const float num4 = f32store(fx(v) * (fx(1.0f) - fx(s)));
    const float num5 = f32store(fx(v) * (fx(1.0f) - fx(s) * fx(num3)));
    const float num6 = f32store(fx(v) * (fx(1.0f) - fx(s) * (fx(1.0f) - fx(num3))));
    const float table[8][3] = {{v, num4, num5}, {v, num6, num4}, {num5, v, num4}, {num4, v, num6},
                               {num4, num5, v}, {num6, num4, v}, {v, num4, num5}, {v, num6, num4}};
    if (num2 < -1 || num2 > 6) {
        out[3] = 1.0f;
        return;
    }
    for (int i = 0; i < 3; ++i) out[i] = table[num2 + 1][i];
}

}  // namespace

// ProceduralAsteroid.cs:34 Generate (the volume alone)
float GenerateSpaceObjectVolume(const SpaceObjectPrefab& prefab, int seed, float radius) {
    return VolumeOf(Heights(RandomisedMods(prefab, false, seed, radius), prefab.verts, radius), radius, nullptr);
}

std::shared_ptr<SpaceObjectBody> GenerateSpaceObject(const SpaceObjectPrefab& prefab, bool comet, int seed, float radius, bool optimizeCollider,
                                                     bool secondary) {
    const bool optimized = comet && optimizeCollider && prefab.optimized != nullptr;
    const std::shared_ptr<const SphereBase>& colliderSphere = optimized ? prefab.optimized : prefab.convex;
    if (prefab.visual == nullptr || colliderSphere == nullptr) return nullptr;
    const std::vector<SpaceObjectPrefab::Mod> mods = RandomisedMods(prefab, comet, seed, radius);
    auto body = std::make_shared<SpaceObjectBody>();
    body->comet = comet;
    body->seed = seed;
    body->radius = radius;
    body->secondary = secondary;
    const std::vector<float> heights = Heights(mods, prefab.visual->verts, radius);
    body->volume = VolumeOf(heights, radius, &body->highestPoint);
    body->visual = CreateSphereMesh(*prefab.visual, heights, true);
    // CreatePAsteroid / CreatePComet: the convex mesh is the visual one when both come from the same sphere
    SpaceObjectMesh collider;
    const SpaceObjectMesh* convex = &body->visual;
    if (optimized || colliderSphere != prefab.visual) {
        collider = CreateSphereMesh(*colliderSphere, Heights(mods, colliderSphere->verts, radius), false);
        convex = &collider;
    }
    body->material = secondary && !prefab.secondaryMaterial.empty() ? prefab.secondaryMaterial : prefab.primaryMaterial;
    if (secondary) {
        const float hue = UnityRandom::Global().value();
        const float alpha = UnityRandom::Global().value();
        HsvToColor(hue, 0.684f, 0.992f, alpha, body->emissive);
    }
    // SpaceObjectCollider cuts the convex mesh
    body->solids = BuildSpaceObjectSolids(*convex);
    // Mesh.RecalculateBounds: the middle of the box of the vertices
    if (!convex->vertices.empty()) {
        Vector3f lo = convex->vertices.front(), hi = lo;
        for (const Vector3f& v : convex->vertices) lo = Vector3f::Min(lo, v), hi = Vector3f::Max(hi, v);
        body->centerOffset = (lo + hi) * 0.5f;
    }
    return body;
}

namespace {

// PAsteroid.cs:5 / PComet.cs:5 SetupPartParameters: the part's numbers by size class
void SetupPartParameters(Part& part, UntrackedObjectClass size) {
    struct Row {
        float explosion;
        double maxTemp;
    };
    static constexpr Row rows[] = {{0.15f, 2000.0}, {0.3f, 2500.0}, {0.45f, 2750.0}, {0.6f, 3000.0}, {0.75f, 4000.0},
                                   {0.8f, 4500.0},  {0.85f, 4750.0}, {0.9f, 5000.0},  {0.95f, 5500.0}};
    const int i = static_cast<int>(size);
    const Row row = i >= 0 && i < 9 ? rows[i] : Row{0.75f, 4000.0};
    part.fields.explosionPotential = row.explosion;
    part.fields.maxTemp = row.maxTemp;
}

// ModuleAsteroid.cs:196 / ModuleComet.cs:424 UpdateDragCube (forceProceduralDrag aside: no prefab sets it)
void UpdateDragCube(Part& part, bool comet, UntrackedObjectClass size) {
    if (part.partInfo == nullptr || part.partInfo->partPrefab == nullptr) return;
    int i = static_cast<int>(size);
    if (i < 0 || i >= (comet ? 9 : 5)) i = comet ? 5 : 2;
    part.DragCubes.LoadCube(part.partInfo->partPrefab->DragCubes, std::string("Type") + static_cast<char>('A' + i));
}

}  // namespace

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
    const bool optimize = cometVessel != nullptr && cometVessel->Get<bool>("optimizedCollider");
    const std::shared_ptr<SpaceObjectBody> body =
        GenerateSpaceObject(*prefab, comet, seed, radius, optimize, module.Get<int32_t>("currentState") == 2);
    const float volume = body ? body->volume : GenerateSpaceObjectVolume(*prefab, seed, radius);
    const float mass = f32store(fx(volume) * fx(module.Get<float>("density")));
    objectMass = mass;
    part->fields.mass = mass;
    part->fields.prefabMass = mass;
    if (body == nullptr) return;
    if (auto* object = dynamic_cast<ISpaceObjectMass*>(&module)) object->body = body;
    if (comet) part->fields.CoMOffset = body->centerOffset;  // ModuleComet.cs:183
    if (vessel == nullptr) return;
    const UntrackedObjectClass size = vessel->GetDiscoveryInfo().objectSize();
    SetupPartParameters(*part, size);
    UpdateDragCube(*part, comet, size);
    vessel->UpdateVesselSize();
    // SpaceObjectCollider.GenCoroutine's RandomColor: one draw per solid for its debug colour (frames later in KSP)
    for (size_t i = 0; i < body->solids.size(); ++i) random.onUnitSphere();
}

}  // namespace ksp
