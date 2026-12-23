// WP-28c: see ksp/physics/exhaust_damage.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/physics/exhaust_damage.hpp"

#include <string>

#include "ksp/aero/float_eval.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/part_forces.hpp"

namespace ksp::physics {

// EngineExhaustDamage: ModuleEngines.cs:1302
void ExhaustDamage::Apply(Part& part, ModuleEngines& engine) {
    using E = aero::FE<aero::MonoFloat>;
    if (!raycast || !engine.Get<bool>("exhaustDamage")) return;
    const float finalThrust = engine.finalThrust();
    for (size_t i = 0; i < engine.thrustTransforms.size(); ++i) {
        const Vector3f position = engine.thrustTransforms[i].position, forward = engine.thrustTransforms[i].forward();
        Hit hit;
        if (!raycast(position, forward, engine.Get<float>("exhaustDamageMaxRange"), hit)) continue;
        if (hit.part == nullptr || hit.part == &part) continue;
        const float multiplier = engine.thrustTransformMultipliers.at(i);
        const double num = aero::D(E(finalThrust) * E(multiplier)) * engine.Get<double>("exhaustDamageMultiplier");
        double num2 = static_cast<double>(static_cast<float>(hit.distance)) + engine.Get<double>("exhaustDamageDistanceOffset");
        if (num2 < 0.0) num2 = 0.001;
        double num3 = 1.0 / dotnet::Math::Pow(num2, engine.Get<double>("exhaustDamageFalloffPower"));
        if (num3 > engine.Get<double>("exhaustDamageMaxMutliplier")) num3 = engine.Get<double>("exhaustDamageMaxMutliplier");
        double num4 = 1.0 / dotnet::Math::Pow(num2, engine.Get<double>("exhaustDamageSplashbackFallofPower")) * engine.Get<double>("exhaustDamageSplashbackMult");
        if (num4 > engine.Get<double>("exhaustDamageSplashbackMaxMutliplier")) num4 = engine.Get<double>("exhaustDamageSplashbackMaxMutliplier");
        hit.part->AddSkinThermalFlux(num * num3);
        part.AddSkinThermalFlux(num * num4);
        PartAddForceAtPosition(*hit.part, Vector3d((forward * finalThrust) * multiplier), hit.point);
        // :1346 onSplashDamage with exhaustDamageLogEvent: no stock part sets it; the event is not fired
    }
}

}  // namespace ksp::physics
