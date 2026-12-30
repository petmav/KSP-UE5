// WP-33b: src/host/inventory_host.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "inventory_host.hpp"
#include "construction_host.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "ksp/modules/eva_repair.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/kerbals/crew_manifest.hpp"
#include "ksp/core/log.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/modules/module_cargo_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_loader.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/save/game.hpp"
#include "ksp/serenity/ground_modules.hpp"
#include "ksp/serenity/serenity_env.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

using GE = events::GameEvents;
using Expansions::Serenity::SerenityEnvironment;

namespace {
// LayerUtil.DefaultEquivalent, and the terrain layer of ModuleInventoryPart.cs:607
constexpr int kPlacementMask = 8519681 | 0x8000;

ModuleInventoryPart* InventoryOf(Part& p) { return dynamic_cast<ModuleInventoryPart*>(p.FindModuleOfClass("ModuleInventoryPart")); }

ModuleCargoPart* CargoOf(const Part& p) { return dynamic_cast<ModuleCargoPart*>(const_cast<Part&>(p).FindModuleOfClass("ModuleCargoPart")); }

const AvailablePart* InfoOf(const std::string& name) {
    return PartLoader::Instance() != nullptr ? PartLoader::Instance()->getPartInfoByName(name) : nullptr;
}

std::string Signature(ModuleInventoryPart& m) {
    std::string s;
    for (int i = 0; i < m.InventorySlots(); ++i) {
        std::shared_ptr<StoredPart> sp;
        if (!m.storedPartsNull && m.storedParts.TryGetValue(i, sp)) s += sp->partName + "*" + std::to_string(sp->quantity) + "/" + sp->variantName;
        s += ';';
    }
    return s;
}
}  // namespace

InventoryHost::InventoryHost(InventoryHostScene scene) : scene_(std::move(scene)) {
    InventoryEnvironment::scheduler = &scheduler_;
    RepairEnvironment::takeRepairKits = [this](int kits, bool wheel) { return TakeRepairKits(kits, wheel); };
    RepairEnvironment::repackAllowed = [this] { return RepackAllowed(); };
    InventoryEnvironment::postScreenMessage = [this](const std::string& text, float duration) {
        lastMessage_ = text;
        ++messages_;
        if (scene_.screenMessage) scene_.screenMessage(text, duration);
    };
    InventoryEnvironment::universalTime = [] { return Planetarium::GetUniversalTime(); };
    InventoryEnvironment::inventoryDestroyed = [this](ModuleInventoryPart& m) {  // unloaded with its ship, deleted in the editor (OnPartDie does not see these)
        if (placing_ == &m) placing_ = nullptr;
        DropGrids({&m});
        if (cursor_->currentInventory == &m) cursor_->currentInventory = nullptr;
        if (!construction_) return;
        for (const auto& u : construction_->uiInventories)
            if (u->inventoryPartModule == &m) ForgetSlots(*u);
        construction_->Forget(m);
    };
    cursor_ = std::make_unique<UIPartActionControllerInventory>();
    UIPartActionControllerInventory::Instance = cursor_.get();
    cursor_->Start();
    GE::onGameAboutToQuicksave.Add(this, &InventoryHost::OnQuicksave);
    GE::onPartDie.Add(this, &InventoryHost::OnPartDie);
    GE::onCrewOnEva.Add(this, &InventoryHost::OnCrewMoved);
    GE::onCrewBoardVessel.Add(this, &InventoryHost::OnCrewMoved);
    if (scene_.editor) return;

    // the flight scene's construction panel (WP-33 "Host contract")
    construction_ = std::make_unique<EVAConstructionModeController>();
    constructionEditor_ = std::make_unique<EVAConstructionModeEditor>();
    constructionTools_ = std::make_unique<EVAConstructionToolsUI>();
    construction_->evaEditor = constructionEditor_.get();
    construction_->evaToolsUI = constructionTools_.get();
    construction_->Start();
    constructionEditor_->Awake();
    EVAConstructionModeController::hooks.mapIsEnabled = scene_.mapShown;
    // EVAConstructionModeController.cs:388: an engineer (or a game without experience, where every kerbal has the skill)
    EVAConstructionModeController::hooks.repairSkillAtLeastZero = [](Vessel& v) { return v.GetVesselValues().RepairSkill.value() >= 0; };
    mouse_ = std::make_unique<ConstructionHost>(scene_, *construction_, *constructionEditor_, *constructionTools_);

    InventoryEnvironment::addVessel = [this](const ConfigNode& node) -> ProtoVessel* {
        AddVessel(node);
        return nullptr;
    };
    InventoryEnvironment::uniqueFlightID = [] {
        Game* game = HighLogic::CurrentGame();
        return ShipConstruction::GetUniqueFlightID(game != nullptr ? game->flightState.get() : nullptr);
    };
    InventoryEnvironment::bodyRotation = [] {
        return FlightGlobals::currentMainBody != nullptr ? FlightGlobals::currentMainBody->rotation.ToQuaternionf() : Quaternionf::identity();
    };
    InventoryEnvironment::raycast = [this](const Vector3f& o, const Vector3f& d, float distance, PlacementRayHit& hit) {
        return Raycast(o, d, distance, hit);
    };
    InventoryEnvironment::getBoundsPoints = [this](Part& p, const Vector3f& n, float& centre) { return BoundsPoints(p, n, centre); };
    InventoryEnvironment::getPartRendererBound = [this](Part& p) { return PartBound(p); };
    InventoryEnvironment::currentCollisionCount = [this](Part& p) { return Overlaps(p); };
}

