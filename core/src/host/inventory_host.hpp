// WP-33b: the inventories, ground-part placement and the EVA construction panel in the game host (kspcore/kspcore_inventory.h). The rules are
// the WP-33 ports (ModuleInventoryPart, UIPartActionInventorySlot, EVAConstructionModeController); this file is what KSP gets from Unity's
// scene: which inventories exist, the cursor, the reach of the active vessel, Physics.Raycast and Part bounds of a placement, Game.AddVessel.
//
// Nothing here is created before the first call of the header, a kerbal outside or a ground part (a flight without them is as it was).
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ksp/core/coroutine.hpp"
#include "ksp/inventory/construction.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/parts/part_colliders.hpp"
#include "ksp/physics/physics_world.hpp"
#include "kspcore/kspcore_inventory.h"

namespace ksp {
class Part;
class Vessel;
class ProtoVessel;
namespace physics {
class PhysicsBubble;
}
namespace mu {
class PartModelRig;
}
}  // namespace ksp

namespace ksp::host {

class ConstructionHost;

// a part's collider components where the part stands; `triggersOnly`: the trigger volumes, which the physics world does not hold
std::vector<physics::PlacedShape> PlacedColliders(std::vector<mu::PartColliderShape> shapes, const PartTransform& t, bool triggersOnly);

struct InventoryHostScene {
    bool editor = false;
    std::function<void(const std::string&, float)> screenMessage;
    std::function<std::vector<Part*>()> editorParts;  // the ship's parts
    // flight only
    physics::PhysicsBubble* bubble = nullptr;
    std::function<std::vector<mu::PartColliderShape>(Part&)> partShapes;
    std::function<bool()> mapShown;
    std::function<void(std::unique_ptr<Vessel>, std::shared_ptr<ProtoVessel>)> adoptVessel;  // the flight owns a vessel this host made
    // WP-33d: construction with the mouse
    std::function<const mu::PartModelRig*(Part&)> partRig;
    std::function<std::vector<mu::PartColliderShape>(const Part&)> partFileShapes;
    std::function<bool()> pointerOverUI;
    std::function<void(const std::string&)> soundCue;  // an AudioClip field's name
};

class InventoryHost {
public:
    explicit InventoryHost(InventoryHostScene scene);
    ~InventoryHost();
    InventoryHost(const InventoryHost&) = delete;
    InventoryHost& operator=(const InventoryHost&) = delete;

    void Update(float deltaTime);  // once per frame, with the part modules' Update
    void ReturnHeld();             // before a quicksave and at the scene's end

    int Reason() const { return reason_; }
    const char* Refusal() const { return refusal_.c_str(); }

    size_t Containers(kspcore_inventory_container* out, size_t capacity);
    size_t Slots(uint32_t partId, const std::string& kerbal, kspcore_inventory_slot* out, size_t capacity);
    bool Pick(uint32_t partId, const std::string& kerbal, int slot, uint32_t flags);
    int Put(uint32_t partId, const std::string& kerbal, int slot, uint32_t flags);
    bool Preview(uint32_t partId, const std::string& kerbal, int slot, uint32_t flags, kspcore_inventory_preview& out);
    bool Held(kspcore_inventory_held& out);
    bool Return();
    bool HoldNew(const std::string& partName);
    bool Discard();
    bool Place(uint32_t partId, int slot);
    bool Placement(kspcore_inventory_placement& out);
    bool PlaceButton(bool confirm);
    bool ConstructionOpen(bool open);
    bool ConstructionState(kspcore_construction_state& out);
    ConstructionHost* Construction() { return mouse_.get(); }  // flight only

private:
    struct Entry {
        uint32_t partId = 0, vesselId = 0, flags = 0;
        std::string kerbal;
        Part* part = nullptr;
        ModuleInventoryPart* module = nullptr;
        float distance = 0.0f;
    };
    struct Ref {
        uint32_t partId = 0;
        std::string kerbal;
        int slot = -1;
    };

    std::vector<Entry> List();
    std::optional<Entry> Find(uint32_t partId, const std::string& kerbal);
    UIPartActionInventory& Grid(const Entry& e);
    void Prune(const std::vector<Entry>& live);
    void DropGrids(const std::set<ModuleInventoryPart*>& dead);
    void ForgetSlots(const UIPartActionInventory& grid);  // the cursor points to none of them any more
    bool Fail(int reason, const std::string& message = {});
    UIPartActionInventorySlot* SlotFor(const Entry& e, int slot);
    bool StoreHeld(const Entry& e, int slot);  // the cursor's part into an empty slot, or onto a stack of its kind
    bool BackToOrigin(const std::vector<Entry>& list);
    bool UndoSwap(const std::vector<Entry>& list);
    bool StoreAnywhere(const std::vector<Entry>& list);
    int Hover(const Entry& e, UIPartActionInventorySlot& slot, uint32_t flags);  // the limits the slot would give
    void EndHover(ModuleInventoryPart& m);
    const char* Keep(const std::string& s) {
        text_.push_back(s);
        return text_.back().c_str();
    }

    // flight
    void PlacementKeys();
    void GroundParts();
    ModuleInventoryPart* ActiveKerbalModule() const;
    bool Raycast(const Vector3f& origin, const Vector3f& direction, float distance, PlacementRayHit& hit) const;
    float BoundsPoints(Part& p, const Vector3f& normal, float& centerPointOffset) const;
    int Overlaps(Part& ghost) const;  // the colliders the ghost of a placement touches
    Bounds PartBound(Part& p) const;
    void AddVessel(const ConfigNode& node);
    bool TakeRepairKits(int repairKitsNecessary, bool wheel);
    bool RepackAllowed();
    void OnPartDie(Part* p);
    void OnCrewMoved(events::GameEvents::FromToAction<Part*, Part*> data);
    void OnQuicksave() { ReturnHeld(); }

    InventoryHostScene scene_;
    CoroutineScheduler scheduler_;
    std::unique_ptr<UIPartActionControllerInventory> cursor_;
    std::unique_ptr<EVAConstructionModeController> construction_;
    std::unique_ptr<EVAConstructionModeEditor> constructionEditor_;
    std::unique_ptr<EVAConstructionToolsUI> constructionTools_;
    std::unique_ptr<ConstructionHost> mouse_;
    std::map<ModuleInventoryPart*, std::unique_ptr<UIPartActionInventory>> grids_;
    std::set<std::shared_ptr<ProtoCrewMember>> staleCrew_;  // crew whose cached inventory module is re-read at the next call
    std::optional<Ref> origin_;                             // where the held part came from
    std::vector<Ref> swaps_;                                // the slots the cursor's part was swapped out of since the pick
    bool undone_ = false;                                   // a swap was undone by the running ReturnHeld
    ModuleInventoryPart* placing_ = nullptr;
    uint32_t placingPart_ = 0;
    bool confirm_ = false, cancel_ = false;
    size_t serenityMessages_ = 0;
    int reason_ = 0;
    std::string refusal_, lastMessage_;
    int messages_ = 0;
    std::deque<std::string> text_;
};

}  // namespace ksp::host
