// WP-26: CompoundPart.cs (scope and exclusions: include/ksp/parts/compound_part.hpp).
#include "ksp/parts/compound_part.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/core/log.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/math/mathfx.hpp"
#include "ksp/modules/part_structural_modules.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {

namespace {
using GE = GameEvents;
bool SceneEditor() { return SaveEnvironment::Current().loadedScene == GameScenes::EDITOR; }
bool SceneFlight() { return SaveEnvironment::Current().loadedScene == GameScenes::FLIGHT; }
// Unity's `part != null`: false for a destroyed object, whose memory is gone here
bool Exists(const Part* p) { return std::find(Part::allParts.begin(), Part::allParts.end(), p) != Part::allParts.end(); }
std::vector<CompoundPartModule*> CmpModules(Part& p) {  // GetComponents<CompoundPartModule>()
    std::vector<CompoundPartModule*> r;
    for (size_t i = 0; i < p.Modules().Count(); i++)
        if (auto* m = dynamic_cast<CompoundPartModule*>(p.Modules().GetModule(i))) r.push_back(m);
    return r;
}
}  // namespace

CompoundPart::CompoundPart() { className = "CompoundPart"; }

CompoundPart::~CompoundPart() {
    if (subscribed_) GE::onEditorPartEvent.Remove(this, &CompoundPart::OnEditorEvent);
    // Part.OnDestroy (Part.cs:2025) runs onPartDestroy (CompoundPart.cs:283): a part destroyed with its link still set (a fuel line on a dropped
    // booster) leaves its target's fuelLookupTargets. The target itself may already be gone (Unity: target == null)
    if (target != nullptr && Exists(target)) DumpTarget();
}

// CompoundPart.cs:128
void CompoundPart::onPartAwake() {
    hasSaveData_ = false;
    // cmpModules = GetComponents<CompoundPartModule>(): found on demand (CmpModules); the modules read `target` through compoundTarget
    for (CompoundPartModule* m : CmpModules(*this))
        m->compoundTarget = [](const Part& p) { return dynamic_cast<const CompoundPart&>(p).target; };
    if (!subscribed_) {
        GE::onEditorPartEvent.Add(this, &CompoundPart::OnEditorEvent);
        subscribed_ = true;
        OnEditorDestroy += Delegate<void()>::Bind(this, &CompoundPart::OnOwnEditorDestroy);  // Part.OnDestroy runs onPartDestroy
    }
    set_isCompund(true);
}

// CompoundPart.cs:114
void CompoundPart::onCopy(Part* original, bool asSymCPart) {
    hasSaveData_ = false;
    Part* selected = hooks.editorSelectedPart ? hooks.editorSelectedPart() : nullptr;
    if (std::find(symmetryCounterparts.begin(), symmetryCounterparts.end(), selected) != symmetryCounterparts.end()) {
        compoundFields.direction = Vector3f::zero();
    } else if (asSymCPart && hooks.editorSymmetryIsMirror && hooks.editorSymmetryIsMirror()) {
        original_ = static_cast<CompoundPart*>(original);
        needsDirectionFlip = true;
    }
}

// CompoundPart.cs:145
void CompoundPart::OnSave(ConfigNode& node) {
    node.AddValue("tgt", tgtId_);
    node.AddValue("tpersID", targetPersistentId_);
    node.AddValue("pos", ConfigNode::WriteVector(compoundFields.targetPosition));
    node.AddValue("rot", ConfigNode::WriteQuaternion(compoundFields.targetRotation));
    node.AddValue("dir", ConfigNode::WriteVector(compoundFields.direction));
    if (compoundFields.targetMeshColName && !compoundFields.targetMeshColName->empty()) node.AddValue("col", *compoundFields.targetMeshColName);
}

// CompoundPart.cs:158 (TryGetValue leaves the field unchanged when the key is absent or does not parse)
void CompoundPart::OnLoad(ConfigNode& node) {
    hasSaveData_ = node.HasData();
    node.TryGetValue("tgt", tgtId_);
    node.TryGetValue("tpersID", targetPersistentId_);
    node.TryGetValue("pos", compoundFields.targetPosition);
    node.TryGetValue("dir", compoundFields.direction);
    node.TryGetValue("rot", compoundFields.targetRotation);
    std::string col;
    if (node.TryGetValue("col", col)) compoundFields.targetMeshColName = col;
}

