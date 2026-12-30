// WP-FIX-27: FlagDecalBackground (FlagDecalBackground.cs), the flag part: which mesh is shown, the mass and price of the chosen size, and the large
// panel as a part with a body of its own. The textures (FlagDecal.updateFlag, the renderers, FlipTexture) are the shell's; the mesh on show is
// PartModelHost's.
#pragma once

#include <string>
#include <vector>

#include "ksp/modules/part_module.hpp"
#include "ksp/parts/flag_name_manager.hpp"

namespace ksp {

class Part;
struct PartVariant;
enum class ConstructionEventType : int;

class FlagDecalBackground : public PartModule, public IPartMassModifier, public IPartCostModifier {
public:
    using PartModule::PartModule;
    ~FlagDecalBackground() override;

    // the MESH nodes of a module's cfg (OnLoad, :563-:614): those with a name, a display name and a mesh name; meshes of one name share an index
    static std::vector<FlagMesh> ParseFlagMeshes(const ConfigNode& module);

    // Unity Instantiate: [SerializeField] List<FlagMesh> flagMeshes (the part's instances load a craft's node, which has no MESH)
    void CopySerializedFrom(const PartModule& from) override;
    void OnAwake() override;
    void OnLoad(const ConfigNode& node) override;
    void OnStart(StartState state) override;

    // the names the size chooser offers (UpdateUIChooseOptions, :348): display names of the orientation and of the flags or panels shown now
    std::vector<std::string> SizeOptions();
    // the mesh of the chosen size, orientation and variant; sets mass and cost (:417)
    void EnableCurrentFlagMesh();

    IPartMassModifier* AsMassModifier() override { return this; }
    IPartCostModifier* AsCostModifier() override { return this; }
    float GetModuleMass(float, ModifierStagingSituation) override { return mass; }  // :641
    ModifierChangeWhen GetModuleMassChangeWhen() override { return ModifierChangeWhen::FIXED; }
    float GetModuleCost(float, ModifierStagingSituation) override { return cost; }  // :651
    ModifierChangeWhen GetModuleCostChangeWhen() override { return ModifierChangeWhen::FIXED; }

    std::vector<FlagMesh> flagMeshes;
    float mass = 0.0f, cost = 0.0f;
    int flagSizeOffset = 0;  // FlagNameManager::STRUCTURAL_PART: a panel

private:
    void OnVariantApplied(Part* appliedPart, PartVariant* variant);
    bool IsFlagOrientationCounterPartAvailable();
    void UpdateUIChooseOptions();
    void OnEditorPartEvent(ConstructionEventType evt, Part* p);
    bool HasSurfaceAttachedParts();
    Part* PartOf() const;
    bool subscribed_ = false, editorSubscribed_ = false, fieldsHooked_ = false, hasSurfaceAttachedParts_ = false;
};

}  // namespace ksp
