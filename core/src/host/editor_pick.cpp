// WP-41a: see include/ksp/host/editor_pick.hpp.
#include "ksp/host/editor_pick.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

#include "ksp/dotnet/math.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_model_rig.hpp"
#include "ksp/physics/physics_world.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/unity/quaternion_native.hpp"

namespace ksp::host {

namespace {

constexpr double kEps = 1e-12;

double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void Put(double out[3], const Vector3f& v) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

// Transform.InverseTransformPoint / InverseTransformDirection of a part (unit scale), in double
void ToPart(const PartTransform& t, const Vector3f& world, bool point, double out[3]) {
    const double q[4] = {-static_cast<double>(t.rotation.x), -static_cast<double>(t.rotation.y), -static_cast<double>(t.rotation.z), static_cast<double>(t.rotation.w)};
    const double v[3] = {static_cast<double>(world.x) - (point ? t.position.x : 0.0f), static_cast<double>(world.y) - (point ? t.position.y : 0.0f),
                         static_cast<double>(world.z) - (point ? t.position.z : 0.0f)};
    // v + 2 q x (q x v + w v)
    const double cx = q[1] * v[2] - q[2] * v[1] + q[3] * v[0];
    const double cy = q[2] * v[0] - q[0] * v[2] + q[3] * v[1];
    const double cz = q[0] * v[1] - q[1] * v[0] + q[3] * v[2];
    out[0] = v[0] + 2.0 * (q[1] * cz - q[2] * cy);
    out[1] = v[1] + 2.0 * (q[2] * cx - q[0] * cz);
    out[2] = v[2] + 2.0 * (q[0] * cy - q[1] * cx);
}

// the far / near roots of |o + t d - c|^2 = r^2 (|d| = 1), from outside only
bool RaySphere(const double o[3], const double d[3], const double c[3], double r, double& t) {
    const double m[3] = {o[0] - c[0], o[1] - c[1], o[2] - c[2]};
    const double b = Dot(m, d), cc = Dot(m, m) - r * r;
    if (cc <= 0.0 || b >= 0.0) return false;  // inside, or pointing away
    const double disc = b * b - cc;
    if (disc < 0.0) return false;
    t = -b - dotnet::Math::Sqrt(disc);
    return t >= 0.0;
}

}  // namespace

bool PickShape::Ray(const double o[3], const double d[3], double maxT, double& t, double n[3]) const {
    // the bounding sphere: the nearest approach of the ray to c
    const double m[3] = {c[0] - o[0], c[1] - o[1], c[2] - o[2]};
    const double along = Dot(m, d), mm = Dot(m, m);
    if (mm > bound * bound && (along < 0.0 || mm - along * along > bound * bound)) return false;
    switch (kind) {
        case 0: {
            double tEnter = -std::numeric_limits<double>::infinity(), tExit = std::numeric_limits<double>::infinity();
            int axisHit = -1;
            double sign = 0.0;
            for (int i = 0; i < 3; ++i) {
                const double po = -Dot(m, axis[i]), pd = Dot(d, axis[i]);
                if (std::fabs(pd) < kEps) {
                    if (std::fabs(po) > h[i]) return false;
                    continue;
                }
                const double t0 = ((pd > 0.0 ? -h[i] : h[i]) - po) / pd, t1 = ((pd > 0.0 ? h[i] : -h[i]) - po) / pd;
                if (t0 > tEnter) {
                    tEnter = t0;
                    axisHit = i;
                    sign = pd > 0.0 ? -1.0 : 1.0;
                }
                tExit = std::min(tExit, t1);
            }
            if (axisHit < 0 || tEnter > tExit || tEnter < 0.0 || tEnter > maxT) return false;
            t = tEnter;
            for (int k = 0; k < 3; ++k) n[k] = sign * axis[axisHit][k];
            return true;
        }
        case 1: {
            if (!RaySphere(o, d, c, r, t) || t > maxT) return false;
            for (int k = 0; k < 3; ++k) n[k] = (o[k] + t * d[k] - c[k]) / r;
            return true;
        }
        case 2: {
            const double* a = axis[0];
            const double oa = -Dot(m, a), da = Dot(d, a);
            const double clamped = std::max(-half, std::min(half, oa));
            const double q[3] = {-m[0] - clamped * a[0], -m[1] - clamped * a[1], -m[2] - clamped * a[2]};
            if (Dot(q, q) <= r * r) return false;  // the origin is inside
            double best = std::numeric_limits<double>::infinity();
            double foot = 0.0;
            // the cylinder's side
            const double op[3] = {-m[0] - oa * a[0], -m[1] - oa * a[1], -m[2] - oa * a[2]};
            const double dp[3] = {d[0] - da * a[0], d[1] - da * a[1], d[2] - da * a[2]};
            const double A = Dot(dp, dp), B = Dot(op, dp), C = Dot(op, op) - r * r;
            if (A > kEps && B * B - A * C >= 0.0) {
                const double ts = (-B - dotnet::Math::Sqrt(B * B - A * C)) / A;
                const double z = oa + ts * da;
                if (ts >= 0.0 && std::fabs(z) <= half) {
                    best = ts;
                    foot = z;
                }
            }
            for (int e = -1; e <= 1; e += 2) {
                const double ec[3] = {c[0] + e * half * a[0], c[1] + e * half * a[1], c[2] + e * half * a[2]};
                double ts = 0.0;
                if (RaySphere(o, d, ec, r, ts) && ts < best) {
                    best = ts;
                    foot = e * half;
                }
            }
            if (!(best <= maxT)) return false;
            t = best;
            for (int k = 0; k < 3; ++k) n[k] = (o[k] + t * d[k] - c[k] - foot * a[k]) / r;
            return true;
        }
        default: {
            double tEnter = -std::numeric_limits<double>::infinity(), tExit = std::numeric_limits<double>::infinity();
            const Plane* hit = nullptr;
            for (const Plane& p : planes) {
                const double dist = Dot(p.n, o) - p.d, dn = Dot(p.n, d);
                if (std::fabs(dn) < kEps) {
                    if (dist > 0.0) return false;
                    continue;
                }
                const double tp = -dist / dn;
                if (dn < 0.0) {
                    if (tp > tEnter) {
                        tEnter = tp;
                        hit = &p;
                    }
                } else {
                    tExit = std::min(tExit, tp);
                }
                if (tEnter > tExit) return false;
            }
            if (hit == nullptr || tEnter < 0.0 || tEnter > maxT) return false;
            t = tEnter;
            for (int k = 0; k < 3; ++k) n[k] = hit->n[k];
            return true;
        }
    }
}

PickShape PickShape::From(const mu::PartColliderShape& s) {
    PickShape p;
    const size_t slash = s.path.rfind('/');
    p.name = slash == std::string::npos ? s.path : s.path.substr(slash + 1);
    p.tag = s.tag;
    p.layer = s.layer;
    const Vector3f unit[3] = {Vector3f(1.0f, 0.0f, 0.0f), Vector3f(0.0f, 1.0f, 0.0f), Vector3f(0.0f, 0.0f, 1.0f)};
    switch (s.kind) {
        case mu::ColliderKind::Sphere:
            p.kind = 1;
            Put(p.c, s.center);
            p.r = p.bound = s.radius;
            return p;
        case mu::ColliderKind::Capsule:
            p.kind = 2;
            Put(p.c, s.center);
            Put(p.axis[0], mu::RotateNative(s.nodeRotation, unit[std::max(0, std::min(2, static_cast<int>(s.axis)))]));
            p.r = s.radius;
            p.half = s.halfCylinder;
            p.bound = p.r + p.half;
            return p;
        case mu::ColliderKind::Mesh: {
            for (const physics::HullPlane& pl : physics::ConvexHullPlanes(s.vertices)) {
                PickShape::Plane q{};
                Put(q.n, pl.normal);
                q.d = pl.distance;
                p.planes.push_back(q);
            }
            Vector3f lo(3.4e38f, 3.4e38f, 3.4e38f), hi(-3.4e38f, -3.4e38f, -3.4e38f);
            for (const Vector3f& v : s.vertices) {
                lo = Vector3f(std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z));
                hi = Vector3f(std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z));
            }
            if (s.vertices.empty()) lo = hi = s.nodePosition;
            for (int k = 0; k < 3; ++k) p.axis[k][k] = 1.0;
            Put(p.c, (lo + hi) * 0.5f);
            Put(p.h, (hi - lo) * 0.5f);
            p.bound = dotnet::Math::Sqrt(Dot(p.h, p.h)) + 1e-3;
            p.kind = p.planes.empty() ? 0 : 3;  // no hull (flat or too many points): the box of the vertices, as the physics does
            return p;
        }
        case mu::ColliderKind::Box:
        default:
            p.kind = 0;
            Put(p.c, s.center);
            for (int k = 0; k < 3; ++k) Put(p.axis[k], mu::RotateNative(s.nodeRotation, unit[k]));
            Put(p.h, s.halfExtents);
            p.bound = dotnet::Math::Sqrt(Dot(p.h, p.h));
            return p;
    }
}

