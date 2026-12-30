// WP-09b: see ksp/modules/space_object_mesh.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/modules/space_object_mesh.hpp"

#include <algorithm>
#include <map>
#include <utility>

#include "ksp/dotnet/mono_float.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp {
namespace {

// SphereBaseSO.cs:370 CalculateNormals
std::vector<Vector3f> CalculateNormals(const std::vector<std::array<int, 3>>& tris, const std::vector<Vector3f>& verts) {
    std::vector<Vector3f> face(tris.size()), normals(verts.size());
    for (size_t n = tris.size(); n-- > 0;) {
        const auto& t = tris[n];
        const Vector3f u = verts[static_cast<size_t>(t[1])] - verts[static_cast<size_t>(t[0])];
        const Vector3f w = verts[static_cast<size_t>(t[2])] - verts[static_cast<size_t>(t[0])];
        face[n] = Vector3f::Cross(u, w).normalized();
    }
    for (size_t n = tris.size(); n-- > 0;)
        for (int c : tris[n]) {
            const size_t v = static_cast<size_t>(c);
            normals[v] = (normals[v] + face[n]).normalized();
        }
    return normals;
}

// SpaceObjectCollider.Chunk (SpaceObjectCollider.cs:231)
struct Chunk {
    int i[3];
    Vector3f srfCenter, srfRadial, srfNormal;
    int n01 = -1, n12 = -1, n02 = -1;
    // Chunk.solid and its MarchStep (step.solid, step.slopeScore)
    int solid = -1;
    bool hasStep = false;
    int stepSolid = -1;
    float slopeScore = 0.0f;
};

struct March {
    std::vector<Chunk> chunks;
    std::vector<std::vector<int>> solids;
    std::vector<int> list;  // marchList: the chunk whose step it is

