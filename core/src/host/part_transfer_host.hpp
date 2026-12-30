// WP-43b: resources and crew moved between the parts of the active vessel (include/kspcore/kspcore_part_transfer.h). The resource half is
// UIPartActionResourceTransfer.cs with what UIPartActionController.cs and UIPartActionWindow.cs do with its rows; the crew half drives
// ksp::CrewTransfer (WP-32). C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct kspcore_command;

namespace ksp {
class CrewTransfer;
class Part;
class PartResource;
}  // namespace ksp

namespace ksp::host {

class PartTransferHost {
public:
    enum class FlowState : int { None, Out, In };  // UIPartActionResourceTransfer.cs:8

    struct RowView {
        uint32_t partId = 0;
        int resourceId = 0;
        FlowState state = FlowState::None;
        std::string name;
    };
    struct CrewView {
        uint32_t partId = 0;
        std::string crewName, instruction;
        std::vector<uint32_t> freeParts, fullParts;
    };

    std::function<Part*(uint32_t)> loadedPart;                     // by flightID; null when it is gone or not loaded
    std::function<void(const std::string&, float)> screenMessage;  // ScreenMessages.PostScreenMessage, UPPER_CENTER
    std::function<bool()> showWindows;  // UIPartActionController.cs:93: not in the map or inside the ship; unset = true

    PartTransferHost();
    ~PartTransferHost();
    PartTransferHost(const PartTransferHost&) = delete;
    PartTransferHost& operator=(const PartTransferHost&) = delete;

    void SetWindows(const uint32_t* partIds, size_t count);
    void UpdateActiveWindows();      // UIPartActionController.UpdateFlight; not while the game is paused
    void LateUpdate(bool escapeUp);  // PartItemTransfer.cs:205
    bool Command(const kspcore_command& c);

    std::vector<RowView> Rows(uint32_t partId) const;
    bool Crew(CrewView& out) const;

private:
    struct Row;
    struct Window;
    using RowPtr = std::shared_ptr<Row>;

    void Resolve();
    bool ShowTransfers(Part& part, int resourceId) const;
    void SetupResourceTransfer(const RowPtr& row);
    bool CreatePartList(Window& w, bool clearFirst);
    void OnOpened(Window& w);
    bool IsItemValid(const Row& row) const;
    bool ActiveInHierarchy(const Row& row) const;
    void UpdateItem(Row& row);
    void Press(uint32_t partId, const std::string& resource, FlowState direction);
    void OnTransferBtn(uint32_t partId, const std::string& name);
    void FlushCrew();

    std::vector<std::unique_ptr<Window>> windows_, hidden_;  // UIPartActionController.windows / hiddenWindows
    std::vector<std::weak_ptr<Row>> transfers_;              // UIPartActionController.cs:60: the rows made or linked since the last frame's update began

    std::unique_ptr<CrewTransfer> crew_;
    size_t crewMessages_ = 0;  // how many of its messages were passed on; the first is the instruction
    bool crewDone_ = false;    // dismissed: destroyed once its own call has returned
};

}  // namespace ksp::host
