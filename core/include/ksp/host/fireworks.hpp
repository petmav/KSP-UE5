// WP-FIX-27: the engine side of ModulePartFirework.LaunchShell (ModulePartFirework.cs:473): the shell as a physicalObject of the bubble, the recoil on
// the launcher, and FireworkFX's timer (KSP/FX/Fireworks/FireworkFX.cs FixedUpdate: after shellDuration the burst, the shell is destroyed). Drawing
// and sound are the shell's (kspcore_firework.h).
#pragma once

#include <string>
#include <vector>

#include "ksp/modules/misc_modules.hpp"
#include "ksp/physics/physics_world.hpp"
#include "kspcore/kspcore_firework.h"

namespace ksp {
class physicalObject;
namespace physics {
class PhysicsBubble;
}
}  // namespace ksp

namespace ksp::host {

class Fireworks {
public:
    explicit Fireworks(physics::PhysicsBubble& bubble);
    ~Fireworks();
    Fireworks(const Fireworks&) = delete;
    Fireworks& operator=(const Fireworks&) = delete;

    // after each tick of the physics
    void FixedUpdate(float fixedDeltaTime);
    // the list of kspcore_fireworks; positions relative to `centre`
    const std::vector<kspcore_firework>& List(const Vector3d& centre);

private:
    struct Shell {
        uint32_t id = 0, partId = 0;
        physicalObject* body = nullptr;  // null once it has burst
        physics::BodyId bodyId = physics::kInvalidBody;
        float age = 0.0f, burstAge = 0.0f;
        Vector3d position, velocity;  // scene frame; refreshed while the body lives
        FireworkShellLaunch launch;
        std::string whistle, explosion, crackle;  // game database names
        Vector3d gravity;
    };
    void Launch(PartModule& module, const FireworkShellLaunch& launch);
    bool Alive(const Shell& s) const;
    void Read(Shell& s) const;
    void ConfigureSoundFX(PartModule& module);

    physics::PhysicsBubble& bubble_;
    std::vector<Shell> shells_;
    std::vector<kspcore_firework> list_;
    uint32_t nextId_ = 1;
    std::string whistle_, explosion_;  // what ConfigureSoundFX chose for the launch that follows it
};

}  // namespace ksp::host
