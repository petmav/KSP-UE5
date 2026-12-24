// wpfix9: CometVessel.cs (the VesselModule of a comet / asteroid vessel), the engine-agnostic start-up: OnAwake (vessel.Comet), OnStart (the
// removal of the module from a vessel that carries no comet part, the comet type, the home body SMA, the vessel ranges override). WP-38e: the
// VFX dimensions (Update / UpdateVFXDimensions) and the naming on discovery (OnKnowledgeChange).
//
// The [KSPField(isPersistant)] members (typeName, cometPartId, the VFX ratios ...) live in the module's FieldStore like every KSPField, so
// The [KSPField(isPersistant)] members (typeName, cometPartId, the VFX ratios ...) live in the module's FieldStore like every KSPField, so
// the save / load round trip is the generic field list (WP-14). The host calls OnStart, Update and OnKnowledgeChange (src/host/space_objects_host.cpp).
// Not ported (STATUS WP-38e): the other GameEvents handlers of OnAwake (OnVesselPersistentIdChanged, OnPartDecouple, OnPartPersistentIdChanged)
// and the VFX / collider setters.
#pragma once

#include <memory>

#include "ksp/modules/vessel_module.hpp"

namespace ksp {
class Vessel;
class CometOrbitType;

class CometVessel : public VesselModule {
public:
    explicit CometVessel(const ModuleClassInfo& cls) : VesselModule(cls) {}

    // the MonoBehaviour callbacks are explicit calls (public here, protected in VesselModule)
    void OnAwake() override;  // CometVessel.cs:112
    void OnStart() override;  // CometVessel.cs:126
    void Update();                        // :307 (the host calls it once a frame)
    void UpdateVFXDimensions();           // :325: the coma's and tails' size, state the shell draws from
    void OnKnowledgeChange(Vessel& v);    // :294 (GameEvents.onKnowledgeChanged, subscribed by the host)
    float vfxRatio() const { return vfxRatio_; }
    bool vfxRatioSet() const { return vfxRatioSet_; }

    Vessel* VesselPtr() const { return static_cast<Vessel*>(vessel); }
    bool destroyed() const { return destroyed_; }                    // UnityEngine.Object.Destroy(this)
    bool isCometTypeReady() const { return isCometTypeReady_; }      // :65
    double homeBodySMA() const { return homeBodySMA_; }              // :63
    double lastUpdateUT() const { return lastUpdateUT_; }            // :72
    const std::shared_ptr<CometOrbitType>& CometType() const { return cometType_; }  // :98

private:
    std::shared_ptr<CometOrbitType> cometType_;
    double homeBodySMA_ = 0.0;
    bool isCometTypeReady_ = false;
    double lastUpdateUT_ = 0.0;
    bool destroyed_ = false;
    float vfxRatio_ = 0.0f;                  // :90
    bool vfxRatioSet_ = false;
};

namespace detail {
void RegisterCometVessel();  // VesselModuleFactory::Register("CometVessel", ...)
}  // namespace detail
}  // namespace ksp
