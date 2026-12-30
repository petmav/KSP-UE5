// WP-43b: see part_transfer_host.hpp.
#include "part_transfer_host.hpp"

#include <algorithm>

#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/eva/kerbal.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_part_transfer.h"

namespace ksp::host {

namespace {
constexpr const char* kItemTransferLock = "itemTransfer";  // PartItemTransfer.cs:79
}

// One UIPartActionResourceTransfer. The pointers are looked up again before every use: a part may be gone by the next frame.
struct PartTransferHost::Row {
    uint32_t partId = 0;
    int resourceId = 0;
    Part* part = nullptr;
    PartResource* resource = nullptr;
    bool active = true;  // gameObject.activeInHierarchy: its window is shown
    FlowState state = FlowState::None;
    double lastUT = 0.0, transferFraction = 0.0;
    std::vector<std::weak_ptr<Row>> targets;

    // UIPartActionResourceTransfer.cs:144 / :157 / :169
    void FlowIn(double fraction) {
        if (!active || state == FlowState::In) return;
        state = FlowState::In;
        transferFraction = fraction;
        lastUT = Planetarium::GetUniversalTime();
    }
    void FlowOut() {
        if (active && state != FlowState::Out) state = FlowState::Out;
    }
    void FlowStop() { state = FlowState::None; }
};

struct PartTransferHost::Window {
    uint32_t partId = 0;
    Part* part = nullptr;
    std::vector<RowPtr> rows;  // the transfer rows among listItems, in their order
};

PartTransferHost::PartTransferHost() = default;

PartTransferHost::~PartTransferHost() {
    if (crew_) {
        crew_->onDismiss = nullptr;
        crew_.reset();
        InputLockManager::RemoveControlLock(kItemTransferLock);
    }
}

void PartTransferHost::Resolve() {
    for (auto* list : {&windows_, &hidden_})
        for (auto& w : *list) {
            w->part = loadedPart ? loadedPart(w->partId) : nullptr;
            for (RowPtr& r : w->rows) {
                r->part = w->part;
                r->resource = w->part != nullptr ? w->part->Resources.Get(r->resourceId) : nullptr;
            }
        }
}

// UIPartActionController.cs:824
bool PartTransferHost::ShowTransfers(Part& part, int resourceId) const {
    if (windows_.size() < 2) return false;
    if (GameVariables::Instance != nullptr && ScenarioUpgradeableFacilities::Instance != nullptr &&
        !GameVariables::Instance->UnlockedFuelTransfer(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::ResearchAndDevelopment)))
        return false;
    Game* game = HighLogic::CurrentGame();
    const bool crossfeed =
        game != nullptr && game->Parameters && game->Parameters->CustomParams<GameParameters::AdvancedParams>().ResourceTransferObeyCrossfeed;
    for (size_t i = windows_.size(); i-- > 0;) {
        Part* other = windows_[i]->part;
        if (other == nullptr || other->Resources.Get(resourceId) == nullptr) return false;
        if (crossfeed && !part.CanCrossfeed(other, resourceId)) return false;
    }
    return true;
}

// UIPartActionController.cs:847
void PartTransferHost::SetupResourceTransfer(const RowPtr& row) {
    const auto contains = [](const std::vector<std::weak_ptr<Row>>& list, const RowPtr& r) {
        return std::any_of(list.begin(), list.end(), [&](const std::weak_ptr<Row>& w) { return w.lock() == r; });
    };
    for (const std::weak_ptr<Row>& weak : transfers_) {
        const RowPtr other = weak.lock();
        if (!other || other->resourceId != row->resourceId || other->partId == row->partId) continue;
        if (!contains(other->targets, row)) other->targets.push_back(row);
        if (!contains(row->targets, other)) row->targets.push_back(other);
    }
    if (!contains(transfers_, row)) transfers_.push_back(row);
}

// UIPartActionResourceTransfer.cs:71
bool PartTransferHost::IsItemValid(const Row& row) const {
    if (row.part == nullptr || row.part->State() == PartStates::DEAD || row.resource == nullptr) return false;
    for (const std::weak_ptr<Row>& t : row.targets)
        if (t.expired()) return false;
    return row.part->vessel == FlightGlobals::ActiveVessel && ShowTransfers(*row.part, row.resourceId);
}