InventoryHost::~InventoryHost() {
    RepairEnvironment::takeRepairKits = nullptr;
    RepairEnvironment::repackAllowed = nullptr;
    GE::onGameAboutToQuicksave.Remove(this, &InventoryHost::OnQuicksave);
    GE::onPartDie.Remove(this, &InventoryHost::OnPartDie);
    GE::onCrewOnEva.Remove(this, &InventoryHost::OnCrewMoved);
    GE::onCrewBoardVessel.Remove(this, &InventoryHost::OnCrewMoved);
    if (placing_ != nullptr) placing_->CancelPartPlacementMode();
    scheduler_.StopAllCoroutines(0);
    // the slots' OnDestroy asks the cursor: it forgets them first
    cursor_->currentInventorySlotClicked = nullptr;
    cursor_->currentInventorySlotHovered = nullptr;
    cursor_->currentInventorySlotEmptied = nullptr;
    std::set<ModuleInventoryPart*> all;
    for (const auto& g : grids_) all.insert(g.first);
    DropGrids(all);
    InventoryEnvironment::inventoryDestroyed = nullptr;
    cursor_->ResetInventoryCacheValues();
    cursor_->OnDestroy();
    UIPartActionControllerInventory::Instance = nullptr;
    UIPartActionControllerInventory::stackSize = 0;
    UIPartActionControllerInventory::heldPartIsStack = false;
    if (construction_) {
        mouse_.reset();
        EVAConstructionModeController::hooks.repairSkillAtLeastZero = nullptr;
        constructionEditor_.reset();
        construction_.reset();
        constructionTools_.reset();
        EVAConstructionModeController::hooks.mapIsEnabled = nullptr;
        InventoryEnvironment::addVessel = nullptr;
        InventoryEnvironment::uniqueFlightID = nullptr;
        InventoryEnvironment::bodyRotation = nullptr;
        InventoryEnvironment::raycast = nullptr;
        InventoryEnvironment::getBoundsPoints = nullptr;
        InventoryEnvironment::getPartRendererBound = nullptr;
        InventoryEnvironment::currentCollisionCount = nullptr;
        SerenityEnvironment::activeKerbalInventory.reset();
    }
    InventoryEnvironment::postScreenMessage = nullptr;
    InventoryEnvironment::universalTime = nullptr;
    InventoryEnvironment::scheduler = nullptr;
}

// ---- events ----------------------------------------------------------------------------------------------------------------------

void InventoryHost::OnPartDie(Part* p) {
    if (p == nullptr) return;
    std::set<ModuleInventoryPart*> dead;
    if (ModuleInventoryPart* m = InventoryOf(*p)) {
        dead.insert(m);
        if (m == placing_) {
            placing_->CancelPartPlacementMode();
            placing_ = nullptr;
        }
    }
    DropGrids(dead);
}

// ProtoCrewMember.kerbalModule (ProtoCrewMember.cs:348-368) keeps the module it made; SaveInventory (:831) on leaving and boarding does
// not load it again. Here it is read from the node again, so that a seat shows what its kerbal brought back (core/STATUS.md WP-33b).
void InventoryHost::OnCrewMoved(events::GameEvents::FromToAction<Part*, Part*> data) {
    for (Part* p : {data.from, data.to})
        if (p != nullptr)
            for (const std::shared_ptr<ProtoCrewMember>& c : p->protoModuleCrew)
                if (c) staleCrew_.insert(c);
}

void InventoryHost::ForgetSlots(const UIPartActionInventory& grid) {
    for (const auto& s : grid.slotButton) {
        if (cursor_->currentInventorySlotClicked == s.get()) cursor_->currentInventorySlotClicked = nullptr;
        if (cursor_->currentInventorySlotHovered == s.get()) cursor_->currentInventorySlotHovered = nullptr;
        if (cursor_->currentInventorySlotEmptied == s.get()) cursor_->currentInventorySlotEmptied = nullptr;
    }
}

void InventoryHost::DropGrids(const std::set<ModuleInventoryPart*>& dead) {
    for (ModuleInventoryPart* m : dead) {
        const auto it = grids_.find(m);
        if (it == grids_.end()) continue;
        ForgetSlots(*it->second);
        if (cursor_->currentInventory == m) cursor_->currentInventory = nullptr;
        if (m->pawInventory == it->second.get()) {
            m->pawInventory = nullptr;
            m->pawInventoryActive = false;
        }
        grids_.erase(it);
    }
}

// ---- containers ------------------------------------------------------------------------------------------------------------------

std::vector<InventoryHost::Entry> InventoryHost::List() {
    for (const std::shared_ptr<ProtoCrewMember>& c : staleCrew_) {
        for (auto it = grids_.begin(); it != grids_.end();) {
            ModuleInventoryPart* m = (it++)->first;
            if (m->kerbalReference == c) DropGrids({m});
        }
        KerbalInventory::Forget(c.get());
    }
    staleCrew_.clear();

    std::vector<Entry> out;
    Vessel* active = scene_.editor ? nullptr : FlightGlobals::ActiveVessel;
    auto add = [&](Part& p, ModuleInventoryPart* m, const ProtoCrewMember* crew) {
        if (m == nullptr || m->storedPartsNull) return;
        Entry e;
        e.partId = scene_.editor ? p.instanceID : p.fields.flightID;
        e.vesselId = p.vessel != nullptr && !scene_.editor ? p.vessel->persistentId : 0u;
        e.part = &p;
        e.module = m;
        if (crew != nullptr) e.kerbal = const_cast<ProtoCrewMember*>(crew)->name().value_or("");
        if (crew != nullptr || p.isKerbalEVA()) e.flags |= KSPCORE_INVENTORY_KERBAL;
        if (m->HasPackedVolumeLimit()) e.flags |= KSPCORE_INVENTORY_VOLUME_LIMIT;
        if (m->HasMassLimit()) e.flags |= KSPCORE_INVENTORY_MASS_LIMIT;
        if (scene_.editor) {
            e.flags |= KSPCORE_INVENTORY_IN_REACH;
        } else if (active != nullptr) {
            e.distance = (p.partTransform.position - active->vesselTransform.position).magnitude();
            const bool own = p.vessel == active;
            if (own) e.flags |= KSPCORE_INVENTORY_ACTIVE_VESSEL;
            // UIPartActionWindow.cs:580 (the active vessel's own parts); EVAConstructionModeController.cs:521 (the others)
            if ((own && !active->isEVA()) || InventoryEnvironment::EVA_INVENTORY_RANGE > e.distance) e.flags |= KSPCORE_INVENTORY_IN_REACH;
        }
        out.push_back(std::move(e));
    };
    auto addCrew = [&](Part& p, const std::shared_ptr<ProtoCrewMember>& c) {
        if (!c) return;
        ModuleInventoryPart* m = nullptr;
        try {
            m = KerbalInventory::ModuleFor(*c);
        } catch (const std::exception& e) {
            log::Warning(std::string("[KspHost.Inventory] no inventory for a crew member: ") + e.what());
        }
        if (m != nullptr) m->transformPosition = p.partTransform.position;  // EVAConstructionModeController.cs:496
        add(p, m, c.get());
    };
    if (scene_.editor) {
        VesselCrewManifest* manifest = ShipConstruction::ShipManifest;
        for (Part* p : scene_.editorParts()) {
            add(*p, InventoryOf(*p), nullptr);
            if (manifest == nullptr) continue;
            const VesselCrewManifest::PartManifest pcm = manifest->GetPartCrewManifest(p->fields.craftID);
            if (pcm)
                for (const std::shared_ptr<ProtoCrewMember>& c : pcm->GetPartCrew()) addCrew(*p, c);
        }
    } else {
        for (Vessel* v : FlightGlobals::Vessels) {
            if (v == nullptr || !v->loaded) continue;
            for (Part* p : v->parts) {
                if (p == nullptr) continue;
                if (!(p->isKerbalEVA() && v->parts.size() > 1)) add(*p, InventoryOf(*p), nullptr);  // :488
                if (!v->isEVA())
                    for (const std::shared_ptr<ProtoCrewMember>& c : p->protoModuleCrew) addCrew(*p, c);
            }
        }
    }
    Prune(out);
    for (const Entry& e : out) e.module->UpdateCapacityValues();
    return out;
}

