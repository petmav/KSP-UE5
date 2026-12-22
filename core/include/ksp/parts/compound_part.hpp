// WP-26: CompoundPart.cs -- the Part subclass of struts and fuel lines (`module = CompoundPart`): the target data (tgt / tpersID / pos /
// rot / dir / col persistence), attach state, target link bookkeeping (SetTarget / DumpTarget / UpdateWorldValues / UpdateTargetCoords),
// the CompoundPartModule notifications and the legacy `customPartData` upgrade (ParseCustomPartData).
//
// CompoundPart's own public fields live in `compoundFields` (WP-05: direction, targetPosition, targetRotation, targetMeshColName,
// maxLength, attachState, disconnectedEffectName, disconnectAction); `target` (a Part) is a member here.
// WP-40c added the editor side: the mouse-driven target flow (onAttachUpdate, findTargetDirection, raycastTarget, getAnchorRot, the
// preview), the target's editor callbacks (onTargetDetach / Destroy / Reattach), the placement input lock and the tweak mode
// (onEditorStartTweak / EndTweak over ICMTweakTarget, GetReferenceTransform / GetReferenceParent / SetSymmetryValues). Unity's queries are
// the `hooks` below (EditorLogic::Awake wires them). Not ported: the EVA construction half (LockEVAEditor in flight, the EVA audio and
// delayed unlock of onAttachUpdate), OnConstructionModeUpdate / OnInventoryMode*, the effect `Effect(disconnectedEffectName)` wiring.
// `Part::Instantiate` and PartLoader create a CompoundPart for className "CompoundPart". The host calls OnStartComplete (Part.Start's
// tail: onStartComplete) and OnPartDestroy (Part.OnDestroy: onPartDestroy), which Part does not model.
#pragma once

#include <functional>
#include <string>

#include "ksp/parts/part.hpp"

namespace ksp {

enum class ConstructionEventType : int;  // ConstructionEventType.cs

// ICMTweakTarget.cs: a CompoundPartModule whose far end the editor gizmos can move (CModuleLinkedMesh)
class ICMTweakTarget {
public:
    virtual ~ICMTweakTarget() = default;
    virtual bool TweakingTarget() const = 0;                                                   // :5
    virtual void set_TweakingTarget(bool value) = 0;
    virtual void SelectTweakTarget(const Vector3f& mousePosition) = 0;                         // :7
    virtual PartTransform& GetReferenceTransform() = 0;                                        // :9
    virtual bool SetSymmetryValues(const Vector3f& newPosition, const Quaternionf& newRotation) = 0;   // :11
    // Transform.localPosition of GetReferenceTransform() when it is not the part's own transform
    virtual std::optional<Vector3f> ReferenceLocalPosition() const = 0;
};

// Physics.Raycast / RaycastAll hit as CompoundPart reads it (the part is FlightGlobals.GetPartUpwardsCached(hit.collider.gameObject))
struct CompoundRayHit {
    Part* part = nullptr;
    Vector3f point{};
    Vector3f normal{};
    float distance = 0.0f;
    std::string colliderName;
};

class CompoundPart : public Part {
public:
    enum class AttachState : int { Detached = 0, Attaching = 1, Attached = 2 };  // CompoundPart.cs:7

    CompoundPart();
    ~CompoundPart() override;

    // What CompoundPart reads from the editor / flight scene (EditorLogic.*, HighLogic.*): unset = no editor
    struct Hooks {
        std::function<Part*()> editorSelectedPart;                       // EditorLogic.SelectedPart
        std::function<bool()> editorSymmetryIsMirror;                    // EditorLogic.fetch.symmetryMethod == SymmetryMethod.Mirror
        std::function<std::vector<Part*>()> editorShipParts;             // EditorLogic.fetch.ship.parts
        std::function<std::vector<Part*>()> editorSortedShipList;        // EditorLogic.SortedShipList
        std::function<void(CompoundPart&)> scheduleRaycast;              // the delayed schedule_raycast coroutine
        // WP-40c: the scene queries and engine services of the target flow (unset: no hit, button up, nothing frozen)
        std::function<std::vector<CompoundRayHit>()> mouseRaycastAll;    // RaycastAll(Camera.main ray through the mouse, 1000, DefaultEquivalent)
        // Physics.Raycast(origin, direction, maxDistance, EditorLogic.LayerMask) with `self` on layer 2 (its own colliders are not hit)
        std::function<std::optional<CompoundRayHit>(CompoundPart& self, const Vector3f& origin, const Vector3f& direction, float maxDistance)> raycast;
        std::function<bool()> mouseButtonUp0;                            // Input.GetMouseButtonUp(0)
        std::function<bool()> deleteKeyDown;                             // Input.GetKeyDown(KeyCode.Delete)
        std::function<Vector3f()> mousePosition;                         // Input.mousePosition
        std::function<Vector3f(const Vector3f&)> worldToScreenPoint;     // the editor / flight camera
        std::function<bool(const Part&)> isFrozen;                       // Part.frozen
        std::function<void(CompoundPart&)> onTargetLinked;               // ResetBackup + PlayOneShot(attachClip) (:466)
        std::function<void(std::function<void()>)> delayedCallback;      // CallbackUtil.DelayedCallback(1, ...)
        std::function<bool(const Part&)> partTweakerSelected;            // Part.PartTweakerSelected
    };
    static inline Hooks hooks;

