// WP-UE-04c: see ksp/ui/body_target.hpp.
#include "ksp/ui/body_target.hpp"

#include <map>
#include <memory>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/celestial_body_orbit.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/targetable.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/unity/transform.hpp"
#include "ksp/vessel/discovery_info.hpp"

namespace ksp::ui {

namespace {

class BodyTarget final : public ITargetable, public IDiscoverable {
public:
    CelestialBody* body = nullptr;
    OrbitDriver* driver = nullptr;
    UnityEngine::Transform transform;
    DiscoveryInfo discovery{this};  // CelestialBody.cs:470

    UnityEngine::Transform* GetTransform() override {  // CelestialBody.cs:1061
        transform.position = body->position.ToVector3f();
        return &transform;
    }
    Vector3f GetObtVelocity() override {  // :1066
        if (Moving()) return driver->orbit->GetRelativeVel().ToVector3f();
        return Vector3f();
    }
    Vector3f GetSrfVelocity() override {  // :1075
        if (Moving() && FlightGlobals::currentMainBody != nullptr) {
            const Vector3d at(body->position.ToVector3f());
            return (driver->orbit->GetVel(FlightGlobals::currentMainBody) - FlightGlobals::currentMainBody->getRFrmVel(at)).ToVector3f();
        }
        return Vector3f();
    }
    Vector3f GetFwdVector() override { return body->rotation.ToQuaternionf() * Vector3f(0.0f, 0.0f, 1.0f); }  // :1084
    Vessel* GetVessel() override { return nullptr; }                                                        // :1089
    std::string GetName() override { return body->bodyName; }                                                // :1094
    std::string GetDisplayName() override { return body->displayName(); }                                    // :1099
    Orbit* GetOrbit() override { return driver->orbit.get(); }                                               // :1104
    OrbitDriver* GetOrbitDriver() override { return driver; }                                                // :1109
    VesselTargetModes GetTargetingMode() override { return PhysicsGlobals::CelestialBodyTargetingMode(); }   // :1114
    bool GetActiveTargetable() override { return false; }                                                    // :1119

    DiscoveryInfo& GetDiscoveryInfo() override { return discovery; }
    std::string RevealName() override { return body->bodyName; }
    std::string RevealDisplayName() override { return body->displayName(); }
    double RevealSpeed() override { return driver->orbit->vel.magnitude(); }
    double RevealAltitude() override { return driver->orbit->altitude; }
    std::string RevealSituationString() override { return std::string(); }
    std::string RevealType() override { return std::string(); }
    float RevealMass() override { return static_cast<float>(body->Mass); }

private:
    bool Moving() const {
        const VesselTargetModes mode = PhysicsGlobals::CelestialBodyTargetingMode();
        return mode != VesselTargetModes::Direction && mode != VesselTargetModes::None;
    }
};

std::map<const CelestialBody*, std::unique_ptr<BodyTarget>>& Targets() {
    static std::map<const CelestialBody*, std::unique_ptr<BodyTarget>> targets;
    return targets;
}

}  // namespace

ITargetable* BodyTargetable(CelestialBody& body) {
    auto* adapter = dynamic_cast<CelestialBodyOrbitAdapter*>(body.orbit());
    if (adapter == nullptr) return nullptr;
    std::unique_ptr<BodyTarget>& t = Targets()[&body];
    if (!t) t = std::make_unique<BodyTarget>();
    t->body = &body;
    t->driver = &adapter->driver;
    adapter->driver.celestialBodyTargetable = t.get();
    t->GetTransform();
    return t.get();
}

void RefreshBodyTargets() {
    for (auto& [key, t] : Targets()) {
        // only the targeted body's position is read, and only it is known to still exist
        if (FlightGlobals::VesselTarget() == t.get()) t->GetTransform();
    }
}

}  // namespace ksp::ui
