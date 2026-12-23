// WP-34a: the stock InternalModule classes other than InternalSeat (internal_model.hpp). InternalFlagDecal, InternalLabel, the two
// InternalAnimation* modules and InternalSpeed's text have no stock cfg user beyond InternalSpeed; they are ported with the rest.
#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "ksp/interior/internal_model.hpp"
#include "ksp/unity/color.hpp"

namespace ksp {
class CelestialBody;
}

namespace ksp::interior {

// InternalDialIncrement.cs
struct DialIncrement {
    std::vector<Vector2f> increments;
    void Load(const ConfigNode& node);
    float CalculateAngle(float value) const;  // :38
};

// InternalCameraSwitch needs the camera: the system sets this (ksp/interior/interior_system.hpp)
struct ModuleHooks {
    static inline std::function<void(InternalModel&, Node&)> cameraSwitch;  // InternalCameraSwitch.cs:46
};

}  // namespace ksp::interior
