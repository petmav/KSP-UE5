// WP-28c: ModuleOverheatDisplay.cs, the two lines of a drill's and a converter's window: the thermal efficiency and the core temperature.
#pragma once

#include <vector>

#include "ksp/modules/part_module.hpp"

namespace ksp {

// ModuleOverheatDisplay.cs:6
class ModuleOverheatDisplay : public PartModule {
public:
    using PartModule::PartModule;
    std::vector<IOverheatDisplay*> _modules;  // :20 (the part's own modules, in module order)
    void OnStart(StartState state) override;  // :26
    void OnUpdate() override;                 // :34

private:
    double oldHeat = -1.0, oldTemp = -1.0, oldGoal = -1.0;  // :14-:18
};

namespace detail {
void RegisterOverheatDisplay();  // called by RegisterBuiltinModules
}

}  // namespace ksp
