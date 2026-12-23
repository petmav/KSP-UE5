// WP-FIX-16: Expansions/Missions/Editor/ValidatorMode.cs:5. GameSettings (MISSION_VALIDATOR_MODE) and the mission types both need it; each had its own
// definition of the same enum, so that no file could include both headers.
#pragma once

#include "ksp/dotnet/enum.hpp"

namespace ksp::Expansions::Missions::Editor {
enum class ValidatorMode : int { Manual = 0, Save = 1, AutoAfterRun = 2, FullAuto = 3 };
}

template <>
struct ksp::dotnet::EnumTraits<ksp::Expansions::Missions::Editor::ValidatorMode> {
    using E = ksp::Expansions::Missions::Editor::ValidatorMode;
    static constexpr bool flags = false;
    static constexpr EnumMember<E> members[] = {{E::Manual, "Manual", "#autoLOC_8200118"},
                                                {E::Save, "Save", "#autoLOC_8200119"},
                                                {E::AutoAfterRun, "AutoAfterRun", "#autoLOC_8200120"},
                                                {E::FullAuto, "FullAuto", "#autoLOC_8200121"}};
};
