// WP-FIX-28: see sas_probe.h.
#include "sas_probe.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/flight_integrator.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_autopilot.hpp"

namespace {

using namespace ksp;
using physics::FlightIntegrator;

std::string pusher;
Vector3d nose0;
sas_note note;
bool noted = false;

constexpr double kDeg = 57.295779513082323;

// the probe's own rotation maths: the true rotation of a quaternion of any length
Vector3d Turn(const Quaternionf& q, const Vector3d& v, bool inverse) {
    const double n = std::sqrt(double(q.x) * q.x + double(q.y) * q.y + double(q.z) * q.z + double(q.w) * q.w), s = inverse ? -1.0 : 1.0;
    const double x = s * q.x / n, y = s * q.y / n, z = s * q.z / n, w = q.w / n;
    const double tx = 2.0 * (y * v.z - z * v.y), ty = 2.0 * (z * v.x - x * v.z), tz = 2.0 * (x * v.y - y * v.x);
    return Vector3d(v.x + w * tx + y * tz - z * ty, v.y + w * ty + z * tx - x * tz, v.z + w * tz + x * ty - y * tx);
}
double Dot(const Vector3d& a, const Vector3d& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Length(const Vector3d& a) { return std::sqrt(Dot(a, a)); }
Vector3d Cross(const Vector3d& a, const Vector3d& b) { return Vector3d(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
double Angle(const Vector3d& a, const Vector3d& b) {
    const double l = Length(a) * Length(b);
    return l > 0.0 ? std::atan2(Length(Cross(a, b)), Dot(a, b)) * kDeg : 0.0;
}
double QuaternionLength(const Quaternionf& q) { return std::sqrt(double(q.x) * q.x + double(q.y) * q.y + double(q.z) * q.z + double(q.w) * q.w); }
template <class V>
void Put(double out[3], const V& v) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

void Note(Vessel& v) {
    note = sas_note{};
    const Quaternionf ref = v.ReferenceTransform().rotation;
    const Vector3d nose = Turn(ref, Vector3d(0.0, 1.0, 0.0), false), com(v.CurrentCoM());
    note.ut = Planetarium::GetUniversalTime();
    note.packed = v.packed ? 1 : 0;
    Put(note.rate, v.angularVelocity);
    note.ctrl[0] = v.ctrlState.pitch;
    note.ctrl[1] = v.ctrlState.roll;
    note.ctrl[2] = v.ctrlState.yaw;
    auto& sas = v.Autopilot().SAS();
    note.error = Angle(nose, sas.lockedMode ? nose0 : Vector3d(sas.targetOrientation));
    for (int i = 0; i < 3; ++i) {
        const auto at = [i](const Vector3f& a) { return static_cast<double>(i == 0 ? a.x : i == 1 ? a.y : a.z); };
        note.potential[i] = std::max(at(sas.posTorque), at(sas.negTorque));
        note.moi[i] = at(v.MOI);
        note.accel_max[i] = at(sas.angularAccelerationMax());
    }
    Vector3d engine, wheels, force;
    for (Part* p : v.parts) {
        const bool pushes = p->partInfo != nullptr && p->partInfo->name == pusher;
        for (const auto& f : p->forces) {
            const Vector3d t = Cross(f.pos - com, f.force);
            if (pushes) {
                engine = engine + t;
                force = force + f.force;
            } else {
                wheels = wheels + t;
            }
        }
        wheels = wheels + p->fields.torque;
        note.worst_length = std::max(note.worst_length, std::fabs(QuaternionLength(p->partTransform.rotation) - 1.0));
        if (!pushes) continue;
        note.rotation_length = QuaternionLength(p->partTransform.rotation);
        for (size_t i = 0; i < p->Modules().Count(); ++i) {
            if (auto* g = dynamic_cast<ModuleGimbal*>(p->Modules().GetModule(i))) {
                note.gimbal[0] = g->actuationLocal.x;
                note.gimbal[1] = g->actuationLocal.y;
            }
            if (auto* e = dynamic_cast<ModuleEngines*>(p->Modules().GetModule(i))) note.thrust += e->finalThrust();
        }
    }
    note.force = Length(force);
    note.force_angle = Angle(force, nose);
    Put(note.engine_torque, Turn(ref, engine, true));
    Put(note.wheel_torque, Turn(ref, wheels, true));
    noted = true;
}

}  // namespace

int sas_arm(const char* engine_part) {
    FlightIntegrator* fi = FlightIntegrator::ActiveVesselFI;
    Vessel* v = FlightGlobals::ActiveVessel;
    if (fi == nullptr || v == nullptr || fi->vessel != v || v->packed || !FlightGlobals::ready) return 0;
    pusher = engine_part;
    nose0 = Turn(v->ReferenceTransform().rotation, Vector3d(0.0, 1.0, 0.0), false);
    noted = false;
    // after the modules' FixedUpdate and before FlightIntegrator.FixedUpdate, which empties the lists (as push_probe.cpp); the scene puts the hook back
    FlightScene::hooks.beforeFlightIntegrator = [modules = FlightScene::hooks.beforeFlightIntegrator] {
        if (modules) modules();
        Vessel* active = FlightGlobals::ActiveVessel;
        if (active != nullptr && !active->packed) Note(*active);
    };
    return 1;
}

int sas_read(sas_note* out) {
    if (!noted) return 0;
    noted = false;
    *out = note;
    return 1;
}