void InventoryHost::Prune(const std::vector<Entry>& live) {
    std::set<ModuleInventoryPart*> dead;
    for (const auto& g : grids_) dead.insert(g.first);
    for (const Entry& e : live) dead.erase(e.module);
    DropGrids(dead);
}

std::optional<InventoryHost::Entry> InventoryHost::Find(uint32_t partId, const std::string& kerbal) {
    for (Entry& e : List())
        if (e.partId == partId && e.kerbal == kerbal) return e;
    return std::nullopt;
}

UIPartActionInventory& InventoryHost::Grid(const Entry& e) {
    std::unique_ptr<UIPartActionInventory>& g = grids_[e.module];
    if (!g) {
        g = std::make_unique<UIPartActionInventory>();
        g->SetupPaw(*e.module, e.module->InventorySlots());
    }
    return *g;
}

UIPartActionInventorySlot* InventoryHost::SlotFor(const Entry& e, int slot) {
    UIPartActionInventory& g = Grid(e);
    if (slot < 0 || slot >= static_cast<int>(g.slotButton.size())) return nullptr;
    return g.slotButton[static_cast<size_t>(slot)].get();
}

size_t InventoryHost::Containers(kspcore_inventory_container* out, size_t capacity) {
    text_.clear();
    const std::vector<Entry> list = List();
    for (size_t i = 0; i < list.size() && i < capacity; ++i) {
        const Entry& e = list[i];
        ModuleInventoryPart& m = *e.module;
        kspcore_inventory_container c{};
        c.struct_size = sizeof c;
        c.flags = e.flags;
        c.part_id = e.partId;
        c.vessel_id = e.vesselId;
        c.kerbal = Keep(e.kerbal);
        c.title = Keep(e.kerbal.empty() || m.kerbalReference == nullptr ? (e.part->partInfo != nullptr ? e.part->partInfo->title : e.part->gameObjectName)
                                                                        : m.kerbalReference->displayName());
        c.part_name = Keep(e.part->partInfo != nullptr ? e.part->partInfo->name : e.part->gameObjectName);
        c.slots = m.InventorySlots();
        c.free_slots = m.TotalEmptySlots();
        c.volume_occupied = m.volumeOccupied;
        c.volume_limit = m.packedVolumeLimit();
        c.mass_occupied = m.massOccupied;
        c.mass_limit = m.massLimit();
        c.distance = e.distance;
        out[i] = c;
    }
    return list.size();
}

size_t InventoryHost::Slots(uint32_t partId, const std::string& kerbal, kspcore_inventory_slot* out, size_t capacity) {
    text_.clear();
    const std::optional<Entry> e = Find(partId, kerbal);
    if (!e) {
        Fail(KSPCORE_INVENTORY_NO_CONTAINER);
        return 0;
    }
    ModuleInventoryPart& m = *e->module;
    const int n = m.InventorySlots();
    for (int i = 0; i < n && static_cast<size_t>(i) < capacity; ++i) {
        kspcore_inventory_slot s{};
        s.struct_size = sizeof s;
        s.slot = i;
        s.part_name = s.title = s.variant = "";
        std::shared_ptr<StoredPart> sp;
        if (m.storedParts.TryGetValue(i, sp)) {
            s.part_name = Keep(sp->partName);
            s.variant = Keep(sp->variantName);
            s.quantity = sp->quantity;
            s.stack_capacity = sp->stackCapacity;
            const AvailablePart* ap = InfoOf(sp->partName);
            if (ap != nullptr && ap->partPrefab) {
                s.title = Keep(ap->title);
                s.part_mass = m.GetPartMass(*ap->partPrefab);
                if (ModuleCargoPart* c = CargoOf(*ap->partPrefab)) s.packed_volume = c->packedVolume();
                s.deployable = ap->partPrefab->isGroundDeployable() ? 1u : 0u;
            }
        }
        out[i] = s;
    }
    return static_cast<size_t>(n);
}

// ---- the cursor ------------------------------------------------------------------------------------------------------------------

bool InventoryHost::Fail(int reason, const std::string& message) {
    reason_ = reason;
    refusal_ = message;
    return false;
}

bool InventoryHost::Pick(uint32_t partId, const std::string& kerbal, int slot, uint32_t flags) {
    Fail(KSPCORE_INVENTORY_OK);
    const std::optional<Entry> e = Find(partId, kerbal);
    if (!e) return Fail(KSPCORE_INVENTORY_NO_CONTAINER);
    if (cursor_->CurrentCargoPart() != nullptr) return Fail(KSPCORE_INVENTORY_ALREADY_HOLDING);
    if (!(e->flags & KSPCORE_INVENTORY_IN_REACH)) return Fail(KSPCORE_INVENTORY_OUT_OF_REACH);
    UIPartActionInventorySlot* s = SlotFor(*e, slot);
    if (s == nullptr) return Fail(KSPCORE_INVENTORY_NO_SLOT);
    if (e->module->IsSlotEmpty(slot)) return Fail(KSPCORE_INVENTORY_EMPTY_SLOT);
    InventoryEnvironment::MODIFIER_KEY_DOWN = (flags & KSPCORE_INVENTORY_MODIFIER) != 0;
    s->SlotClicked();
    InventoryEnvironment::MODIFIER_KEY_DOWN = false;
    if (cursor_->CurrentCargoPart() == nullptr) return Fail(KSPCORE_INVENTORY_ERROR);
    origin_ = Ref{partId, kerbal, slot};
    swaps_.clear();
    return true;
}

