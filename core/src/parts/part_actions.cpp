// WP-40d: Part's own [KSPAction]s (Part.cs:1200-1227), the list behind Part.Actions.
#include <memory>

#include "ksp/events/game_events.hpp"
#include "ksp/modules/base_event.hpp"
#include "ksp/parts/part.hpp"

namespace ksp {

// Part.cs:1097 Actions; `actions = new BaseActionList(this, null)`: the methods of Part that carry [KSPAction], declaration order
BaseActionList& Part::Actions() {
    if (actions_) return *actions_;
    actions_ = std::make_shared<BaseActionList>();
    actions_->part = this;
    const auto add = [this](const char* method, const char* guiName, BaseAction::Handler h) {
        KSPActionAttribute a;
        a.guiName = guiName;
        actions_->Add(method, a)->onEvent = std::move(h);
    };
    // Part.cs:1200
    add("ToggleSameVesselInteraction", "#autoLOC_6005080", [this](KSPActionParam&) {
        fields.sameVesselCollision = !fields.sameVesselCollision;
        GameEvents::OnCollisionIgnoreUpdate.Fire();
    });
    // Part.cs:1207
    add("SetSameVesselInteraction", "#autoLOC_6005078", [this](KSPActionParam&) {
        if (!fields.sameVesselCollision) {
            fields.sameVesselCollision = true;
            GameEvents::OnCollisionIgnoreUpdate.Fire();
        }
    });
    // Part.cs:1217
    add("RemoveSameVesselInteraction", "#autoLOC_6005079", [this](KSPActionParam&) {
        if (fields.sameVesselCollision) {
            fields.sameVesselCollision = false;
            GameEvents::OnCollisionIgnoreUpdate.Fire();
        }
    });
    return *actions_;
}

}  // namespace ksp