// UIPartActionWindow.cs:351 with SetupResourceControls (:978), for the transfer rows. False: the window has nothing to work with.
bool PartTransferHost::CreatePartList(Window& w, bool clearFirst) {
    if (w.part == nullptr) return false;
    if (clearFirst) w.rows.clear();
    for (size_t i = w.rows.size(); i-- > 0;)
        if (!IsItemValid(*w.rows[i])) w.rows.erase(w.rows.begin() + static_cast<std::ptrdiff_t>(i));
    const int count = static_cast<int>(w.part->Resources.Count());
    for (int i = 0; i < count; ++i) {
        PartResource& r = w.part->Resources.At(i);
        if (r.info == nullptr) continue;
        const int id = r.info->id();
        const auto at = std::find_if(w.rows.begin(), w.rows.end(), [&](const RowPtr& row) { return row->resourceId == id; });
        // CanActivateResource (:1025): without its resource row the window leaves the transfer row alone (it has lost validity by itself)
        if (r.maxAmount == 0.0 || FlightGlobals::ActiveVessel != w.part->vessel || !r.isVisible) continue;
        if (r.info->resourceTransferMode() != 0 /* ResourceTransferMode.NONE */ && ShowTransfers(*w.part, id)) {
            if (at != w.rows.end()) continue;
            auto row = std::make_shared<Row>();
            row->partId = w.partId;
            row->resourceId = id;
            row->part = w.part;
            row->resource = &r;
            SetupResourceTransfer(row);
            w.rows.push_back(std::move(row));
        } else if (at != w.rows.end()) {
            w.rows.erase(at);
        }
    }
    for (size_t i = 0; i < w.rows.size(); ++i) UpdateItem(*w.rows[i]);
    return true;
}

// the row's window is open, and the windows are shown at all
bool PartTransferHost::ActiveInHierarchy(const Row& row) const { return row.active && (!showWindows || showWindows()); }

// UIPartActionResourceTransfer.cs:101
void PartTransferHost::UpdateItem(Row& row) {
    const double universalTime = Planetarium::GetUniversalTime();
    if (row.state == FlowState::In) {
        bool stop = row.resource->amount >= row.resource->maxAmount || row.transferFraction == 0.0;
        if (!stop) {
            stop = true;
            for (size_t i = row.targets.size(); i-- > 0;) {
                const RowPtr t = row.targets[i].lock();
                if (t && ActiveInHierarchy(*t) && t->state != FlowState::None) {
                    stop = false;
                    break;
                }
            }
        }
        if (stop) {
            row.FlowStop();
        } else {
            const double share = row.resource->maxAmount / 20.0 / row.transferFraction *
                                 dotnet::Math::Round(universalTime - row.lastUT, 2, dotnet::MidpointRounding::ToEven);
            for (size_t i = 0; i < row.targets.size(); ++i) {
                const RowPtr t = row.targets[i].lock();
                if (!t || !ActiveInHierarchy(*t) || t->state != FlowState::Out || t->resource == nullptr) continue;
                double val = share;
                val = std::min(val, t->resource->amount);
                val = std::min(val, row.resource->maxAmount - row.resource->amount);
                row.part->TransferResource(*row.resource, val, t->part);
                t->part->TransferResource(*t->resource, 0.0 - val, row.part);
            }
        }
    } else if (row.state == FlowState::Out && row.resource->amount <= 0.0) {
        row.FlowStop();
    }
    row.lastUT = universalTime;
}

// The end of SelectPart (UIPartActionController.cs:485-503): after a window was made or shown again
void PartTransferHost::OnOpened(Window& w) {
    if (w.rows.empty()) return;
    const int id = w.rows.front()->resourceId;
    for (auto& other : windows_) {
        const bool has = std::any_of(other->rows.begin(), other->rows.end(), [&](const RowPtr& r) { return r->resourceId == id; });
        if (has) {
            for (const RowPtr& r : other->rows) SetupResourceTransfer(r);
        } else if (other->part != nullptr) {
            CreatePartList(*other, true);  // ContainsResourceControl: ShowTransfers has made sure that it has the resource
        }
    }
}