// UIPartActionInventorySlot.OnPointerEnter (UIPartActionInventorySlot.cs:479) and ModuleInventoryPart.Update's preview (:1181)
int InventoryHost::Hover(const Entry& e, UIPartActionInventorySlot& slot, uint32_t flags) {
    cursor_->currentInventorySlotHovered = &slot;
    e.module->showPreview = true;
    InventoryEnvironment::MODIFIER_KEY_DOWN = (flags & KSPCORE_INVENTORY_MODIFIER) != 0;
    e.module->Update();
    if (e.module->volumeCapacityReached) return KSPCORE_INVENTORY_VOLUME;
    return e.module->massCapacityReached ? KSPCORE_INVENTORY_MASS : KSPCORE_INVENTORY_OK;
}

void InventoryHost::EndHover(ModuleInventoryPart& m) {
    m.RestoreLimitsDisplay();
    cursor_->currentInventorySlotHovered = nullptr;
    m.showPreview = false;
    InventoryEnvironment::MODIFIER_KEY_DOWN = false;
}

int InventoryHost::Put(uint32_t partId, const std::string& kerbal, int slot, uint32_t flags) {
    Fail(KSPCORE_INVENTORY_OK);
    const std::optional<Entry> e = Find(partId, kerbal);
    if (!e) return Fail(KSPCORE_INVENTORY_NO_CONTAINER), 0;
    Part* held = cursor_->CurrentCargoPart();
    if (held == nullptr) return Fail(KSPCORE_INVENTORY_NOTHING_HELD), 0;
    if (!(e->flags & KSPCORE_INVENTORY_IN_REACH)) return Fail(KSPCORE_INVENTORY_OUT_OF_REACH), 0;
    UIPartActionInventorySlot* s = SlotFor(*e, slot);
    if (s == nullptr) return Fail(KSPCORE_INVENTORY_NO_SLOT), 0;
    ModuleCargoPart* cargo = CargoOf(*held);
    if (cargo == nullptr || !(cargo->packedVolume() >= 0.0f)) return Fail(KSPCORE_INVENTORY_NOT_STORABLE), 0;
    const std::string before = Signature(*e->module);
    const int stack = UIPartActionControllerInventory::stackSize;
    const int messages = messages_;
    const int limit = Hover(*e, *s, flags);
    s->SlotClicked();
    EndHover(*e->module);
    if (cursor_->CurrentCargoPart() == nullptr) {
        origin_.reset();
        swaps_.clear();
        return 1;
    }
    if (cursor_->CurrentCargoPart() != held) swaps_.push_back(Ref{partId, kerbal, slot});
    if (Signature(*e->module) != before || UIPartActionControllerInventory::stackSize != stack || cursor_->CurrentCargoPart() != held) return 2;
    if (messages_ != messages) return Fail(KSPCORE_INVENTORY_HAS_CHILDREN, lastMessage_), 0;
    return Fail(limit != KSPCORE_INVENTORY_OK ? limit : KSPCORE_INVENTORY_NOT_STORABLE), 0;
}

bool InventoryHost::Preview(uint32_t partId, const std::string& kerbal, int slot, uint32_t flags, kspcore_inventory_preview& out) {
    Fail(KSPCORE_INVENTORY_OK);
    const std::optional<Entry> e = Find(partId, kerbal);
    if (!e) return Fail(KSPCORE_INVENTORY_NO_CONTAINER);
    if (cursor_->CurrentCargoPart() == nullptr) return Fail(KSPCORE_INVENTORY_NOTHING_HELD);
    UIPartActionInventorySlot* s = SlotFor(*e, slot);
    if (s == nullptr) return Fail(KSPCORE_INVENTORY_NO_SLOT);
    Hover(*e, *s, flags);
    out.volume = e->module->volumeCapacity;
    out.mass = e->module->massCapacity;
    out.volume_over = e->module->volumeCapacityReached ? 1u : 0u;
    out.mass_over = e->module->massCapacityReached ? 1u : 0u;
    EndHover(*e->module);
    return true;
}

bool InventoryHost::Held(kspcore_inventory_held& out) {
    text_.clear();
    Part* held = cursor_->CurrentCargoPart();
    if (held == nullptr) return false;
    out.quantity = std::max(1, UIPartActionControllerInventory::stackSize);
    out.part_name = Keep(held->partInfo != nullptr ? held->partInfo->name : held->gameObjectName);
    out.title = Keep(held->partInfo != nullptr ? held->partInfo->title : held->gameObjectName);
    ModuleCargoPart* cargo = CargoOf(*held);
    out.packed_volume = cargo != nullptr ? cargo->packedVolume() : -1.0f;
    out.part_mass = f32store(fx(held->fields.mass) + fx(held->GetResourceMass()));
    return true;
}

// WP-33c. A part on the cursor is in no inventory, so a save would leave it out. KSP's ReturnHeldPart (UIPartActionControllerInventory.cs:420)
// only clicks the slot clicked last, and after a swap there is none: the part then stays on the cursor. That is replaced here by a fixed order
// that never drops a part while any slot can take it (core/STATUS.md WP-33c, "Deviations from KSP").
void InventoryHost::ReturnHeld() {
    if (mouse_) mouse_->BeforeSave();  // WP-33d: a part taken off the ship is in no inventory either
    if (cursor_->CurrentCargoPart() == nullptr) return;
    const std::vector<Entry> list = List();
    if (cursor_->CurrentCargoPart() == nullptr) return;
    if (cursor_->currentInventorySlotClicked != nullptr) cursor_->ReturnHeldPart();
    // back to where it was picked up; if that is taken, the swaps are undone one by one until it fits
    while (cursor_->CurrentCargoPart() != nullptr && !BackToOrigin(list))
        if (!UndoSwap(list)) break;
    if (cursor_->CurrentCargoPart() != nullptr) {
        // a part from the editor's list was never in an inventory: with the swaps undone it is dropped, as at the part list
        if (!origin_ && scene_.editor && swaps_.empty() && undone_) Discard();
        else if (origin_) StoreAnywhere(list);
    }
    undone_ = false;
    if (cursor_->CurrentCargoPart() == nullptr) {
        origin_.reset();
        swaps_.clear();
    }
}

bool InventoryHost::StoreHeld(const Entry& e, int slot) {
    Part* held = cursor_->CurrentCargoPart();
    ModuleInventoryPart& m = *e.module;
    if (held == nullptr || slot < 0 || slot >= m.InventorySlots()) return false;
    const std::string variant = held->variants != nullptr && held->variants->SelectedVariant() != nullptr ? held->variants->SelectedVariant()->name : "";
    const int quantity = std::max(1, UIPartActionControllerInventory::stackSize);
    if (m.IsSlotEmpty(slot)) {
        m.StoreCargoPartAtSlot(held, slot);
        if (quantity > 1) m.UpdateStackAmountAtSlot(slot, quantity, variant);
    } else {
        if (held->partInfo == nullptr || !m.CanStackInSlot(*held->partInfo, variant, slot)) return false;
        UIPartActionInventorySlot* s = SlotFor(e, slot);
        if (s == nullptr || s->CurrentStackedAmount() + quantity > s->MaxStackedAmount()) return false;
        m.UpdateStackAmountAtSlot(slot, s->CurrentStackedAmount() + quantity, variant);
    }
    UIPartActionControllerInventory::stackSize = 0;
    UIPartActionControllerInventory::heldPartIsStack = false;
    cursor_->ResetInventoryCacheValues();
    return true;
}

