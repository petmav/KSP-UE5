// WP-UE-04: the ScreenMessages queue. Spec: ScreenMessages.cs.
#include "ksp/ui/screen_messages.hpp"

#include "ksp/dotnet/mono_float.hpp"

namespace ksp::ui {

// ScreenMessages.cs:232 PostScreenMessage -> PostMessage (:327, current == null): a message with the same text is reused and keeps
// its duration; its start time and style are those of the new post
void ScreenMessages::PostScreenMessage(const std::string& message, float duration, int style, float now, int slot) {
    for (ScreenMessage& m : activeMessages) {
        // a re-posted object rewrites its own message (PostMessage with current != null, :327)
        if (slot != 0 && m.slot == slot) {
            m.message = message;
            m.startTime = now;
            return;
        }
        if (slot == 0 && m.message == message) {
            m.startTime = now;
            m.style = style;
            return;
        }
    }
    activeMessages.push_back(ScreenMessage{message, duration, now, style, slot});
}

// ScreenMessages.cs:108 Update, the expiry pass
void ScreenMessages::Update(float now) {
    size_t count = activeMessages.size();
    while (count-- > 0) {
        ScreenMessage& m = activeMessages[count];
        if (m.startTime == 0.0f) m.startTime = now;
        if (fx(now) >= fx(m.startTime) + fx(m.duration)) activeMessages.erase(activeMessages.begin() + static_cast<std::ptrdiff_t>(count));
    }
}

// ScreenMessages.cs:410 DestroyMessages (OnGameSceneLoadRequested, :97)
void ScreenMessages::DestroyMessages() { activeMessages.clear(); }

}  // namespace ksp::ui
