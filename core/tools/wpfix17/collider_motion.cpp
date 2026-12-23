// WP-FIX-17, local listing (not a test): which colliders of the parts of a game install can move or be switched off, and by which module.
//
//   collider_motion <game_root> <data_dir> <scratch dir> <out.tsv> [part]
//
// With `part`: only that part's solid colliders at both ends of its first clip, as the first surface met by rays along -z and +z of the part (x = 0, a ray every
// 0.25 m of y): the floor and the roof of a bay, to place something in it.
//
// For every part with a readable model, one row per collider and cause:
//   part, category, module.field = value (every MODULE value of the part's cfg that names a clip or a transform of the model), cause (clip / transform),
//   collider path, kind, trigger, tag, layer, largest displacement of the collider's points over the clip (m), "scaled" when the clip changes its size.
// "transform" rows name a transform with a collider at or below it: whether the module moves it, switches it or only reads it is the module's code.
// It reads the install and writes only derived facts (names and distances) to <out.tsv>. The table in core/STATUS.md (WP-FIX-17) was made from it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/host/host_internal.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/vessel_physics.hpp"

namespace {

using ksp::Vector3f;
using ksp::mu::PartColliderShape;

const char* KindName(ksp::mu::ColliderKind k) {
    switch (k) {
        case ksp::mu::ColliderKind::Box: return "box";
        case ksp::mu::ColliderKind::Sphere: return "sphere";
        case ksp::mu::ColliderKind::Capsule: return "capsule";
        case ksp::mu::ColliderKind::Mesh: return "mesh";
        default: return "wheel";
    }
}

// points of the shape in part space: the mesh vertices, else the centre and the ends of the node's axes at the shape's size
std::vector<Vector3f> Points(const PartColliderShape& s) {
    if (s.kind == ksp::mu::ColliderKind::Mesh) return s.vertices;
    std::vector<Vector3f> out{s.center};
    const Vector3f h = s.kind == ksp::mu::ColliderKind::Box ? s.halfExtents : Vector3f(s.radius, s.radius, s.radius);
    for (const Vector3f& a : {Vector3f(h.x, 0, 0), Vector3f(0, h.y, 0), Vector3f(0, 0, h.z)}) {
        const Vector3f r = ksp::mu::RotateNative(s.nodeRotation, a);
        out.push_back(s.center + r);
        out.push_back(s.center - r);
    }
    return out;
}

float Moved(const PartColliderShape& a, const PartColliderShape& b) {
    const std::vector<Vector3f> p = Points(a), q = Points(b);
    float m = 0.0f;
    for (size_t i = 0; i < p.size() && i < q.size(); ++i) m = std::max(m, (p[i] - q[i]).magnitude());
    return m;
}

bool Scaled(const PartColliderShape& a, const PartColliderShape& b) {
    const Vector3f d = a.nodeScale - b.nodeScale;
    return std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 1e-4f;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: collider_motion <game_root> <data_dir> <scratch dir> <out.tsv>\n");
        return 2;
    }
    using namespace ksp;
    host::GameConfig cfg;
    cfg.gameRoot = argv[1];
    cfg.dataDir = argv[2];
    cfg.savesDir = std::string(argv[3]) + "/ksp/saves";
    std::string error;
    if (!host::GameProcess::Init(cfg, error) || !host::GameProcess::LoadDatabase(nullptr, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (argc > 5) {
        for (const auto& up : host::ProcessGameData().parts.loadedParts) {
            if (!up || up->name != argv[5]) continue;
            const auto proto = host::GameProcess::Prototype(host::GameProcess::ModelId(up->name));
            if (!proto || !proto->Valid() || proto->rig.Animations().empty()) continue;
            for (int end = 0; end < 2; ++end) {
                mu::PartModelRig rig = proto->rig;
                rig.SampleClip(0, 0, end == 0 ? 0.0f : rig.Animations()[0].chunk->clips[0].Length());
                const std::vector<physics::ColliderProxy> solid = physics::ProxiesFromShapes(rig.Colliders());
                std::printf("%s, clip at %d: y, first surface along -z, along +z (from the axis)\n", up->name.c_str(), end);
                for (double y = -7.0; y <= 7.0; y += 0.25) {
                    double at[2] = {99.0, 99.0};
                    for (int way = 0; way < 2; ++way)
                        for (const physics::ColliderProxy& c : solid) {
                            double d = 0.0;
                            Vector3d n;
                            if (physics::ShapeRayCast({physics::ShapeOf(c), Vector3d(c.center), QuaternionD(c.rotation)}, Vector3d(0.0, y, 0.0),
                                                      Vector3d(0.0, 0.0, way == 0 ? -1.0 : 1.0), at[way], d, n))
                                at[way] = std::min(at[way], d);
                        }
                    if (at[0] < 99.0 || at[1] < 99.0) std::printf("%6.2f %7.3f %7.3f\n", y, at[0], at[1]);
                }
            }
        }
        host::GameProcess::Shutdown();
        return 0;
    }
    std::ofstream out(argv[4], std::ios::binary);
    out << "part\tcategory\tmodule\tcause\tcollider\tkind\ttrigger\ttag\tlayer\tmoved_m\tscaled\n";
    int parts = 0, withColliders = 0, rows = 0;
    for (const auto& up : host::ProcessGameData().parts.loadedParts) {
        if (!up || !up->partPrefab) continue;
        const auto proto = host::GameProcess::Prototype(host::GameProcess::ModelId(up->name));
        if (!proto || !proto->Valid()) continue;
        ++parts;
        const mu::PartModelRig& prefab = proto->rig;
        const std::vector<PartColliderShape> rest = prefab.Colliders();
        if (rest.empty()) continue;
        ++withColliders;
        struct Use {
            std::string module, value;
        };
        std::vector<Use> uses;
        const auto collect = [&](const ConfigNode& n, const std::string& where, const auto& self) -> void {
            for (const ConfigNode::Value& v : n.values()) {
                if (v.name == "name" && n.name == "MODULE") continue;
                if (n.name == "GAMEOBJECTS") {  // PartVariant: the GameObject's name = shown or not
                    uses.push_back({where + "=" + v.name, v.name});
                    continue;
                }
                const std::string text = v.value;  // some fields hold lists ("a, b"): each entry
                size_t at = 0;
                while (at <= text.size()) {
                    const size_t comma = std::min(text.find(',', at), text.size());
                    std::string one = text.substr(at, comma - at);
                    one.erase(0, std::min(one.find_first_not_of(" \t"), one.size()));
                    one.erase(one.find_last_not_of(" \t") + 1);
                    if (!one.empty()) uses.push_back({where + "." + v.name + "=" + one, one});
                    at = comma + 1;
                }
            }
            for (const auto& c : n.nodes()) self(*c, where + "." + c->name, self);
        };
        if (up->partConfig)
            for (const ConfigNode* m : up->partConfig->GetNodes("MODULE")) collect(*m, m->GetValue("name").value_or("?"), collect);
        const auto row = [&](const std::string& module, const char* cause, const PartColliderShape& s, float moved, bool scaled) {
            ++rows;
            char number[32];
            std::snprintf(number, sizeof number, "%.4f", static_cast<double>(moved));
            out << up->name << '\t' << static_cast<int>(up->category) << '\t' << module << '\t' << cause << '\t' << s.path << '\t' << KindName(s.kind) << '\t'
                << (s.trigger ? 1 : 0) << '\t' << s.tag << '\t' << s.layer << '\t' << number << '\t' << (scaled ? 1 : 0) << '\n';
        };
        // the clips
        for (size_t a = 0; a < prefab.Animations().size(); ++a) {
            const mu::RigAnimation& ra = prefab.Animations()[a];
            for (size_t c = 0; c < ra.chunk->clips.size(); ++c) {
                mu::PartModelRig rig = prefab;
                const float length = ra.chunk->clips[c].Length();
                std::vector<PartColliderShape> first;
                std::vector<float> moved(rest.size(), 0.0f);
                std::vector<bool> scaled(rest.size(), false);
                for (int k = 0; k <= 20; ++k) {
                    rig.SampleClip(static_cast<int>(a), static_cast<int>(c), length * static_cast<float>(k) / 20.0f);
                    const std::vector<PartColliderShape> now = rig.Colliders();
                    if (k == 0) first = now;
                    for (size_t i = 0; i < now.size() && i < first.size(); ++i) {
                        moved[i] = std::max(moved[i], Moved(first[i], now[i]));
                        scaled[i] = scaled[i] || Scaled(first[i], now[i]);
                    }
                }
                std::string user;
                for (const Use& u : uses)
                    if (u.value == ra.chunk->clips[c].name) user += (user.empty() ? "" : "; ") + u.module;
                if (user.empty()) user = "(no module) " + ra.chunk->clips[c].name;
                for (size_t i = 0; i < moved.size(); ++i)
                    if (moved[i] > 1e-4f || scaled[i]) row(user, "clip", rest[i], moved[i], scaled[i]);
            }
        }
        // the transforms a module names
        for (const Use& u : uses) {
            const std::vector<int> nodes = prefab.FindAll(u.value);
            for (int n : nodes) {
                std::string path;
                for (int i = n; i >= 0; i = prefab.At(i).parent) path = path.empty() ? prefab.At(i).name : prefab.At(i).name + "/" + path;
                for (const PartColliderShape& s : rest)
                    if (s.path == path || s.path.compare(0, path.size() + 1, path + "/") == 0) row(u.module, "transform", s, 0.0f, false);
            }
        }
    }
    std::printf("%d parts with a readable model, %d with colliders, %d rows\n", parts, withColliders, rows);
    out.close();
    host::GameProcess::Shutdown();
    return 0;
}