// CompoundPart.cs:234 (the flight branch, LockEVAEditor, is the EVA construction package's)
void CompoundPart::onPartAttach(Part*) {
    if (SceneEditor()) {
        Part* selected = hooks.editorSelectedPart ? hooks.editorSelectedPart() : nullptr;
        if (selected == this) {
            lockEditor();
            set_attachState(AttachState::Attaching);
        } else {
            set_attachState(AttachState::Detached);
            if (compoundFields.direction != Vector3f::zero()) {
                if (needsDirectionFlip && original_ != nullptr) {
                    Vector3f vector = original_->partTransform.TransformDirection(original_->compoundFields.direction);
                    vector = Vector3f(-vector.x, vector.y, vector.z);
                    compoundFields.direction = partTransform.InverseTransformDirection(vector);
                    needsDirectionFlip = false;
                }
                if (hooks.scheduleRaycast) hooks.scheduleRaycast(*this);
            }
        }
    }
}

// CompoundPart.cs:265
void CompoundPart::onPartDetach() {
    Part* selected = hooks.editorSelectedPart ? hooks.editorSelectedPart() : nullptr;
    if ((SceneEditor() && selected == this) || (target != nullptr && target->localRoot() != localRoot())) {
        DumpTarget();
        set_attachState(AttachState::Detached);
        if (selected == this) compoundFields.direction = Vector3f::zero();
    }
    if (SceneFlight()) DumpTarget();
}

// CompoundPart.cs:283
void CompoundPart::OnPartDestroy() {
    DumpTarget();
    unlockEditor();
    if (subscribed_) {
        GE::onEditorPartEvent.Remove(this, &CompoundPart::OnEditorEvent);
        subscribed_ = false;
    }
}

// CompoundPart.cs:169
void CompoundPart::OnStartComplete() {
    if (fields.customPartData && !fields.customPartData->empty()) {
        ConfigNode upgraded = ParseCustomPartData(*fields.customPartData);
        OnLoad(upgraded);
        fields.customPartData = std::string("");
    }
    set_attachState(AttachState::Detached);
    target = nullptr;
    Part* part = nullptr;
    if (hasSaveData_) {
        if (SceneFlight() && vessel != nullptr) {
            for (size_t i = 0; i < vessel->parts.size(); i++) {
                Part* q = vessel->parts[i];
                if (q->fields.craftID != tgtId_ || q->fields.missionID != fields.missionID) {
                    if (targetPersistentId_ != 0 && q->fields.persistentId == targetPersistentId_) {
                        part = q;
                        break;
                    }
                    continue;
                }
                part = q;
                break;
            }
        }
        if (SceneEditor() && hooks.editorShipParts) {
            for (Part* q : hooks.editorShipParts())
                if (q->fields.craftID == tgtId_) {
                    part = q;
                    break;
                }
        }
        if (part != nullptr) {
            target = part;
            SetTarget(part, compoundFields.targetMeshColName.value_or(""));
            GE::onEditorCompoundPartLinked.Fire(this);
        } else if (SceneEditor()) {
            if (compoundFields.direction != Vector3f::zero()) {
                log::Warning("[CompoundPart]: No target found with craftID " + std::to_string(fields.craftID) + ". Attempting to find it at direction [" +
                             ConfigNode::WriteVector(compoundFields.direction) + "].");
                if (hooks.scheduleRaycast) hooks.scheduleRaycast(*this);
            }
        }
    }
}

// CompoundPart.cs:80 / :86 / :91
void CompoundPart::DisconnectEvent() { DisconnectCompoundPart(); }
void CompoundPart::DisconnectAction(KSPActionParam&) { DisconnectCompoundPart(); }
void CompoundPart::DisconnectCompoundPart() {
    if (attachState() != AttachState::Detached) Effect(compoundFields.disconnectedEffectName.value_or(""), 1.0f);  // null name: NullReferenceException in C#, no effect here
    DumpTarget();
    set_attachState(AttachState::Detached);
    for (size_t count = symmetryCounterparts.size(); count-- > 0;) {
        Part* sc = symmetryCounterparts[count];
        if (sc->fields.persistentId != fields.persistentId && sc->isCompund()) {
            auto* compoundPart = dynamic_cast<CompoundPart*>(sc);
            if (compoundPart != nullptr && compoundPart->attachState() != AttachState::Detached) {
                compoundPart->DumpTarget();
                compoundPart->set_attachState(AttachState::Detached);
            }
        }
    }
}