int HeaviestDragCube(const Part& p) {
    if (p.DragCubes.None()) return -1;
    const auto& cubes = p.DragCubes.Cubes();
    int best = -1;
    for (size_t i = 0; i < cubes.size(); ++i)
        if (best < 0 || cubes[i].Weight() >= cubes[static_cast<size_t>(best)].Weight()) best = static_cast<int>(i);
    return best;
}
physics::ColliderProxy DragCubeBox(const Part& p) {
    physics::ColliderProxy c;
    const int i = HeaviestDragCube(p);
    if (i < 0) return c;
    const DragCube& cube = p.DragCubes.Cubes()[static_cast<size_t>(i)];
    const Vector3f size = cube.Size();
    c.center = cube.Center();
    c.halfExtents = Vector3f(size.x * 0.5f, size.y * 0.5f, size.z * 0.5f);
    return c;
}

EditorPick::Entry& EditorPick::EntryOf(Part& p) {
    const mu::PartModelRig* rig = rig_ ? rig_(p) : nullptr;
    if (rig != nullptr && !rig->Valid()) rig = nullptr;
    auto it = cache_.find(&p);
    if (it != cache_.end() && it->second.instanceID == p.instanceID && it->second.rig == rig && (rig == nullptr || it->second.version == rig->Version()) &&
        (!it->second.fixture || it->second.cube == HeaviestDragCube(p)))
        return it->second;
    Entry e;
    e.instanceID = p.instanceID;
    e.rig = rig;
    if (rig != nullptr) {
        e.version = rig->Version();
        std::vector<mu::PartColliderShape> shapes;
        std::function<void(int, const std::string&)> rec = [&](int i, const std::string& parentPath) {
            const mu::RigNode& n = rig->At(i);
            const std::string path = parentPath.empty() ? n.name : parentPath + "/" + n.name;
            if (!rig->ActiveInHierarchy(i)) return;  // a collider of an inactive GameObject is not in the physics scene
            if (n.src != nullptr) {
                const mu::RigPose w = rig->PartSpace(i);
                mu::AppendNodeColliderShapes(*n.src, path, w.position, w.rotation, w.scale, shapes);
            }
            for (int c : n.children) rec(c, path);
        };
        rec(0, std::string());
        for (const mu::PartColliderShape& s : shapes) e.shapes.push_back(PickShape::From(s));
    } else if (files_) {
        for (const mu::PartColliderShape& s : files_(p)) e.shapes.push_back(PickShape::From(s));
    }
    if (e.shapes.empty()) {
        e.fixture = true;
        e.cube = HeaviestDragCube(p);
        const physics::ColliderProxy c = DragCubeBox(p);
        mu::PartColliderShape s;
        s.path = "model";
        s.kind = mu::ColliderKind::Box;
        s.center = c.center;
        s.halfExtents = c.halfExtents;
        s.nodeRotation = c.rotation;
        e.shapes.push_back(PickShape::From(s));
    }
    return cache_[&p] = std::move(e);
}