    bool Contains(int solid, int chunk) const {
        const std::vector<int>& s = solids[static_cast<size_t>(solid)];
        return std::find(s.begin(), s.end(), chunk) != s.end();
    }
    void Unlist(int chunk) {
        const auto it = std::find(list.begin(), list.end(), chunk);
        if (it != list.end()) list.erase(it);
    }
    bool TestWedge(int n, int solid) const {  // SpaceObjectCollider.cs:670
        return n >= 0 && chunks[static_cast<size_t>(n)].hasStep && chunks[static_cast<size_t>(n)].stepSolid == solid;
    }
    // SpaceObjectCollider.cs:260 GetSlope
    float Slope(const Chunk& c, const Chunk& t) const {
        return Vector3f::Dot(Vector3f::Cross((t.srfCenter - c.srfCenter).normalized(), c.srfRadial), Vector3f::Cross(t.srfNormal, c.srfNormal));
    }
    // SpaceObjectCollider.cs:602 MarchEdge with :643 TestEdge (clustering on, minScore 0: the fields of a component added at run time)
    void MarchEdge(int n, int step) {
        if (n < 0) return;  // an open mesh would throw in C#; a sphere is closed
        const int solid = chunks[static_cast<size_t>(step)].stepSolid;
        if (n == step || Contains(solid, n)) return;  // Ignore
        Chunk& nb = chunks[static_cast<size_t>(n)];
        float num = -1.0f;
        if (TestWedge(nb.n01, solid)) num += 1.0f;
        if (TestWedge(nb.n02, solid)) num += 1.0f;
        if (TestWedge(nb.n12, solid)) num += 1.0f;
        const float score = Mathf::Max(Slope(chunks[static_cast<size_t>(step)], nb), num);
        if (score > 0.0f && solids[static_cast<size_t>(solid)].size() < 200) {
            if (!nb.hasStep) {
                nb.hasStep = true;
                nb.stepSolid = solid;
                nb.slopeScore = score;
                list.insert(list.begin(), n);
            } else if (score > chunks[static_cast<size_t>(step)].slopeScore) {
                nb.slopeScore = score;
                nb.stepSolid = solid;
                Unlist(n);
                list.insert(list.begin(), n);
            }
        } else if (!nb.hasStep) {  // Exclude
            solids.emplace_back();
            nb.hasStep = true;
            nb.stepSolid = static_cast<int>(solids.size()) - 1;
            nb.slopeScore = 0.0f;
            list.push_back(n);
        }
    }
    void MarchNext(int step) {  // SpaceObjectCollider.cs:587
        Chunk& c = chunks[static_cast<size_t>(step)];
        if (c.solid >= 0) {
            std::vector<int>& old = solids[static_cast<size_t>(c.solid)];
            const auto it = std::find(old.begin(), old.end(), step);
            if (it != old.end()) old.erase(it);
            c.solid = -1;
        }
        const int solid = c.stepSolid;
        if (!Contains(solid, step)) solids[static_cast<size_t>(solid)].push_back(step);
        c.solid = solid;
        MarchEdge(c.n01, step);
        MarchEdge(chunks[static_cast<size_t>(step)].n02, step);
        MarchEdge(chunks[static_cast<size_t>(step)].n12, step);
        Unlist(step);
    }
};

// Mathfx.GetWeightedAvgVector3 with unit weights, over one vector of each chunk
Vector3f Average(const std::vector<Chunk>& chunks, const std::vector<int>& of, Vector3f Chunk::* member) {
    Vector3f sum;
    float num = 0.0f;
    for (size_t k = of.size(); k-- > 0;) {
        sum += chunks[static_cast<size_t>(of[k])].*member * 1.0f;
        num = f32store(fx(num) + fx(1.0f));
    }
    return num != 0.0f ? sum / num : sum;
}

// `srfRadial * Mathf.Sqrt(x)` then `* 0.95f` of the two extra vertices: two float products
Vector3f Inner(const Vector3f& radial, float sqr) { return radial * Mathf::Sqrt(sqr) * 0.95f; }

float Min3(const std::vector<Vector3f>& v) { return Mathf::Min(Mathf::Min(v[0].sqrMagnitude(), v[1].sqrMagnitude()), v[2].sqrMagnitude()); }

// SpaceObjectCollider.cs:72 BuildCompositeMesh
SpaceObjectSolid BuildCompositeMesh(const std::vector<Chunk>& chunks, const std::vector<int>& of, const SpaceObjectMesh& src) {
    SpaceObjectSolid s;
    std::vector<int> list;
    const int count = static_cast<int>(of.size());
    s.triangles.assign(count == 1 ? 12u : static_cast<size_t>(count) * 3 + 3, 0);
    int num = 0;
    for (int ci : of) {
        for (int k = 0; k < 3; k++) {
            const int v = chunks[static_cast<size_t>(ci)].i[k];
            auto it = std::find(list.begin(), list.end(), v);
            if (it == list.end()) it = list.insert(list.end(), v);
            s.triangles[static_cast<size_t>(num + k)] = static_cast<int>(it - list.begin());
        }
        num += 3;
    }
    const auto at = [](const std::vector<Vector3f>& v, int i) { return v[static_cast<size_t>(i)]; };
    if (count == 1) {
        const Vector3f radial = chunks[static_cast<size_t>(of[0])].srfRadial;
        s.vertices = {at(src.vertices, list[0]), at(src.vertices, list[1]), at(src.vertices, list[2]), radial};
        s.vertices[3] *= Mathf::Sqrt(Min3(s.vertices)) * 0.95f;  // one float product first (:105)
        const int rest[9] = {3, 0, 1, 3, 1, 2, 3, 2, 0};
        for (int k = 0; k < 9; k++) s.triangles[static_cast<size_t>(num + k)] = rest[k];
        s.normals = {at(src.normals, list[0]), at(src.normals, list[1]), at(src.normals, list[2]), -radial};
        return s;
    }
    s.vertices.resize(list.size() + 1);
    s.normals.resize(list.size() + 1);
    for (size_t j = 0; j < list.size(); j++) {
        s.vertices[j] = at(src.vertices, list[j]);
        s.normals[j] = at(src.normals, list[j]);
    }
    float num3 = 3.40282347e38f;
    for (int c2 = count; c2-- > 0;) {
        const float sqr = chunks[static_cast<size_t>(of[static_cast<size_t>(c2)])].srfCenter.sqrMagnitude();
        if (static_cast<float>(num) < num3) num3 = sqr;  // `num`, not `sqr`: as the C# (:141)
    }
    const Vector3f radial = Average(chunks, of, &Chunk::srfRadial);
    s.vertices.back() = Inner(radial, num3);
    s.normals.back() = -radial;
    num = static_cast<int>(s.vertices.size()) - 1;  // the triangle is written at the VERTEX count, over a chunk's (:149)
    s.triangles[static_cast<size_t>(num)] = 3;
    s.triangles[static_cast<size_t>(num) + 1] = 0;
    s.triangles[static_cast<size_t>(num) + 2] = 1;
    return s;
}

// SpaceObjectCollider.cs:727 fix_multi_shared_edges, for one solid
void FixMultiSharedEdges(const std::vector<Chunk>& chunks, const std::vector<int>& of, SpaceObjectSolid& s) {
    bool flag = false, flag2 = false;
    if (of.size() > 2) {
        const int triangles = static_cast<int>(s.triangles.size()) / 3;
        for (size_t i = 0; i + 2 < s.triangles.size(); i += 3)
            if (s.triangles[i] == s.triangles[i + 1] && s.triangles[i] == s.triangles[i + 2] && triangles < 5) {
                flag = true;
                break;
            }
        std::vector<std::array<int, 3>> seen;
        for (size_t j = 0; j + 2 < s.triangles.size(); j += 3) {
            const std::array<int, 3> item = {s.triangles[j], s.triangles[j + 1], s.triangles[j + 2]};
            if (std::find(seen.begin(), seen.end(), item) != seen.end()) {
                flag2 = true;
                break;
            }
            seen.push_back(item);
        }
    } else {
        flag = flag2 = true;
    }
    if (!(flag && flag2)) return;
    s.vertices.emplace_back();
    s.normals.emplace_back();
    s.vertices.back() = Inner(chunks[static_cast<size_t>(of[0])].srfRadial, Min3(s.vertices));
    s.triangles.push_back(static_cast<int>(s.vertices.size()) - 1);
    s.triangles.push_back(0);
    s.triangles.push_back(1);
    s.normals.back() = -Average(chunks, of, &Chunk::srfRadial);
}

}  // namespace