// CompoundPart.cs:639
bool CompoundPart::SetTarget(Part* tgt, const std::string& tgtColName) {
    if (target != nullptr) DumpTarget();
    target = tgt;
    compoundFields.targetMeshColName = tgtColName;
    if (target != nullptr) {
        if (hooks.isFrozen && hooks.isFrozen(*target)) {
            target = nullptr;
            return false;
        }
        if (SceneEditor()) {
            target->OnEditorDetach += Delegate<void()>::Bind(this, &CompoundPart::OnTargetDetach);
            target->OnEditorDestroy += Delegate<void()>::Bind(this, &CompoundPart::OnTargetDestroy);
            target->OnEditorAttach += Delegate<void()>::Bind(this, &CompoundPart::OnTargetReattach);
            callbackTarget_ = target;
        }
        tgtId_ = target->fields.craftID;
        targetPersistentId_ = target->fields.persistentId;
        UpdateWorldValues();
        SetLink();
        set_attachState(AttachState::Attached);
        if (SceneFlight() && target->fields.persistentId != fields.persistentId) GE::OnFlightCompoundPartLinked.Fire(this);
        return true;
    }
    return false;
}

// CompoundPart.cs:677 (Quaternion.Inverse is native: a plain conjugate, mathfx.hpp)
void CompoundPart::UpdateWorldValues() {
    wTgtPos_ = target->partTransform.InverseTransformPoint(partTransform.TransformPoint(compoundFields.targetPosition));
    wTgtRot_ = QuaternionExtensions::Inverse(target->partTransform.rotation) * partTransform.rotation * compoundFields.targetRotation;
}

// CompoundPart.cs:683
void CompoundPart::DumpTarget() {
    if (target != nullptr) {
        UnhookTarget();
        if (SceneFlight()) GE::OnFlightCompoundPartDetached.Fire(this);
    }
    onEditorEndTweak();
    wTgtPos_ = Vector3f::zero();
    wTgtRot_ = Quaternionf::identity();
    UnsetLink();
    target = nullptr;
    tgtId_ = 0u;
    targetPersistentId_ = 0u;
    set_attachState(AttachState::Detached);
}

// CompoundPart.cs:708 / :717
void CompoundPart::SetLink() {
    auto mods = CmpModules(*this);
    for (size_t n = mods.size(); n-- > 0;) mods[n]->OnTargetSet(target);
}
void CompoundPart::UnsetLink() {
    auto mods = CmpModules(*this);
    for (size_t n = mods.size(); n-- > 0;) mods[n]->OnTargetLost();
}

void CompoundPart::UnhookTarget() {
    if (callbackTarget_ == nullptr) return;
    callbackTarget_->OnEditorDetach = callbackTarget_->OnEditorDetach - Delegate<void()>::Bind(this, &CompoundPart::OnTargetDetach);
    callbackTarget_->OnEditorDestroy = callbackTarget_->OnEditorDestroy - Delegate<void()>::Bind(this, &CompoundPart::OnTargetDestroy);
    callbackTarget_->OnEditorAttach = callbackTarget_->OnEditorAttach - Delegate<void()>::Bind(this, &CompoundPart::OnTargetReattach);
    callbackTarget_ = nullptr;
}

// CompoundPart.cs:375 / :384
void CompoundPart::OnTargetDetach() {
    UnsetLink();
    set_attachState(AttachState::Detached);
}
void CompoundPart::OnTargetDestroy() {
    UnsetLink();
    set_attachState(AttachState::Detached);
}

// CompoundPart.cs:800 (`(uint)(evt - 10) <= 3u`: ConstructionEventType 10..13)
void CompoundPart::OnEditorEvent(ConstructionEventType evt, Part*) {
    const unsigned e = static_cast<unsigned>(static_cast<int>(evt)) - 10u;
    if (e <= 3u) UpdateTargetCoords();
}

// CompoundPart.cs:808
void CompoundPart::UpdateTargetCoords() {
    if (target == nullptr) return;
    compoundFields.targetPosition = partTransform.InverseTransformPoint(target->partTransform.TransformPoint(wTgtPos_));
    compoundFields.targetRotation = QuaternionExtensions::Inverse(partTransform.rotation) * target->partTransform.rotation * wTgtRot_;
    compoundFields.direction = compoundFields.targetPosition.normalized();
    if (attachState() == AttachState::Attached) {
        auto mods = CmpModules(*this);
        for (size_t n = mods.size(); n-- > 0;) mods[n]->OnTargetUpdate();
    }
}