// the slot picked from, else a free one of the same container
bool InventoryHost::BackToOrigin(const std::vector<Entry>& list) {
    if (!origin_) return false;
    for (const Entry& e : list)
        if (e.partId == origin_->partId && e.kerbal == origin_->kerbal)
            return StoreHeld(e, origin_->slot) || StoreHeld(e, e.module->FirstEmptySlot());
    return false;
}

// the click that swapped, made again: the earlier part is on the cursor again and the other one back in its slot
bool InventoryHost::UndoSwap(const std::vector<Entry>& list) {
    if (swaps_.empty()) return false;
    const Ref swap = swaps_.back();
    swaps_.pop_back();
    for (const Entry& e : list) {
        if (e.partId != swap.partId || e.kerbal != swap.kerbal) continue;
        UIPartActionInventorySlot* s = SlotFor(e, swap.slot);
        if (s == nullptr) return false;
        Part* before = cursor_->CurrentCargoPart();
        s->SlotClicked();
        if (cursor_->CurrentCargoPart() == before) return false;
        undone_ = true;
        return true;
    }
    return false;
}

// Last resort (the origin is gone or full and there is no swap to undo): the origin's container, the other containers of its vessel, the
// containers in reach, then any loaded one. Those inside their limits come first; a part over a limit is better than a lost one.
bool InventoryHost::StoreAnywhere(const std::vector<Entry>& list) {
    Part* held = cursor_->CurrentCargoPart();
    if (held == nullptr || !origin_) return false;
    uint32_t vessel = 0;
    for (const Entry& e : list)
        if (e.partId == origin_->partId) vessel = e.vesselId;
    std::vector<std::pair<int, const Entry*>> order;
    for (const Entry& e : list) {
        const bool own = e.partId == origin_->partId && e.kerbal == origin_->kerbal;
        const int near = own ? 0 : e.vesselId == vessel ? 1 : (e.flags & KSPCORE_INVENTORY_IN_REACH) ? 2 : 3;
        order.emplace_back((e.module->HasCapacity(*held) ? 0 : 4) + near, &e);
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [rank, e] : order)
        for (int slot = 0; slot < e->module->InventorySlots(); ++slot)
            if (StoreHeld(*e, slot)) return true;
    return false;
}

bool InventoryHost::Return() {
    Fail(KSPCORE_INVENTORY_OK);
    ReturnHeld();
    return cursor_->CurrentCargoPart() == nullptr ? true : Fail(KSPCORE_INVENTORY_NO_SLOT);
}

bool InventoryHost::HoldNew(const std::string& partName) {
    Fail(KSPCORE_INVENTORY_OK);
    if (!scene_.editor) return Fail(KSPCORE_INVENTORY_WRONG_SCENE);
    if (cursor_->CurrentCargoPart() != nullptr) return Fail(KSPCORE_INVENTORY_ALREADY_HOLDING);
    const AvailablePart* ap = InfoOf(partName);
    if (ap == nullptr || !ap->partPrefab || CargoOf(*ap->partPrefab) == nullptr) return Fail(KSPCORE_INVENTORY_NOT_STORABLE);
    std::unique_ptr<Part> part = Part::Instantiate(*ap->partPrefab);
    part->partInfo = ap;
    part->gameObjectName = ap->name;
    cursor_->ConfigureInventoryPart(*part);
    Part* raw = part.get();
    cursor_->DestroyHeldOwner();
    cursor_->heldPartOwner = std::move(part);
    UIPartActionControllerInventory::stackSize = 1;
    UIPartActionControllerInventory::heldPartIsStack = false;
    cursor_->SetCurrentCargoPart(raw);
    origin_.reset();
    swaps_.clear();
    return true;
}

bool InventoryHost::Discard() {
    Fail(KSPCORE_INVENTORY_OK);
    if (!scene_.editor) return Fail(KSPCORE_INVENTORY_WRONG_SCENE);
    Part* held = cursor_->CurrentCargoPart();
    if (held == nullptr) return Fail(KSPCORE_INVENTORY_NOTHING_HELD);
    GE::onEditorPartDeleted.Fire(held);  // UIPartActionInventorySlot.OnEditorPartDeleted (:499)
    cursor_->ResetInventoryCacheValues();
    origin_.reset();
    swaps_.clear();
    return true;
}

// ---- ground parts ----------------------------------------------------------------------------------------------------------------

ModuleInventoryPart* InventoryHost::ActiveKerbalModule() const {
    Vessel* active = FlightGlobals::ActiveVessel;
    if (active == nullptr || !active->isEVA() || active->parts.empty()) return nullptr;
    return InventoryOf(*active->parts[0]);
}

// ModuleInventoryPart.DeployInventoryItem (ModuleInventoryPart.cs:475)
bool InventoryHost::Place(uint32_t partId, int slot) {
    Fail(KSPCORE_INVENTORY_OK);
    if (scene_.editor) return Fail(KSPCORE_INVENTORY_WRONG_SCENE);
    const std::optional<Entry> e = Find(partId, "");
    if (!e) return Fail(KSPCORE_INVENTORY_NO_CONTAINER);
    if (cursor_->CurrentCargoPart() != nullptr) return Fail(KSPCORE_INVENTORY_ALREADY_HOLDING);
    ModuleInventoryPart& m = *e->module;
    if (!m.AbleToPlaceParts() || !m.InventoryItemCanBeDeployed(slot) || m.partBeingRetrieved || (placing_ != nullptr && placing_ != &m))
        return Fail(KSPCORE_INVENTORY_NOT_PLACEABLE);
    Grid(*e);
    m.DeployInventoryItem(slot);
    if (m.selectedPart == nullptr) return Fail(KSPCORE_INVENTORY_NOT_PLACEABLE);  // SetPartPlacementMode refused
    placing_ = &m;
    placingPart_ = partId;
    confirm_ = cancel_ = false;
    return true;
}

