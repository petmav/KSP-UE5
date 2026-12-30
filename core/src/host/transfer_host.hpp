// WP-07b: the maneuver tool of a flight (ksp::ui::ManeuverTool) wired to the game host.
#pragma once

#include "ksp/ui/maneuver_tool.hpp"

struct kspcore_command;

namespace ksp {
class PatchedConicSolver;
class Vessel;
}

namespace ksp::host {

class TransferHost {
public:
    ui::ManeuverTool tool;
    TransferHost();
    // the active vessel and its conic solver, this frame (both may be null)
    void Frame(Vessel* vessel, PatchedConicSolver* solver, double realDelta);
    bool Command(const kspcore_command& c);
    static bool Available();  // ManeuverTool.cs:138

private:
    ui::ToolVessel vessel_;
};

}  // namespace ksp::host