// CompoundPart.cs:827
ConfigNode CompoundPart::ParseCustomPartData(const std::string& customPartData) {
    ConfigNode configNode;
    if (!customPartData.empty()) {
        log::Warning("[CompoundPart]: Deprecated 'customPartData' field found. Upgrading to new format...");
        for (const std::string& text : dotnet::Split(customPartData, ";", false)) {
            if (text.find(':') == std::string::npos) continue;
            const std::vector<std::string> kv = dotnet::Split(text, ":", false);
            const std::string text2 = dotnet::Trim(kv[0]);
            const std::string text3 = dotnet::Trim(kv[1]);
            if (text2 == "rot") configNode.AddValue("rot", text3);
            else if (text2 == "pos") configNode.AddValue("pos", text3);
            else if (text2 == "dir") configNode.AddValue("dir", text3);
            else if (text2 == "tgt") {
                if (text3.find('_') != std::string::npos) {
                    const int index = dotnet::ParseInt32(dotnet::Trim(dotnet::Split(text3, "_", false)[1]));
                    uint32_t value = 0u;
                    if (SceneEditor()) {
                        if (hooks.editorSortedShipList) value = hooks.editorSortedShipList().at(static_cast<size_t>(index))->fields.craftID;
                    } else if (SceneFlight()) {
                        value = vessel->parts.at(static_cast<size_t>(index))->fields.craftID;
                    }
                    configNode.AddValue("tgt", value);
                }
            }
        }
    }
    return configNode;
}

// CompoundPart.cs:128 (the loop keeps the last module implementing ICMTweakTarget)
ICMTweakTarget* CompoundPart::tweakTargetModule() const {
    ICMTweakTarget* found = nullptr;
    auto& modules = const_cast<CompoundPart*>(this)->Modules();
    for (size_t i = 0; i < modules.Count(); i++)
        if (auto* t = dynamic_cast<ICMTweakTarget*>(modules.GetModule(i))) found = t;
    return found;
}

// CompoundPart.cs:60
bool CompoundPart::isTweakingTarget() const {
    ICMTweakTarget* t = tweakTargetModule();
    return t != nullptr && t->TweakingTarget();
}
void CompoundPart::set_isTweakingTarget(bool value) {
    if (ICMTweakTarget* t = tweakTargetModule()) t->set_TweakingTarget(value);
}

// CompoundPart.cs:290
void CompoundPart::onEditorStartTweak() {
    ICMTweakTarget* t = tweakTargetModule();
    if (t == nullptr) return;
    if (!tweakStarted_) {
        t->SelectTweakTarget(hooks.mousePosition ? hooks.mousePosition() : Vector3f::zero());
        tweakStarted_ = true;
    }
    if (tweakEnded_) {
        tweakEnded_ = false;
        ToggleSymmetryCounterpartsTweak(isTweakingTarget());
    }
}

// CompoundPart.cs:311
void CompoundPart::onEditorEndTweak() {
    set_isTweakingTarget(false);
    ToggleSymmetryCounterpartsTweak(false);
    tweakEnded_ = true;
    tweakStarted_ = false;
}

// CompoundPart.cs:319
void CompoundPart::ToggleSymmetryCounterpartsTweak(bool toggleValue) {
    for (Part* sc : symmetryCounterparts) {
        // `symmetryCounterparts[i] != null`: a counterpart on another stage that was unloaded is destroyed
        auto* compoundPart = Exists(sc) ? dynamic_cast<CompoundPart*>(sc) : nullptr;
        if (compoundPart != nullptr) compoundPart->set_isTweakingTarget(toggleValue);
    }
}

// CompoundPart.cs:334
PartTransform& CompoundPart::GetReferenceTransform() {
    if (ICMTweakTarget* t = tweakTargetModule()) return t->GetReferenceTransform();
    return partTransform;
}

// CompoundPart.cs:352
void CompoundPart::SetSymmetryValues(const Vector3f& newPosition, const Quaternionf& newRotation) {
    ICMTweakTarget* t = tweakTargetModule();
    if (t == nullptr || !t->SetSymmetryValues(newPosition, newRotation)) {
        partTransform.position = newPosition;
        partTransform.rotation = newRotation;
    }
}