bool InventoryHost::Placement(kspcore_inventory_placement& out) {
    text_.clear();
    if (placing_ == nullptr || placing_->selectedPart == nullptr) return false;
    Part& p = *placing_->selectedPart;
    out.ready = placing_->partFullyCreated ? 1u : 0u;
    out.ok = placing_->partFullyCreated && placing_->placementInsideCap && placing_->placementonTerrain ? 1u : 0u;
    out.on_terrain = placing_->placementonTerrain ? 1u : 0u;
    out.inside_cap = placing_->placementInsideCap ? 1u : 0u;
    out.part_name = Keep(p.partInfo != nullptr ? p.partInfo->name : p.gameObjectName);
    const Vector3d centre = FlightGlobals::currentMainBody != nullptr ? FlightGlobals::currentMainBody->position : Vector3d();
    const Vector3d at = Vector3d(p.partTransform.position) - centre;
    out.position[0] = at.x, out.position[1] = at.y, out.position[2] = at.z;
    out.rotation[0] = p.partTransform.rotation.x, out.rotation[1] = p.partTransform.rotation.y;
    out.rotation[2] = p.partTransform.rotation.z, out.rotation[3] = p.partTransform.rotation.w;
    return true;
}

bool InventoryHost::PlaceButton(bool confirm) {
    Fail(KSPCORE_INVENTORY_OK);
    if (placing_ == nullptr || placing_->selectedPart == nullptr) return Fail(KSPCORE_INVENTORY_NOT_PLACEABLE);
    (confirm ? confirm_ : cancel_) = true;
    return true;
}

// ModuleInventoryPart.OnUpdate's placement block (ModuleInventoryPart.cs:1300): the keys it polls
void InventoryHost::PlacementKeys() {
    if (placing_ == nullptr) return;
    Vessel* v = placing_->VesselOf();
    ModuleInventoryPart::PlacementInput in;
    in.escapeDown = cancel_ || GameSettings::PAUSE->GetKeyDown();
    in.jumpDown = confirm_ || GameSettings::EVA_Jump->GetKeyDown();
    in.rcsToggleDown = GameSettings::RCS_TOGGLE->GetKeyDown();
    in.up = GameSettings::TRANSLATE_UP->GetKey();
    in.down = GameSettings::TRANSLATE_DOWN->GetKey();
    in.left = GameSettings::TRANSLATE_LEFT->GetKey();
    in.right = GameSettings::TRANSLATE_RIGHT->GetKey();
    in.fwd = GameSettings::TRANSLATE_FWD->GetKey();
    in.back = GameSettings::TRANSLATE_BACK->GetKey();
    in.deltaTime = Time::deltaTime;
    in.jetpackDeployed = InventoryEnvironment::jetpackDeployed && InventoryEnvironment::jetpackDeployed();
    in.isActiveVessel = v != nullptr && v == FlightGlobals::ActiveVessel;
    confirm_ = cancel_ = false;
    placing_->placementInput = in;
    placing_->OnUpdate();
    if (placing_->selectedPart == nullptr && !placing_->placementCoolDown) placing_ = nullptr;
}

// Physics.Raycast(origin, direction, distance, 0x8000 | LayerUtil.DefaultEquivalent) (ModuleInventoryPart.cs:607); a kerbal is on
// none of these layers
bool InventoryHost::Raycast(const Vector3f& origin, const Vector3f& direction, float distance, PlacementRayHit& hit) const {
    physics::PhysicsBubble& bubble = *scene_.bubble;
    std::vector<physics::PhysicsWorld::RayHitShape> hits;
    bubble.World().RayCastAll(bubble.PhysicsFromWorld(Vector3d(origin)), Vector3d(direction), distance, physics::PhysicsWorld::kLayerAll, false, hits);
    for (const physics::PhysicsWorld::RayHitShape& h : hits) {
        if (!(h.distance > 0.0)) continue;
        Part* part = nullptr;
        for (const auto& b : bubble.Host().Bindings())
            if (b->ClusterOfBody(h.body) >= 0) part = b->PartAt(h.subShapeUserData);
        if (part != nullptr && part->isKerbalEVA()) continue;
        const int layer = part != nullptr ? 0 : bubble.Contacts().StaticInfo(h.userData).layer;
        if ((static_cast<uint32_t>(kPlacementMask) & (1u << layer)) == 0) continue;
        hit.distance = static_cast<float>(h.distance);
        hit.point = origin + direction.normalized() * hit.distance;
        hit.normal = h.normal.ToVector3f();
        hit.onTerrainLayer = layer == 15;
        hit.isROC = part == nullptr && bubble.Contacts().StaticInfo(h.userData).tag == "ROC";
        return true;
    }
    return false;
}

using physics::ColliderProxy;
using physics::PlacedShape;
using physics::ProxiesFromShapes;
using physics::ShapeDesc;
using physics::ShapeKind;
using physics::ShapesOverlap;

// a part's collider components where the part stands; `triggersOnly`: the trigger volumes, which the physics world does not hold
std::vector<PlacedShape> PlacedColliders(std::vector<mu::PartColliderShape> shapes, const PartTransform& t, bool triggersOnly) {
    if (triggersOnly) shapes.erase(std::remove_if(shapes.begin(), shapes.end(), [](const mu::PartColliderShape& s) { return !s.trigger; }), shapes.end());
    for (mu::PartColliderShape& s : shapes) s.trigger = false;
    std::vector<PlacedShape> out;
    for (const ColliderProxy& c : ProxiesFromShapes(shapes)) {
        PlacedShape p;
        switch (c.kind) {
            case ShapeKind::Sphere: p.shape = ShapeDesc::Sphere(c.radius); break;
            case ShapeKind::Capsule: p.shape = ShapeDesc::Capsule(c.halfHeight, c.radius); break;
            case ShapeKind::ConvexHull: p.shape = ShapeDesc::ConvexHull(c.hull); break;
            default: p.shape = ShapeDesc::Box(c.halfExtents); break;
        }
        p.position = Vector3d(t.position + t.rotation * c.center);
        p.rotation = QuaternionD(t.rotation * c.rotation);
        out.push_back(p);
    }
    return out;
}

