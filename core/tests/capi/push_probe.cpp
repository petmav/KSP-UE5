// WP-FIX-21: see push_probe.h.
#include "push_probe.h"

#include <string>
#include <vector>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_rcs.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/flight_integrator.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"

namespace {

using namespace ksp;
using physics::FlightIntegrator;

std::string pusher, note;

std::string Num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}
template <class V>
std::string Vec(const V& v) {
    return "[" + Num(v.x) + "," + Num(v.y) + "," + Num(v.z) + "]";
}
std::string Rot(const Quaternionf& q) { return "[" + Num(q.x) + "," + Num(q.y) + "," + Num(q.z) + "," + Num(q.w) + "]"; }

Part* Pusher(const Vessel& v) {
    for (Part* p : v.parts)
        if (p != nullptr && p->partInfo != nullptr && p->partInfo->name == pusher) return p;
    return nullptr;
}

void Note(const Vessel& v) {
    note.clear();
    Part* p = Pusher(v);
    if (p == nullptr) return;
    const FlightCtrlState& c = v.ctrlState;
    std::string s = "\"throttle\":" + Num(c.mainThrottle) + ",\"rot\":[" + Num(c.pitch) + "," + Num(c.roll) + "," + Num(c.yaw) + "],\"lin\":[" + Num(c.X) + "," + Num(c.Y) + "," + Num(c.Z) + "]";
    Vessel& vessel = const_cast<Vessel&>(v);
    s += ",\"com\":" + Vec(vessel.CurrentCoM()) + ",\"ref\":" + Rot(vessel.ReferenceTransform().rotation);
    s += ",\"atm\":" + Num(p->fields.staticPressureAtm) + ",\"density\":" + Num(p->fields.atmDensity) + ",\"mach\":" + Num(p->fields.machNumber);
    s += ",\"position\":" + Vec(p->partTransform.position) + ",\"rotation\":" + Rot(p->partTransform.rotation);
    std::string engines, rcs, forces;
    for (size_t i = 0; i < p->Modules().Count(); ++i) {
        PartModule* m = p->Modules().GetModule(i);
        if (auto* e = dynamic_cast<ModuleEngines*>(m))
            engines += std::string(engines.empty() ? "" : ",") + "{\"on\":" + (e->Get<bool>("EngineIgnited") ? "1" : "0") + ",\"throttle\":" + Num(e->Get<float>("currentThrottle")) +
                       ",\"limit\":" + Num(e->Get<float>("thrustPercentage")) + ",\"met\":" + Num(e->Get<float>("propellantReqMet")) + "}";
        if (auto* r = dynamic_cast<ModuleRCS*>(m)) rcs += std::string(rcs.empty() ? "" : ",") + "{\"limit\":" + Num(r->Get<float>("thrustPercentage")) + "}";
    }
    // every force at a point that any part of the ship hands to the physics in this tick (a part without a body of its own gives it to its parent's)
    for (const Part* q : v.parts)
        if (q != nullptr)
            for (const auto& f : q->forces) forces += std::string(forces.empty() ? "" : ",") + "[" + Vec(f.force) + "," + Vec(f.pos) + "]";
    note = s + ",\"engines\":[" + engines + "],\"rcs\":[" + rcs + "],\"forces\":[" + forces + "]";
}

}  // namespace

int push_arm(const char* part_name) {
    FlightIntegrator* fi = FlightIntegrator::ActiveVesselFI;
    Vessel* v = FlightGlobals::ActiveVessel;
    if (fi == nullptr || v == nullptr || fi->vessel != v || v->packed || !FlightGlobals::ready) return 0;
    pusher = part_name;
    note.clear();
    // after the modules' FixedUpdate and before FlightIntegrator.FixedUpdate, which hands the forces to the bodies and empties the lists (FlightIntegrator.cs:715);
    // the scene puts the hook back when it ends
    FlightScene::hooks.beforeFlightIntegrator = [modules = FlightScene::hooks.beforeFlightIntegrator] {
        if (modules) modules();
        const Vessel* active = FlightGlobals::ActiveVessel;
        if (active != nullptr && !active->packed) Note(*active);
    };
    return 1;
}

int push_write(FILE* out, const char* kind, const char* case_name, const char* label) {
    if (note.empty()) return 0;
    std::fprintf(out, "{\"kind\":\"%s\",\"case\":\"%s\",\"label\":\"%s\",\"part\":\"%s\",%s}\n", kind, case_name, label, pusher.c_str(), note.c_str());
    note.clear();
    return 1;
}

void push_limit(double percent) {
    Vessel* v = FlightGlobals::ActiveVessel;
    Part* p = v != nullptr ? Pusher(*v) : nullptr;
    if (p == nullptr) return;
    for (size_t i = 0; i < p->Modules().Count(); ++i) {
        PartModule* m = p->Modules().GetModule(i);
        if (dynamic_cast<ModuleEngines*>(m) != nullptr || dynamic_cast<ModuleRCS*>(m) != nullptr) m->Set<float>("thrustPercentage", static_cast<float>(percent));
    }
}