void PartTransferHost::SetWindows(const uint32_t* partIds, size_t count) {
    Resolve();
    const auto wanted = [&](uint32_t id) { return std::find(partIds, partIds + count, id) != partIds + count; };
    // Deselect (UIPartActionController.cs:510): hidden, not destroyed
    for (size_t i = windows_.size(); i-- > 0;) {
        if (wanted(windows_[i]->partId)) continue;
        for (RowPtr& r : windows_[i]->rows) r->active = false;
        hidden_.push_back(std::move(windows_[i]));
        windows_.erase(windows_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    // host glue: hidden windows of parts that are gone. The rows that still name theirs as a target would have skipped it.
    for (size_t i = hidden_.size(); i-- > 0;) {
        if (hidden_[i]->part != nullptr) continue;
        for (auto* list : {&windows_, &hidden_})
            for (auto& w : *list)
                for (RowPtr& r : w->rows)
                    r->targets.erase(std::remove_if(r->targets.begin(), r->targets.end(),
                                                    [&](const std::weak_ptr<Row>& t) { return t.lock() && t.lock()->partId == hidden_[i]->partId; }),
                                     r->targets.end());
        hidden_.erase(hidden_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    for (size_t n = 0; n < count; ++n) {
        const auto is = [&](const std::unique_ptr<Window>& w) { return w->partId == partIds[n]; };
        if (std::any_of(windows_.begin(), windows_.end(), is)) continue;
        Part* part = loadedPart ? loadedPart(partIds[n]) : nullptr;
        if (part == nullptr) continue;
        const auto old = std::find_if(hidden_.begin(), hidden_.end(), is);
        if (old != hidden_.end()) {
            windows_.push_back(std::move(*old));
            hidden_.erase(old);
            for (RowPtr& r : windows_.back()->rows) r->active = true;
        } else {
            windows_.push_back(std::make_unique<Window>());
            windows_.back()->partId = partIds[n];
            windows_.back()->part = part;
            CreatePartList(*windows_.back(), true);
        }
        OnOpened(*windows_.back());
    }
}

// UIPartActionController.cs:276
void PartTransferHost::UpdateActiveWindows() {
    FlushCrew();
    if (windows_.empty()) return;
    Resolve();
    transfers_.clear();
    if (InputLockManager::IsAllLocked(ControlTypes::All)) return;  // UIPartActionWindow.cs:1789
    std::vector<bool> gone(windows_.size(), false);
    for (size_t i = windows_.size(); i-- > 0;) gone[i] = !CreatePartList(*windows_[i], false);
    for (size_t i = windows_.size(); i-- > 0;)
        if (gone[i]) windows_.erase(windows_.begin() + static_cast<std::ptrdiff_t>(i));
}

// The three buttons: OnBtnIn, OnBtnOut and OnBtnStop (UIPartActionResourceTransfer.cs:184, 206, 228)
void PartTransferHost::Press(uint32_t partId, const std::string& resource, FlowState direction) {
    if (!InputLockManager::IsUnlocked(ControlTypes::TWEAKABLES_ANYCONTROL)) return;  // transferRequiresFullControl is never set
    if (showWindows && !showWindows()) return;  // no button to click
    Resolve();
    RowPtr row;
    for (auto& w : windows_)
        if (w->partId == partId)
            for (RowPtr& r : w->rows)
                if (r->resource != nullptr && r->resource->resourceName == resource) row = r;
    if (!row) return;
    std::vector<RowPtr> targets;
    for (const std::weak_ptr<Row>& t : row->targets)
        if (RowPtr p = t.lock(); p && p->resource != nullptr) targets.push_back(std::move(p));
    double sharers = 0.0;
    switch (direction) {
        case FlowState::In:
            for (size_t i = targets.size(); i-- > 0;) {
                if (!targets[i]->active) continue;
                if (targets[i]->resource->amount > 0.0) sharers += 1.0;
                targets[i]->FlowOut();
            }
            row->FlowIn(sharers);
            break;
        case FlowState::Out:
            row->FlowOut();
            for (size_t i = targets.size(); i-- > 0;)
                if (targets[i]->active && targets[i]->resource->amount < targets[i]->resource->maxAmount) sharers += 1.0;
            for (size_t i = targets.size(); i-- > 0;) targets[i]->FlowIn(sharers);
            break;
        case FlowState::None:
            row->FlowStop();
            for (size_t i = targets.size(); i-- > 0;)
                if (targets[i]->active) targets[i]->FlowStop();
            break;
    }
}

std::vector<PartTransferHost::RowView> PartTransferHost::Rows(uint32_t partId) const {
    std::vector<RowView> out;
    for (const auto& w : windows_) {
        if (partId != 0 && w->partId != partId) continue;
        for (const RowPtr& r : w->rows) {
            RowView v;
            v.partId = r->partId;
            v.resourceId = r->resourceId;
            v.state = r->state;
            if (const PartResourceDefinition* d = PartResourceLibrary::Instance()->GetDefinition(r->resourceId)) v.name = d->name();
            out.push_back(std::move(v));
        }
    }
    return out;
}

// ---- crew ------------------------------------------------------------------------------------------------------------------------

// CrewHatchController.cs:185
void PartTransferHost::OnTransferBtn(uint32_t partId, const std::string& name) {
    if (crew_ || PartItemTransfer::Instance != nullptr) return;  // CrewHatchController.cs:102: no dialog while one runs
    Part* part = loadedPart ? loadedPart(partId) : nullptr;
    if (part == nullptr || part->vessel == nullptr) return;
    for (const std::shared_ptr<ProtoCrewMember>& pcm : part->protoModuleCrew) {
        if (!pcm || pcm->inactive() || pcm->name().value_or("") != name) continue;
        events::GameEvents::onAttemptTransfer.Fire(pcm.get(), part, nullptr);
        crewDone_ = false;
        crewMessages_ = 1;
        crew_ = CrewTransfer::Create(*part, pcm, [this](PartItemTransfer::DismissAction, Part*) { crewDone_ = true; });
        InputLockManager::SetControlLock(~(ControlTypes::UI | ControlTypes::CAMERAMODES | ControlTypes::CAMERACONTROLS), kItemTransferLock);
        return;
    }
}

// its messages, and its end: CrewHatchController.OnCrewTransferDone drops the object while its own Dismiss is still running
void PartTransferHost::FlushCrew() {
    if (!crew_) return;
    for (; crewMessages_ < crew_->screenMessages.size(); ++crewMessages_)
        if (screenMessage) screenMessage(crew_->screenMessages[crewMessages_], 3.0f);  // scMsgWarning
    if (!crewDone_) return;
    crew_.reset();
    crewDone_ = false;
    InputLockManager::RemoveControlLock(kItemTransferLock);
}

void PartTransferHost::LateUpdate(bool escapeUp) {
    if (crew_ && !crewDone_) crew_->LateUpdate(escapeUp);
    FlushCrew();
}

bool PartTransferHost::Crew(CrewView& out) const {
    if (!crew_ || crewDone_) return false;
    out.partId = crew_->srcPart->fields.flightID;
    out.crewName = crew_->crew->name().value_or("");
    out.instruction = crew_->screenMessages.empty() ? std::string() : crew_->screenMessages.front();
    for (const auto& [part, kind] : crew_->partSelectors)
        if (kind != 2) (kind == 1 ? out.freeParts : out.fullParts).push_back(part->fields.flightID);
    return true;
}

bool PartTransferHost::Command(const kspcore_command& c) {
    const std::string text = c.text != nullptr ? c.text : "";
    switch (c.kind) {
        case KSPCORE_CMD_RESOURCE_TRANSFER:
            if (c.i1 >= KSPCORE_RESOURCE_TRANSFER_NONE && c.i1 <= KSPCORE_RESOURCE_TRANSFER_IN)
                Press(static_cast<uint32_t>(c.i0), text, static_cast<FlowState>(c.i1));
            return true;
        case KSPCORE_CMD_CREW_TRANSFER_START: OnTransferBtn(static_cast<uint32_t>(c.i0), text); return true;
        case KSPCORE_CMD_CREW_TRANSFER_PICK:
            // PartSelector: the click on a highlighted part. After the move the object waits a frame for the interiors (CrewTransfer.cs:98).
            if (crew_ && !crewDone_ && crew_->tgtPart == nullptr) {
                const auto selectors = crew_->partSelectors;
                for (const auto& [part, kind] : selectors) {
                    if (part->fields.flightID != static_cast<uint32_t>(c.i0)) continue;
                    if (kind == 1) crew_->OnPartSelect(part);
                    else if (kind == 0) crew_->OnSemiValidPartSelect(part);
                    else crew_->OnSrcPartSelect(part);
                    break;
                }
            }
            FlushCrew();
            return true;
        case KSPCORE_CMD_CREW_TRANSFER_CANCEL:
            if (crew_ && !crewDone_) crew_->LateUpdate(true);
            FlushCrew();
            return true;
        default: return false;
    }
}

}  // namespace ksp::host