// part.currentCollisions.Count of a placement's ghost, which ModuleInventoryPart (ModuleInventoryPart.cs:1367) wants to be zero. KSP's ghost
// has trigger colliders only (ModuleInventoryPart.cs:545-549) and no rigidbody (Part.cs:1721-1726), so Part.OnTriggerEnter (Part.cs:3871)
// fires against parts' bodies and not against static ground or buildings; here the same is asked of the physics world (every solid collider
// of a part but the carrying kerbal's) and of the other parts' trigger volumes. Unity's layer matrix is not applied.
int InventoryHost::Overlaps(Part& ghost) const {
    physics::PhysicsBubble& bubble = *scene_.bubble;
    const Vessel* own = placing_ != nullptr ? placing_->VesselOf() : nullptr;
    const std::vector<PlacedShape> shapes = PlacedColliders(scene_.partShapes(ghost), ghost.partTransform, false);
    std::set<std::pair<uint32_t, uint32_t>> met;
    std::vector<physics::PhysicsWorld::ShapeOverlap> found;
    for (PlacedShape s : shapes) {
        s.position = bubble.PhysicsFromWorld(s.position);
        bubble.World().OverlapShapeShapes(s, physics::PhysicsWorld::kLayerAll, found);
        for (const physics::PhysicsWorld::ShapeOverlap& o : found) {
            const Part* part = nullptr;
            for (const auto& b : bubble.Host().Bindings())
                if (b->ClusterOfBody(o.body) >= 0) part = b->PartAt(o.subShapeUserData);
            if (part != nullptr && part->vessel != own) met.emplace(o.body, o.subShapeUserData);
        }
    }
    int count = static_cast<int>(met.size());
    for (Vessel* v : FlightGlobals::VesselsLoaded) {
        if (v == nullptr || v == own) continue;
        for (Part* p : v->parts) {
            if (p == nullptr) continue;
            for (const PlacedShape& t : PlacedColliders(scene_.partShapes(*p), p->partTransform, true))
                if (std::any_of(shapes.begin(), shapes.end(), [&](const PlacedShape& s) { return ShapesOverlap(s, t); })) ++count;
        }
    }
    return count;
}

namespace {
// the support of a collider along -z and its box centre, the part at `rotation` around the origin
void Extent(const mu::PartColliderShape& s, const Quaternionf& rotation, float& minZ, float& maxZ, Vector3f& lo, Vector3f& hi) {
    auto add = [&](const Vector3f& local, float radius) {
        const Vector3f w = rotation * local;
        lo = Vector3f(std::min(lo.x, w.x - radius), std::min(lo.y, w.y - radius), std::min(lo.z, w.z - radius));
        hi = Vector3f(std::max(hi.x, w.x + radius), std::max(hi.y, w.y + radius), std::max(hi.z, w.z + radius));
    };
    switch (s.kind) {
        case mu::ColliderKind::Box:
            for (int k = 0; k < 8; ++k)
                add(s.center + s.nodeRotation * Vector3f((k & 1) ? s.halfExtents.x : -s.halfExtents.x, (k & 2) ? s.halfExtents.y : -s.halfExtents.y,
                                                         (k & 4) ? s.halfExtents.z : -s.halfExtents.z),
                    0.0f);
            break;
        case mu::ColliderKind::Mesh:
            for (const Vector3f& v : s.vertices) add(v, 0.0f);
            break;
        case mu::ColliderKind::Capsule: {
            const Vector3f axis = s.axis == 0 ? Vector3f::right() : s.axis == 2 ? Vector3f::forward() : Vector3f::up();
            add(s.center + s.nodeRotation * (axis * s.halfCylinder), s.radius);
            add(s.center + s.nodeRotation * (axis * -s.halfCylinder), s.radius);
            break;
        }
        default: add(s.center, s.radius); break;
    }
    minZ = lo.z, maxZ = hi.z;
}
}  // namespace

// Part.GetBoundsPoints (Part.cs:8883) over the part's colliders: the part turned so that `normal` is +z, how far they reach below its origin
float InventoryHost::BoundsPoints(Part& p, const Vector3f& normal, float& centerPointOffset) const {
    const Quaternionf turned = UnityNative::FromToRotation(normal, Vector3f::forward()) * p.partTransform.rotation;
    float num = std::numeric_limits<float>::infinity();
    Vector3f centre;
    bool first = true;
    for (const mu::PartColliderShape& s : scene_.partShapes(p)) {
        if (s.trigger || s.layer == 21 || s.layer == 16 || s.layer == 20) continue;
        float minZ = 0.0f, maxZ = 0.0f;
        Vector3f lo(3.4e38f, 3.4e38f, 3.4e38f), hi(-3.4e38f, -3.4e38f, -3.4e38f);
        Extent(s, turned, minZ, maxZ, lo, hi);
        num = std::min(num, minZ);
        const Vector3f c = (lo + hi) * 0.5f;
        centre = first ? c : Vector3f::Lerp(centre, c, 0.5f);
        first = false;
    }
    centerPointOffset = 0.0f;
    if (first) return 0.0f;  // no collider: the origin is the lowest point
    centerPointOffset = std::fabs(centre.z);
    return f32store(-static_cast<double>(num));
}

// Part.GetPartRendererBound (Part.cs:9004) from the colliders: the core has no renderers
Bounds InventoryHost::PartBound(Part& p) const {
    Vector3f lo(3.4e38f, 3.4e38f, 3.4e38f), hi(-3.4e38f, -3.4e38f, -3.4e38f);
    bool any = false;
    for (const mu::PartColliderShape& s : scene_.partShapes(p)) {
        if (s.trigger) continue;
        float minZ = 0.0f, maxZ = 0.0f;
        Extent(s, p.partTransform.rotation, minZ, maxZ, lo, hi);
        any = true;
    }
    return any ? Bounds(p.partTransform.position + (lo + hi) * 0.5f, hi - lo) : Bounds(p.partTransform.position, Vector3f());
}

namespace {
// HighLogic.CurrentGame.Parameters.CustomParams<AdvancedParams>().KerbalExperienceEnabled(CurrentGame.Mode) && RepairSkill.value < 1
bool LacksEngineer() {
    Game* game = HighLogic::CurrentGame();
    Vessel* active = FlightGlobals::ActiveVessel;
    return game != nullptr && game->Parameters != nullptr && active != nullptr &&
           game->Parameters->CustomParams<GameParameters::AdvancedParams>().KerbalExperienceEnabled(game->Mode) &&
           active->GetVesselValues().RepairSkill.value() < 1;
}
}  // namespace