// SphereBaseSO.cs:305 CreateMesh
SpaceObjectMesh CreateSphereMesh(const SphereBase& sphere, const std::vector<float>& lengths, bool createUV) {
    SpaceObjectMesh m;
    const size_t n = sphere.verts.size();
    m.vertices.resize(n);
    float num = 3.40282347e38f, num2 = -3.40282347e38f;
    for (size_t v = n; v-- > 0;) {
        const float length = lengths[v];
        m.vertices[v] = sphere.verts[v] * length;
        if (length < num) num = length;
        if (length > num2) num2 = length;
    }
    m.normals = CalculateNormals(sphere.tris, m.vertices);
    if (createUV) {
        float num5 = f32store(fx(num2) - fx(num));
        if (num5 == 0.0f) num5 = 1.0f;
        m.uv.resize(n);
        for (size_t v = n; v-- > 0;) {
            m.uv[v].x = f32store(fx(1.0f) - fx(Vector3f::Dot(sphere.verts[v], m.normals[v])));
            m.uv[v].y = f32store((fx(lengths[v]) - fx(num)) / fx(num5));
        }
    }
    m.triangles.reserve(sphere.tris.size() * 3);
    for (size_t t = sphere.tris.size(); t-- > 0;)
        for (int c : sphere.tris[t]) m.triangles.push_back(c);
    return m;
}

std::vector<SpaceObjectSolid> BuildSpaceObjectSolids(const SpaceObjectMesh& mesh) {
    March march;
    const size_t count = mesh.triangles.size() / 3;
    if (count == 0) return {};
    march.chunks.resize(count);
    // SpaceObjectCollider.cs:246 Chunk (the origin is Vector3.zero)
    for (size_t t = 0; t < count; t++) {
        Chunk& c = march.chunks[t];
        for (int k = 0; k < 3; k++) c.i[k] = mesh.triangles[t * 3 + static_cast<size_t>(k)];
        const Vector3f p0 = mesh.vertices[static_cast<size_t>(c.i[0])], p1 = mesh.vertices[static_cast<size_t>(c.i[1])],
                       p2 = mesh.vertices[static_cast<size_t>(c.i[2])];
        c.srfCenter = (p0 + p1 + p2) / 3.0f;
        c.srfRadial = c.srfCenter.normalized();
        c.srfNormal = Vector3f::Cross(p1 - p0, p2 - p0).normalized();
    }
    // SpaceObjectCollider.cs:709 LinkChunks: every other chunk's three edges are offered to SetNeighbour and the last match stays. The same,
    // without the square of the count: per edge the highest two chunk numbers that have it.
    std::map<std::pair<int, int>, std::pair<int, int>> edges;  // edge -> (last, the one before)
    const auto edge = [](int a, int b) { return a < b ? std::make_pair(a, b) : std::make_pair(b, a); };
    for (size_t t = 0; t < count; t++) {
        const Chunk& c = march.chunks[t];
        for (const auto& [a, b] : {std::make_pair(0, 1), std::make_pair(1, 2), std::make_pair(0, 2)}) {
            auto& e = edges.try_emplace(edge(c.i[a], c.i[b]), -1, -1).first->second;
            if (e.first != static_cast<int>(t)) e = {static_cast<int>(t), e.first};
        }
    }
    for (size_t t = 0; t < count; t++) {
        Chunk& c = march.chunks[t];
        const auto other = [&](int a, int b) {
            const auto& e = edges.at(edge(c.i[a], c.i[b]));
            return e.first != static_cast<int>(t) ? e.first : e.second;
        };
        c.n01 = other(0, 1);
        c.n12 = other(1, 2);
        c.n02 = other(0, 2);
    }
    march.solids.emplace_back();
    march.chunks[0].hasStep = true;
    march.chunks[0].stepSolid = 0;
    march.list.push_back(0);
    while (!march.list.empty()) march.MarchNext(march.list.front());
    std::vector<std::vector<int>>& solids = march.solids;
    solids.erase(std::remove_if(solids.begin(), solids.end(), [](const std::vector<int>& s) { return s.empty(); }), solids.end());
    std::vector<SpaceObjectSolid> out;
    out.reserve(solids.size());
    for (const std::vector<int>& of : solids) out.push_back(BuildCompositeMesh(march.chunks, of, mesh));
    for (size_t k = out.size(); k-- > 0;) FixMultiSharedEdges(march.chunks, solids[k], out[k]);
    return out;
}

}  // namespace ksp