// CompoundPart.cs:393 onTargetReattach (the editor's OnEditorAttach of the target)
void CompoundPart::OnTargetReattach() {
    auto schedule = [](CompoundPart& p) {
        if (hooks.scheduleRaycast) hooks.scheduleRaycast(p);
    };
    schedule(*this);
    const bool mirror = hooks.editorSymmetryIsMirror && hooks.editorSymmetryIsMirror();
    if (!mirror) {
        for (Part* sc : symmetryCounterparts) {
            auto* compoundPart = dynamic_cast<CompoundPart*>(sc);
            if (compoundPart == nullptr) throw NullReferenceException();  // (CompoundPart) cast
            compoundPart->compoundFields.direction = compoundFields.direction;
            schedule(*compoundPart);
        }
    } else {
        Vector3f vector = partTransform.TransformDirection(compoundFields.direction);
        vector = Vector3f(-vector.x, vector.y, vector.z);
        for (Part* sc : symmetryCounterparts) {
            auto* compoundPart2 = dynamic_cast<CompoundPart*>(sc);
            if (compoundPart2 == nullptr) throw NullReferenceException();
            compoundPart2->compoundFields.direction = compoundPart2->partTransform.InverseTransformDirection(vector);
            schedule(*compoundPart2);
        }
    }
}

// CompoundPart.cs:422
void CompoundPart::onEditorUpdate() {
    if (attachState() == AttachState::Attaching) onAttachUpdate();
}

// CompoundPart.cs:501
void CompoundPart::onAttachUpdate() {
    if (compoundFields.direction != Vector3f::zero()) {
        compoundFields.targetPosition = partTransform.InverseTransformPoint(hit_.point);
        compoundFields.targetRotation = UnityNative::FromToRotation(Vector3f::right(), partTransform.InverseTransformDirection(hit_.normal));
        PreviewAttachment(compoundFields.direction, compoundFields.targetPosition, compoundFields.targetRotation);
        if (hooks.mouseButtonUp0 && hooks.mouseButtonUp0() &&
            Vector3f::Distance(partTransform.position, hit_.point) <= compoundFields.maxLength) {
            EndPreview();
            raycastTarget(compoundFields.direction);
            if (SceneEditor()) {
                if (static_cast<SymmetryMethod>(fields.symMethod) == SymmetryMethod::Radial) {
                    for (Part* sc : symmetryCounterparts) {
                        auto* c = dynamic_cast<CompoundPart*>(sc);
                        if (c == nullptr) throw NullReferenceException();
                        c->raycastTarget(compoundFields.direction);
                    }
                } else if (static_cast<SymmetryMethod>(fields.symMethod) == SymmetryMethod::Mirror) {
                    Vector3f vector = partTransform.TransformDirection(compoundFields.direction);
                    vector = Vector3f(-vector.x, vector.y, vector.z);
                    for (Part* sc : symmetryCounterparts) {
                        auto* obj = dynamic_cast<CompoundPart*>(sc);
                        if (obj == nullptr) throw NullReferenceException();
                        obj->raycastTarget(obj->partTransform.InverseTransformDirection(vector));
                    }
                }
            }
            if (target != nullptr) {
                if (SceneEditor()) {
                    if (hooks.onTargetLinked) hooks.onTargetLinked(*this);
                    if (hooks.delayedCallback) hooks.delayedCallback([this] { unlockEditor(); });
                }
                GE::onEditorCompoundPartLinked.Fire(this);
                return;
            }
        }
    }
    if (hooks.deleteKeyDown && hooks.deleteKeyDown()) {
        DumpTarget();
        for (Part* sc : symmetryCounterparts) {
            auto* c = dynamic_cast<CompoundPart*>(sc);
            if (c == nullptr) throw NullReferenceException();
            c->DumpTarget();
        }
        if (SceneEditor()) unlockEditor();
    }
    compoundFields.direction = findTargetDirection();
}

// CompoundPart.cs:572 (`hit` keeps the last element looked at, also a skipped one)
Vector3f CompoundPart::findTargetDirection() {
    std::vector<CompoundRayHit> hits = hooks.mouseRaycastAll ? hooks.mouseRaycastAll() : std::vector<CompoundRayHit>();
    std::stable_sort(hits.begin(), hits.end(), [](const CompoundRayHit& a, const CompoundRayHit& b) { return a.distance < b.distance; });
    for (const CompoundRayHit& h : hits) {
        hit_ = h;
        if (h.part != nullptr && h.part->fields.persistentId != fields.persistentId)
            return partTransform.InverseTransformPoint(hit_.point).normalized();
    }
    return Vector3f::zero();
}

