// WP-34a: the flight scene's interiors in the game host (kspcore/kspcore_interior.h).
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "ksp/interior/interior_system.hpp"
#include "kspcore/kspcore_interior.h"

namespace ksp {
class GameDatabase;
}

namespace ksp::host {

class InteriorHost {
public:
    explicit InteriorHost(const GameDatabase& db);  // also sets CameraManager::env's interior hooks
    ~InteriorHost();

    interior::InteriorSystem system;

    // unscaledDeltaTime accumulates to Time.realtimeSinceStartup (the tap and double-click windows)
    void Update(float unscaledDeltaTime);
    bool Command(const kspcore_command& c);  // false: not one of this header's

    void State(kspcore_interior_state& out);
    const std::vector<kspcore_interior_model>& Models();
    const std::vector<kspcore_interior_mesh>& Meshes();
    const std::vector<kspcore_interior_prop>& Props();
    const std::vector<kspcore_interior_seat>& Seats();
    const std::vector<kspcore_interior_output>& Outputs();
    const std::vector<kspcore_interior_button>& Buttons();

private:
    std::vector<interior::InternalModel*> Listed() const;  // the active vessel's interiors in part order
    const char* Keep(std::deque<std::string>& pool, const std::string& s) {
        pool.push_back(s);
        return pool.back().c_str();
    }

    double realTime_ = 0.0;
    std::vector<kspcore_interior_model> models_;
    std::vector<kspcore_interior_mesh> meshes_;
    std::vector<kspcore_interior_prop> props_;
    std::vector<kspcore_interior_seat> seats_;
    std::vector<kspcore_interior_output> outputs_;
    std::vector<kspcore_interior_button> buttons_;
    std::deque<std::string> modelText_, meshText_, propText_, seatText_, outputText_, buttonText_, stateText_;
};

}  // namespace ksp::host
