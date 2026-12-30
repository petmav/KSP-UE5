// WP-09b: the candidate of tests/data/wp09b/space_object_mesh.json (tools/wp09b/reference.py): meshes and colliders of the game's own
// asteroid and comet prefabs (testdata/space_objects/prefabs.cfg) for given seeds. Inputs are the prefab name, the seed and the flags.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "datasets.hpp"
#include "golden_json.hpp"
#include "ksp/modules/space_object_prefabs.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/simplex.hpp"

namespace {

struct Fnv {
    uint64_t h = 0xCBF29CE484222325ull;
    template <class T>
    void Add(const T& value) {
        unsigned char bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        for (unsigned char b : bytes) h = (h ^ b) * 0x100000001B3ull;
    }
    void Add(const ksp::Vector3f& v) { Add(v.x), Add(v.y), Add(v.z); }
    void Add(const ksp::Vector2f& v) { Add(v.x), Add(v.y); }
    template <class T>
    Fnv& All(const std::vector<T>& v) {
        for (const T& e : v) Add(e);
        return *this;
    }
    std::string Hex() const {
        char text[17];
        std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(h));
        return text;
    }
};

struct Case {
    std::string name, prefab;
    int seed;
    bool comet, optimize, secondary;
};

std::vector<Case> Cases() {
    std::vector<Case> out;
    const std::string letters = "ABCDEFGHI";
    for (int i = 0; i < 9; ++i) out.push_back({std::string("A") + letters[i], std::string("PA_") + letters[i], 1000 + 77 * i, false, false, false});
    for (int i = 0; i < 9; ++i) out.push_back({std::string("C") + letters[i], std::string("PC_") + letters[i], -4000 - 91 * i, true, false, false});
    const std::string optimized = "ACEGI";
    for (int i = 0; i < 5; ++i) out.push_back({std::string("opt_") + optimized[i], std::string("PC_") + optimized[i], 31 + i, true, true, false});
    out.push_back({"glow_A", "PA_A", 1670586588, false, false, true});
    out.push_back({"glow_C", "PC_B", 107093222, true, true, true});
    return out;
}

int RunSpaceObjectMesh(const RunnerOptions& opt) {
    using golden::ColType;
    golden::Table body("body", "body"), vertices("vertices", "vertices"), solids("solids", "solids"), solidVertices("solid_vertices", "solid_vertices");
    body.key = {"case"};
    body.Col("case", ColType::Str).Col("prefab", ColType::Str).Col("seed", ColType::I64);
    for (const char* c : {"radius", "volume", "highest", "com_x", "com_y", "com_z", "glow_r", "glow_g", "glow_b", "glow_a"}) body.Col(c, ColType::F32);
    for (const char* c : {"vertices", "triangles", "solids"}) body.Col(c, ColType::I64);
    for (const char* c : {"positions", "normals", "uv", "index", "solid_positions", "solid_normals", "solid_index"}) body.Col(c, ColType::Str);
    vertices.key = {"i"};
    vertices.Col("i", ColType::I64);
    for (const char* c : {"x", "y", "z", "nx", "ny", "nz", "u", "v"}) vertices.Col(c, ColType::F32);
    solids.key = {"solid"};
    solids.Col("solid", ColType::I64).Col("vertices", ColType::I64).Col("triangles", ColType::I64).Col("index", ColType::Str);
    solidVertices.key = {"solid", "i"};
    solidVertices.Col("solid", ColType::I64).Col("i", ColType::I64);
    for (const char* c : {"x", "y", "z", "nx", "ny", "nz"}) solidVertices.Col(c, ColType::F32);

    ksp::SetSpaceObjectPrefabRoot(opt.harness + "/../core/testdata");
    ksp::Simplex::StaticPermutation()[255] = 180;  // Simplex.cs:23, as the reference
    for (const Case& k : Cases()) {
        const ksp::SpaceObjectPrefab* prefab = ksp::FindSpaceObjectPrefab(k.prefab);
        if (prefab == nullptr) return 1;
        ksp::UnityRandom& random = ksp::UnityRandom::Global();
        random.InitState(k.seed);
        const float radius = ksp::f32store(ksp::fx(prefab->radius) * ksp::fx(random.Range(0.75f, 1.25f)));
        const auto b = ksp::GenerateSpaceObject(*prefab, k.comet, k.seed, radius, k.optimize, k.secondary);
        if (b == nullptr) return 1;
        Fnv positions, normals, uv, index, solidPositions, solidNormals, solidIndex;
        positions.All(b->visual.vertices);
        normals.All(b->visual.normals);
        uv.All(b->visual.uv);
        index.All(b->visual.triangles);
        for (const ksp::SpaceObjectSolid& s : b->solids) {
            solidPositions.All(s.vertices);
            solidNormals.All(s.normals);
            solidIndex.All(s.triangles);
        }
        body.Add({k.name, k.prefab, k.seed, b->radius, b->volume, b->highestPoint, b->centerOffset.x, b->centerOffset.y, b->centerOffset.z,
                  b->emissive[0], b->emissive[1], b->emissive[2], b->emissive[3], b->visual.vertices.size(), b->visual.triangles.size() / 3,
                  b->solids.size(), positions.Hex(), normals.Hex(), uv.Hex(), index.Hex(), solidPositions.Hex(), solidNormals.Hex(), solidIndex.Hex()});
        if (k.name != "AA") continue;
        const ksp::SpaceObjectMesh& m = b->visual;
        for (size_t i = 0; i < m.vertices.size(); ++i)
            vertices.Add({i, m.vertices[i].x, m.vertices[i].y, m.vertices[i].z, m.normals[i].x, m.normals[i].y, m.normals[i].z, m.uv[i].x, m.uv[i].y});
        for (size_t n = 0; n < b->solids.size(); ++n) {
            const ksp::SpaceObjectSolid& s = b->solids[n];
            std::string text;
            for (size_t i = 0; i < s.triangles.size(); ++i) text += (i ? " " : "") + std::to_string(s.triangles[i]);
            solids.Add({n, s.vertices.size(), s.triangles.size() / 3, text});
            for (size_t i = 0; i < s.vertices.size(); ++i)
                solidVertices.Add({n, i, s.vertices[i].x, s.vertices[i].y, s.vertices[i].z, s.normals[i].x, s.normals[i].y, s.normals[i].z});
        }
    }
    ksp::SetSpaceObjectPrefabRoot("");

    golden::File g;
    g.dataset = "wp09b_space_object_mesh";
    g.description = "asteroid and comet meshes and colliders";
    g.tables = {body, vertices, solids, solidVertices};
    return WriteCandidate(opt, g, "wp09b_space_object_mesh/wp09b_space_object_mesh.json");
}

}  // namespace

KSP_GOLDEN_DATASET("wp09b_space_object_mesh", 955, RunSpaceObjectMesh);
