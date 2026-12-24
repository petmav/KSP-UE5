// WP-28c: see ksp/modules/overheat_display.hpp.
#include "ksp/modules/overheat_display.hpp"

#include <memory>
#include <string>

#include "ksp/core/exceptions.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/thermal/thermal_types.hpp"
#include "ksp/util/ksp_util.hpp"

namespace ksp {

// ModuleOverheatDisplay.cs:26
void ModuleOverheatDisplay::OnStart(StartState state) {
    _modules.clear();
    if (Part* p = dynamic_cast<Part*>(part))
        for (size_t i = 0; i < p->Modules().Count(); ++i)
            if (IOverheatDisplay* d = p->Modules().GetModule(i)->AsOverheatDisplay()) _modules.push_back(d);
    PartModule::OnStart(state);
}

// OnUpdate: ModuleOverheatDisplay.cs:34
void ModuleOverheatDisplay::OnUpdate() {
    Part* p = dynamic_cast<Part*>(part);
    if (p == nullptr) throw NullReferenceException();
    bool flag = false;
    bool flag2 = false;
    for (IOverheatDisplay* d : _modules) {
        if (d->DisplayCoreHeat()) flag = true;
        if (d->ModuleIsActive()) flag2 = true;
        if (flag2 && flag) break;
    }
    double value = p->fields.temperature;
    double value2 = p->fields.temperature;
    if (flag) {
        value = _modules[0]->GetCoreTemperature();
        value2 = _modules[0]->GetGoalTemperature();
    }
    if (flag && flag2) {
        float num = 2.0f;
        for (IOverheatDisplay* d : _modules) {
            const float heatThrottle = d->GetHeatThrottle();
            if (heatThrottle < num) {
                num = heatThrottle;
                value = d->GetCoreTemperature();
                value2 = d->GetGoalTemperature();
            }
        }
        const double num2 = dotnet::Math::Round(static_cast<double>(f32store(fx(num) * 100.0)), 1, dotnet::MidpointRounding::ToEven);
        if (num2 != oldHeat || Get<std::string>("heatDisplay") == "n/a") {
            Set<std::string>("heatDisplay", KSPUtil::LocalizeNumber(num2, "0.0") + "%");
            oldHeat = num2;
        }
    } else {
        Set<std::string>("heatDisplay", Localizer::Format("#autoLOC_259510"));
    }
    const double num3 = dotnet::Math::Round(value, 2, dotnet::MidpointRounding::ToEven);
    const double num4 = dotnet::Math::Round(value2, 2, dotnet::MidpointRounding::ToEven);
    if (num3 != oldTemp || num4 != oldGoal) {
        const std::string text = Localizer::Format("#autoLOC_7001406");
        Set<std::string>("coreTempDisplay", KSPUtil::LocalizeNumber(num3, "0.00") + text + " / " + KSPUtil::LocalizeNumber(num4, "0.00") + text);
        oldTemp = num3;
        oldGoal = num4;
    }
}

namespace detail {
void RegisterOverheatDisplay() {
    ModuleFactory::Register("ModuleOverheatDisplay", [](const ModuleClassInfo& c) {
        return std::static_pointer_cast<PartModule>(std::make_shared<ModuleOverheatDisplay>(c));
    });
}
}  // namespace detail

}  // namespace ksp