const std::vector<PickShape>& EditorPick::Shapes(Part& p) { return EntryOf(p).shapes; }
bool EditorPick::IsFixture(Part& p) { return EntryOf(p).fixture; }

std::optional<EditorPickHit> EditorPick::Raycast(const EditorRay& ray, float maxDistance, int layerMask, const std::vector<Part*>& parts,
                                                 const std::function<int(Part&)>& layerOf) {
    double best = maxDistance > 0.0f ? static_cast<double>(maxDistance) : 1e30;
    std::optional<EditorPickHit> out;
    double normal[3] = {};
    for (Part* p : parts) {
        const int partLayer = layerOf ? layerOf(*p) : 0;
        double o[3], d[3];
        ToPart(p->partTransform, ray.origin, true, o);
        ToPart(p->partTransform, ray.direction, false, d);
        const std::vector<PickShape>& shapes = EntryOf(*p).shapes;
        for (size_t i = 0; i < shapes.size(); ++i) {
            const int layer = shapes[i].layer == 21 ? 21 : partLayer;
            if (((1u << layer) & static_cast<uint32_t>(layerMask)) == 0u) continue;
            double t = 0.0, n[3];
            if (!shapes[i].Ray(o, d, best, t, n)) continue;
            if (out && t >= best) continue;
            best = t;
            out = EditorPickHit{p, i, static_cast<float>(t), {}, {}};
            for (int k = 0; k < 3; ++k) normal[k] = n[k];
        }
    }
    if (!out) return out;
    out->point = Vector3f(static_cast<float>(ray.origin.x + best * ray.direction.x), static_cast<float>(ray.origin.y + best * ray.direction.y),
                          static_cast<float>(ray.origin.z + best * ray.direction.z));
    out->normal = out->part->partTransform.TransformDirection(Vector3f(static_cast<float>(normal[0]), static_cast<float>(normal[1]), static_cast<float>(normal[2])));
    return out;
}