// CompoundPart.cs:591 / :601
void CompoundPart::lockEditor() {
    InputLockManager::SetControlLock(ControlTypes::EDITOR_SOFT_LOCK | ControlTypes::EDITOR_EDIT_STAGES, "CompoundPart_Placement");
}
void CompoundPart::unlockEditor() { InputLockManager::RemoveControlLock("CompoundPart_Placement"); }

// CompoundPart.cs:616 (Physics.Raycast clears `hit` when it misses; Debug.DrawRay is not ported)
bool CompoundPart::raycastTarget(const Vector3f& dir) {
    compoundFields.direction = dir;
    bool result = false;
    std::optional<CompoundRayHit> h;
    if (hooks.raycast) h = hooks.raycast(*this, partTransform.position, partTransform.TransformDirection(dir), compoundFields.maxLength);
    hit_ = h.value_or(CompoundRayHit{});
    if (h && h->part != nullptr && !(hooks.isFrozen && hooks.isFrozen(*h->part))) {
        compoundFields.targetPosition = partTransform.InverseTransformPoint(hit_.point);
        compoundFields.targetRotation = UnityNative::FromToRotation(Vector3f::right(), partTransform.InverseTransformDirection(hit_.normal));
        result = true;
        SetTarget(h->part, h->colliderName);
    }
    return result;
}

// CompoundPart.cs:726
void CompoundPart::PreviewAttachment(const Vector3f& rDir, const Vector3f& rPos, const Quaternionf& rRot) {
    auto mine = CmpModules(*this);
    for (size_t n = mine.size(); n-- > 0;) mine[n]->OnPreviewAttachment(rDir, rPos, rRot);
    if (static_cast<SymmetryMethod>(fields.symMethod) == SymmetryMethod::Radial) {
        for (Part* sc : symmetryCounterparts) {
            auto mods = CmpModules(*sc);
            for (size_t n = mods.size(); n-- > 0;) mods[n]->OnPreviewAttachment(rDir, rPos, rRot);
        }
    }
    if (static_cast<SymmetryMethod>(fields.symMethod) != SymmetryMethod::Mirror) return;
    Vector3f vector = partTransform.TransformDirection(compoundFields.direction);
    vector = Vector3f(-vector.x, vector.y, vector.z);
    for (Part* sc : symmetryCounterparts) {
        auto* compoundPart2 = dynamic_cast<CompoundPart*>(sc);
        if (compoundPart2 == nullptr) throw NullReferenceException();
        const Vector3f vector2 = compoundPart2->partTransform.InverseTransformDirection(vector);
        const Vector3f rPos2 = vector2 * rPos.magnitude();
        const Quaternionf anchorRot = compoundPart2->getAnchorRot(vector2, compoundPart2->compoundFields.targetRotation);
        auto mods = CmpModules(*compoundPart2);
        for (size_t n = mods.size(); n-- > 0;) mods[n]->OnPreviewAttachment(vector2, rPos2, anchorRot);
    }
}

// CompoundPart.cs:765
void CompoundPart::EndPreview() {
    auto mine = CmpModules(*this);
    for (size_t n = mine.size(); n-- > 0;) mine[n]->OnPreviewEnd();
    for (Part* sc : symmetryCounterparts) {
        auto mods = CmpModules(*sc);
        for (size_t n = mods.size(); n-- > 0;) mods[n]->OnPreviewEnd();
    }
}

// CompoundPart.cs:783
Quaternionf CompoundPart::getAnchorRot(const Vector3f& rDir, const Quaternionf& defaultRot) {
    Quaternionf result = defaultRot;
    std::optional<CompoundRayHit> h;
    if (hooks.raycast) h = hooks.raycast(*this, partTransform.position, partTransform.TransformDirection(rDir), compoundFields.maxLength);
    hit_ = h.value_or(CompoundRayHit{});
    if (h && h->part != nullptr && !(hooks.isFrozen && hooks.isFrozen(*h->part)))
        result = UnityNative::FromToRotation(Vector3f::right(), partTransform.InverseTransformDirection(hit_.normal));
    return result;
}

}  // namespace ksp