// The checks of EventRepairExternal before the repair (ModuleDeployablePart.cs:407-442, ModuleWheelDamage.cs:452-481)
bool InventoryHost::TakeRepairKits(int repairKitsNecessary, bool wheel) {
    if (LacksEngineer()) {
        InventoryEnvironment::postScreenMessage(Localizer::Format("#autoLOC_246904", std::vector<std::string>{"1"}), 5.0f);
        return false;
    }
    ModuleInventoryPart* inventory = ActiveKerbalModule();
    if (inventory == nullptr) return false;
    if (FlightGlobals::ActiveVessel->GetVesselValues().RepairSkill.value() <= 0) {  // ModuleDeployablePart.cs:438 / ModuleWheelDamage.cs:478
        InventoryEnvironment::postScreenMessage(
            Localizer::Format("#autoLOC_6006098", std::vector<std::string>{KerbalRoster::GetLocalizedExperienceTraitName("Engineer")}), 5.0f);
        return false;
    }
    if (inventory->TotalAmountOfPartStored("evaRepairKit") >= repairKitsNecessary) {
        inventory->RemoveNPartsFromInventory("evaRepairKit", repairKitsNecessary, true);
        return true;
    }
    const std::string count = std::to_string(repairKitsNecessary);
    // ModuleWheelDamage.cs:473 passes the number twice; ModuleDeployablePart.cs:431 the kit's title
    const AvailablePart* kit = InfoOf("evaRepairKit");
    if (wheel || kit != nullptr)
        InventoryEnvironment::postScreenMessage(
            Localizer::Format("#autoLOC_6006097", std::vector<std::string>{count, wheel ? count : kit->title}), 5.0f);
    return false;
}

// The engineer check of Repack (ModuleParachute.cs:252-256)
bool InventoryHost::RepackAllowed() {
    if (!LacksEngineer()) return true;
    InventoryEnvironment::postScreenMessage(Localizer::Format("#autoLOC_214609", std::vector<std::string>{"1"}), 5.0f);
    return false;
}

// HighLogic.CurrentGame.AddVessel(protoVesselNode) (Game.cs:695)
void InventoryHost::AddVessel(const ConfigNode& node) {
    Game* game = HighLogic::CurrentGame();
    auto proto = std::make_shared<ProtoVessel>(node, game);
    std::unique_ptr<Vessel> vessel = proto->Load(game != nullptr ? game->flightState.get() : nullptr);
    Vessel* raw = vessel.get();
    scene_.adoptVessel(std::move(vessel), std::move(proto));
    GE::onNewVesselCreated.Fire(raw);
}

// the "Retrieve" button of the ground parts (ModuleGroundPart.cs:48): the active kerbal's inventory behind it
void InventoryHost::GroundParts() {
    ModuleInventoryPart* kerbal = ActiveKerbalModule();
    if (kerbal == nullptr) {
        SerenityEnvironment::activeKerbalInventory.reset();
    } else {
        if (!SerenityEnvironment::activeKerbalInventory) SerenityEnvironment::activeKerbalInventory = std::make_shared<SerenityEnvironment::KerbalInventory>();
        SerenityEnvironment::KerbalInventory& k = *SerenityEnvironment::activeKerbalInventory;
        k.hasCapacity = [kerbal](Part& p) { return kerbal->HasCapacity(p); };
        k.firstEmptySlot = [kerbal] { return kerbal->FirstEmptySlot(); };
        k.storeCargoPartAtSlot = [kerbal](Part& p, int slot) { return kerbal->StoreCargoPartAtSlot(&p, slot); };
        if (k.partBeingRetrieved) kerbal->partBeingRetrieved = true;
    }
    bool any = false;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr || !v->loaded) continue;
        for (Part* p : v->parts) {
            auto* g = p != nullptr ? dynamic_cast<ModuleGroundPart*>(p->FindModuleOfClass("ModuleGroundPart")) : nullptr;
            if (g == nullptr) continue;
            any = true;
            g->kerbalInventoryModule = SerenityEnvironment::activeKerbalInventory.get();
            g->UpdateGroundModuleUI();
        }
    }
    // partBeingRetrieved ends with the retrieved part
    if (!any && kerbal != nullptr) {
        kerbal->partBeingRetrieved = false;
        if (SerenityEnvironment::activeKerbalInventory) SerenityEnvironment::activeKerbalInventory->partBeingRetrieved = false;
    }
    for (; serenityMessages_ < SerenityEnvironment::screenMessages.size(); ++serenityMessages_)
        if (scene_.screenMessage) scene_.screenMessage(SerenityEnvironment::screenMessages[serenityMessages_], 5.0f);
}

void InventoryHost::Update(float deltaTime) {
    if (cursor_) cursor_->destroyedHeldParts.clear();  // the end of the last frame: the parts destroyed during it go
    scheduler_.AdvanceFrame(deltaTime);
    scheduler_.RunDelayedDynamicFrameRate();  // CreatePartObject, UpdateEngineerReport
    if (scene_.editor) return;
    PlacementKeys();
    GroundParts();
    if (mouse_) mouse_->Update();
}

// ---- the construction panel ------------------------------------------------------------------------------------------------------

bool InventoryHost::ConstructionOpen(bool open) {
    Fail(KSPCORE_INVENTORY_OK);
    if (scene_.editor) return Fail(KSPCORE_INVENTORY_WRONG_SCENE);
    if (!open) {
        construction_->ClosePanel();
        return true;
    }
    if (placing_ != nullptr && placing_->selectedPart != nullptr) return Fail(KSPCORE_INVENTORY_NOT_PLACEABLE);
    if (cursor_->CurrentCargoPart() != nullptr) return Fail(KSPCORE_INVENTORY_ALREADY_HOLDING);
    construction_->OpenConstructionPanel();
    if (!construction_->IsOpen() || construction_->panelMode != EVAConstructionModeController::PanelMode::Construction)
        return Fail(KSPCORE_INVENTORY_WRONG_SCENE);
    return true;
}

// EVAConstructionModeController.UpdateInfoLabels (EVAConstructionModeController.cs:548)
bool InventoryHost::ConstructionState(kspcore_construction_state& out) {
    if (scene_.editor) return Fail(KSPCORE_INVENTORY_WRONG_SCENE);
    constructionEditor_->UpdateAssistingKerbals();
    out.open = construction_->IsOpen() && construction_->panelMode == EVAConstructionModeController::PanelMode::Construction ? 1u : 0u;
    out.mode = static_cast<int32_t>(constructionEditor_->evaConstructionMode);
    out.assisting_kerbals = constructionEditor_->AssistingKerbals();
    out.weight_limit = constructionEditor_->CombinedConstructionWeightLimit();
    out.gravity = FlightGlobals::ActiveVessel != nullptr ? EVAConstructionUtil::GetConstructionGee(FlightGlobals::ActiveVessel) : 0.0;
    out.mass_limit = out.weight_limit / std::max(out.gravity, 1E-06);
    return true;
}

}  // namespace ksp::host