// EditorLogicBase.cs:260
float EditorPick::FindPartSurface(Part& p, const Vector3f& origin, const Vector3f& direction, const Vector3f& fromParent, const Vector3f& hitNormal, Vector3f& srfNormal) {
    const std::vector<PickShape>& shapes = EntryOf(p).shapes;
    float num = 0.0f;
    srfNormal = hitNormal;
    const EditorRay ray(origin + fromParent * 100.0f, -fromParent);
    double o[3], d[3];
    ToPart(p.partTransform, ray.origin, true, o);
    ToPart(p.partTransform, ray.direction, false, d);
    for (size_t count = shapes.size(); count-- > 0;) {
        double t = 0.0, n[3];
        if (!shapes[count].Ray(o, d, 110.0, t, n)) continue;
        const Vector3f point(static_cast<float>(ray.origin.x + t * ray.direction.x), static_cast<float>(ray.origin.y + t * ray.direction.y),
                             static_cast<float>(ray.origin.z + t * ray.direction.z));
        const Vector3f vector = Vector3f::ProjectOnPlane(point - origin, direction);
        if (vector.sqrMagnitude() > num) {
            num = vector.sqrMagnitude();
            srfNormal = p.partTransform.TransformDirection(Vector3f(static_cast<float>(n[0]), static_cast<float>(n[1]), static_cast<float>(n[2])));
        }
    }
    if (num != 0.0f) return Mathf::Sqrt(num);
    return 1.0f;
}

}  // namespace ksp::host