    Part* target = nullptr;                                              // :20
    uint32_t tgtId() const { return tgtId_; }                            // :32 private
    uint32_t targetPersistentId() const { return targetPersistentId_; }  // :34 private
    bool hasSaveData() const { return hasSaveData_; }                    // :30
    Vector3f wTgtPos() const { return wTgtPos_; }                        // :46
    Quaternionf wTgtRot() const { return wTgtRot_; }                     // :48
    AttachState attachState() const { return static_cast<AttachState>(compoundFields.attachState); }
    void set_attachState(AttachState s) { compoundFields.attachState = static_cast<int32_t>(s); }
    bool needsDirectionFlip = false;                                     // :36 private

    void onPartAwake() override;                                         // :128
    void onCopy(Part* original, bool asSymCPart) override;               // :114
    void OnSave(ConfigNode& node) override;                              // :145
    void OnLoad(ConfigNode& node) override;                              // :158
    void onPartAttach(Part* parent) override;                            // :234 (the data half)
    void onPartDetach() override;                                        // :265
    void OnStartComplete();                                              // :169 onStartComplete
    void OnPartDestroy();                                                // :283 onPartDestroy
    void DisconnectEvent();                                              // :80 [KSPEvent]
    void DisconnectAction(KSPActionParam& param);                        // :86 [KSPAction]
    void DisconnectCompoundPart();                                       // :91
    bool SetTarget(Part* tgt, const std::string& tgtColName);            // :639
    void UpdateWorldValues();                                            // :677
    void DumpTarget();                                                   // :683
    void UpdateTargetCoords();                                           // :808
    void OnEditorEvent(ConstructionEventType evt, Part* selPart);        // :800
    void OnTargetDetach();                                               // :375 (the target left the ship)
    void OnTargetDestroy();                                              // :384
    ConfigNode ParseCustomPartData(const std::string& customPartData);   // :827

    // ---- WP-40c: tweak mode and target flow -----------------------------------------------------------------------------
    ICMTweakTarget* tweakTargetModule() const;                           // :50 (the last module implementing it, onPartAwake :131)
    bool isTweakingTarget() const;                                       // :54
    void set_isTweakingTarget(bool value);
    void onEditorStartTweak();                                           // :290
    void onEditorEndTweak();                                             // :311
    PartTransform& GetReferenceTransform();                              // :336
    Part* GetReferenceParent() { return isTweakingTarget() ? target : parent; }   // :345
    void SetSymmetryValues(const Vector3f& newPosition, const Quaternionf& newRotation);   // :354
    void onEditorUpdate();                                               // :410
    bool raycastTarget(const Vector3f& dir);                             // :605
    void OnTargetReattach();                                             // :393
    bool tweakStarted() const { return tweakStarted_; }

private:
    bool hasSaveData_ = false;
    uint32_t tgtId_ = 0;
    uint32_t targetPersistentId_ = 0;
    CompoundPart* original_ = nullptr;
    Vector3f wTgtPos_{};
    Quaternionf wTgtRot_{0.0f, 0.0f, 0.0f, 0.0f};                        // no initialiser in C#: (0,0,0,0) until SetTarget / DumpTarget
    bool subscribed_ = false;
    bool tweakStarted_ = false;                                          // :44
    bool tweakEnded_ = true;                                             // :46
    CompoundRayHit hit_{};                                               // :24
    Part* callbackTarget_ = nullptr;                                     // the part whose OnEditor* delegates hold our handlers
    void SetLink();                                                      // :708
    void UnsetLink();                                                    // :717
    void ToggleSymmetryCounterpartsTweak(bool toggleValue);              // :318
    void onAttachUpdate();                                               // :442
    Vector3f findTargetDirection();                                      // :533
    void PreviewAttachment(const Vector3f& rDir, const Vector3f& rPos, const Quaternionf& rRot);   // :728
    void EndPreview();                                                   // :761
    Quaternionf getAnchorRot(const Vector3f& rDir, const Quaternionf& defaultRot);   // :778
    void lockEditor();                                                   // :556
    void unlockEditor();                                                 // :566
    void UnhookTarget();
    void OnOwnEditorDestroy() { OnPartDestroy(); }
};

}  // namespace ksp
