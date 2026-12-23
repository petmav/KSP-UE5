// WP-UE-04: the ScreenMessages queue (ScreenMessages.cs, ScreenMessage.cs) as the view-model the shell draws.
//
// Ported: which messages are active, their text, style, duration and start time (post, replace by equal text, expiry, scene load).
// Not ported: the per-area capacity logic of Update (ScreenMessages.cs:135-207), which measures the text layout of the UI prefab
// (VerticalLayoutGroup.preferredHeight against the area's RectTransform) to delay or drop messages that do not fit. Neither the
// prefab's sizes nor its fonts are extracted, so every active message counts as fitting and shown. The persist copy into the
// MessageSystem and the lifetime colour gradient are not ported either (core/STATUS.md "WP-UE-04").
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace ksp::ui {

struct ScreenMessage {  // ScreenMessage.cs
    std::string message;
    float duration = 3.0f;
    float startTime = 0.0f;
    int style = 0;  // ScreenMessageStyle.cs: UPPER_CENTER, UPPER_LEFT, UPPER_RIGHT, LOWER_CENTER, KERBAL_EVA
    int slot = 0;   // != 0: the caller's persistent ScreenMessage object (WP-UE-04d)
};

class ScreenMessages {
public:
    std::vector<ScreenMessage> activeMessages;

    // `now` = Time.realtimeSinceStartup
    void PostScreenMessage(const std::string& message, float duration, int style, float now, int slot = 0);  // ScreenMessages.cs:232, :327
    void Update(float now);                                                                  // ScreenMessages.cs:108
    void DestroyMessages();                                                                  // ScreenMessages.cs:410
};

}  // namespace ksp::ui
