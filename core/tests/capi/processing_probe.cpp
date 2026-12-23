// WP-28c: see processing_probe.h.
#include "processing_probe.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <variant>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/resource_processing.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/resources/part_resource_list.hpp"
#include "ksp/thermal/thermal_modules.hpp"
#include "ksp/vessel/vessel.hpp"

namespace {

std::string text;

const char* Number(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.17g", v);
    text = b;
    return text.c_str();
}

ksp::Part* Find(uint32_t id) {
    ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
    if (v == nullptr) return nullptr;
    for (ksp::Part* p : v->parts)
        if (p != nullptr && p->fields.flightID == id) return p;
    return nullptr;
}

struct ToText {
    const char* operator()(const std::string& s) const {
        text = s;
        return text.c_str();
    }
    const char* operator()(bool v) const { return Number(v ? 1.0 : 0.0); }
    template <class T>
    const char* operator()(const T& v) const {
        if constexpr (std::is_arithmetic_v<T>) return Number(static_cast<double>(v));
        else return "?";
    }
};

}  // namespace

uint32_t probe_part(const char* part_name, int index) {
    ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
    if (v == nullptr) return 0;
    for (ksp::Part* p : v->parts)
        if (p != nullptr && p->partInfo != nullptr && p->partInfo->name == part_name && index-- == 0) return p->fields.flightID;
    return 0;
}

const char* probe_value(uint32_t part_id, const char* what) {
    const std::string w = what;
    if (const ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel; v != nullptr && w.rfind("vessel ", 0) == 0) {
        if (w == "vessel latitude") return Number(v->latitude);
        if (w == "vessel longitude") return Number(v->longitude);
        if (w == "vessel altitude") return Number(v->altitude);
        if (w == "vessel geeForce") return Number(v->geeForce_immediate);
        if (w == "vessel mass") return Number(v->totalMass);
        return "?";
    }
    ksp::Part* p = Find(part_id);
    if (p == nullptr) return "-";
    if (w == "temperature") return Number(p->fields.temperature);
    if (w == "skinTemperature") return Number(p->fields.skinTemperature);
    if (w == "thermalMass") return Number(p->fields.thermalMass);
    if (w == "skinThermalMass") return Number(p->fields.skinThermalMass);
    if (w == "maxTemp") return Number(p->fields.maxTemp);
    if (w == "skinMaxTemp") return Number(p->fields.skinMaxTemp);
    if (w.rfind("res ", 0) == 0 || w.rfind("max ", 0) == 0) {
        const ksp::PartResource* r = p->GetResource(w.substr(4));
        return r == nullptr ? "-" : Number(w[0] == 'r' ? r->amount : r->maxAmount);
    }
    if (w.rfind("total ", 0) == 0) {
        const ksp::PartResourceDefinition* d = ksp::PartResourceLibrary::Instance()->GetDefinition(w.substr(6));
        if (d == nullptr) return "-";
        double amount = 0.0, maxAmount = 0.0;
        p->GetConnectedResourceTotals(d->id(), ksp::ResourceFlowMode::ALL_VESSEL, amount, maxAmount);
        return Number(amount);
    }
    const size_t open = w.find('['), close = w.find("].");
    if (open == std::string::npos || close == std::string::npos) return "?";
    const std::string cls = w.substr(0, open), field = w.substr(close + 2);
    int index = std::atoi(w.c_str() + open + 1);
    for (const auto& m : p->Modules()) {
        if (!m->IsA(cls) || index-- != 0) continue;
        if (field == "core") return Number(dynamic_cast<ksp::ModuleCoreHeat&>(*m).CoreTemperature());
        if (field == "factor") return Number(dynamic_cast<ksp::BaseConverter&>(*m).lastTimeFactor);
        if (field == "output") return Number(static_cast<double>(dynamic_cast<ksp::ModuleEngines&>(*m).normalizedOutput()));
        if (field == "updated") {
            if (auto* c = dynamic_cast<ksp::BaseConverter*>(m.get())) return Number(c->lastUpdateTime);
            return Number(dynamic_cast<ksp::ModuleCoreHeat&>(*m).lastUpdateTime);
        }
        const ksp::ModuleValue* value = m->Value(field);
        return value == nullptr ? "?" : std::visit(ToText{}, *value);
    }
    return "-";
}

void probe_clock(double* since_load, double* ut, double* fixed_delta_time, int* packed) {
    *since_load = static_cast<double>(ksp::Vessel::env.timeSinceLevelLoad);
    *ut = ksp::Planetarium::GetUniversalTime();
    *fixed_delta_time = static_cast<double>(ksp::TimeWarp::fixedDeltaTime());
    ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
    *packed = v != nullptr && v->packed ? 1 : 0;
}
