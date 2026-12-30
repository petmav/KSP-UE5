// WP-41a: the editor scene of the game host (kspcore/kspcore_editor.h). What the Unity scene objects of the EDITOR scene do around the ported EditorLogic:
//
//   EditorDriver (EditorDriver.cs:70 Awake, :110 Start)   the facility, the launch sites, the start-up ship
//   EditorLogic (ksp/editor/editor_logic.hpp)             the placement loop, the undo stack
//   StageManager, VesselDeltaV, EngineersReport           the panels' models
//   Part (Part.cs:1663 Start, :4094 FixedUpdate)          their editor branches
//   GizmoOffsetHandle / GizmoRotateHandle                 the handles under the mouse (the geometry is the host's: see STATUS.md)
//   CrewAssignmentDialog                                  its manifest (ShipConstruction.ShipManifest)
//
// The camera, the building, every widget and all drawing are the shell's. EditorHost lives as long as the scene; EditorLibrary (part list, craft list) as long as
// the sim, so a shell can fill its lists from any scene that has a game.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/unity/vector.hpp"
#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_frame.h"

namespace ksp {
class CelestialBody;
class CoroutineScheduler;
class ShipConstruct;
class Part;
class VesselCrewManifest;
}  // namespace ksp

namespace ksp::host {

class PartModelHost;

struct GameConfig;

// What the editor scene uses of the sim that owns it (GameHost::Impl)
struct EditorServices {
    const GameConfig* config = nullptr;
    CoroutineScheduler* scheduler = nullptr;
    CelestialBody* kerbin = nullptr;
    std::vector<CelestialBody*> bodies;
    CelestialBody* sun = nullptr;
    const bool* uiHover = nullptr;                                 // the input frame's ui_hover_lock
    std::shared_ptr<VesselCrewManifest>* manifest = nullptr;       // owner of what ShipConstruction.ShipManifest points at
    std::function<void()> applyCommands;                           // GameHost::Impl::ApplyCommands (once per Update)
    std::function<void(int kind, int a, int b, int id, const char* text, const double* d, int nd)> post;
};

// The values of the Unity editor scenes that the decompiled code does not hold (kspcore_editor_scene_values), with the host's own stand-ins
struct EditorSceneValues {
    bool boundsSet = false;
    float boundsCenter[3] = {0.0f, 0.0f, 0.0f}, boundsSize[3] = {0.0f, 0.0f, 0.0f};
    bool spawnSet = false;
    float spawnPoint[3] = {0.0f, 0.0f, 0.0f};
    float dragSharpness = 1.0e6f;       // the held part is at the cursor in every frame
    float nodeMarkerHalfSize = 0.5f;    // Unity's primitive sphere
    float gizmoHandleDistance = 0.12f, gizmoHandleRadius = 0.02f;
    void Apply(const kspcore_editor_scene_values& v);
};

class EditorHost {
public:
    EditorHost(EditorServices services, EditorSceneValues& values);
    ~EditorHost();
    EditorHost(const EditorHost&) = delete;
    EditorHost& operator=(const EditorHost&) = delete;

    void Compose();   // before HighLogic.OnSceneLoaded
    void Start();     // EditorDriver.Awake / Start, EditorLogic.Awake / Start
    // PlayerLoop scripts
    void UpdateScript();
    void FixedUpdateScript();
    void LateUpdateScript();
    PartModelHost& Models();  // WP-48a: the editor parts' models

    void Command(const kspcore_command& c);          // the KSPCORE_CMD_EDITOR_* kinds
    void PurchasePart(const std::string& partName);  // WP-46c
    void VehicleCommand(const kspcore_command& c);   // WP-40d: action groups, resources, variants (editor_vehicle_host.cpp)
    // ---- WP-40d (kspcore_editor.h) ----
    size_t ActionGroups(const kspcore_editor_action_group** out);
    bool ActionPanel(kspcore_editor_action_panel& out);
    size_t GroupActions(int set, const kspcore_editor_action_item** out);
    size_t PartActions(const kspcore_editor_action_item** out);
    size_t ActionsOfPart(uint32_t partId, const kspcore_editor_action_item** out);
    size_t PartVariants(uint32_t partId, const kspcore_editor_variant** out);
    size_t PartOptions(uint32_t partId, const kspcore_editor_part_option** out);
    int SubassemblySave(const std::string& name, const std::string& description, bool overwrite);
    int SubassemblyLoad(const std::string& path);
    Part* FindPart(uint32_t id) const;               // Part::instanceID
    bool SelectingRoot() const;                      // st_podSelect: the part list offers root parts only
    // the snapshot's parts (alive ones, in creation order) and the poses their modules keep as numbers
    const std::vector<Part*>& CollectParts();
    std::vector<Part*> ShipParts();  // of those, the ones in the ship (WP-33b)
    void ShownCategory(int group, const std::string& name);  // WP-57c: the part list shows this category
    int SelectedActionGroup() const;                          // WP-57c: the action group panel's selected group (0: an axis group or none)

    // ---- WP-47b: what the editor camera reads and sets ----
    ShipConstruct* Ship() const;
    bool PointerOverUI() const;
    // the EditorBounds values only the camera reads (cameraStartDistance / Max / Min, cameraOffsetBounds as centre and extents)
    void SetCameraBounds(float start, float max, float min, const Vector3f& offsetCenter, const Vector3f& offsetExtent);
    // ---- kspcore_editor.h; failures throw ----
    void SetCamera(const double position[3], const float rotation[4], float verticalFov, float nearClip);
    void SceneValuesChanged();
    const kspcore_editor_view* View();               // null before the first frame
    int Exit(bool discard);
    int NewShip(bool discard);
    void LoadCraft(const std::string& path, bool merge);
    int Save(bool overwrite);
    const std::string& SavedPath() const;
    size_t Crew(const kspcore_editor_seat** out);
    size_t CrewAvailable(const kspcore_editor_kerbal** out);
    void CrewAssign(uint32_t partId, int seat, const std::string& kerbal);
    void CrewAction(int action);
    size_t Report(const kspcore_editor_concern** out);
    // WP-46c: the entry purchase of a part (PartListTooltipController.cs:301); throws for an unknown part
    kspcore_part_purchase PartPurchase(const std::string& partName);
    int Launch(const std::string& site);
    bool CheckGet(kspcore_editor_check& out);
    int CheckAnswer(bool proceed);

private:
    struct State;
    std::unique_ptr<State> s_;
};

// The part list and the craft browser's list (EditorPartCatalog, ShipTemplate); no editor scene needed
// WP-FIX-22: why this craft cannot be loaded: one line that names each part without an AvailablePart once, "" when all are there
// (ShipConstruct.cs:390-405).
std::string UnusablePartsMessage(const ConfigNode& craft);

class EditorLibrary {
public:
    EditorLibrary();
    ~EditorLibrary();
    size_t Categories(int group, const kspcore_editor_category** out);
    std::string CategoryName(int group, int category);  // WP-57c
    size_t Parts(const kspcore_editor_part_query& query, bool podSelect, const kspcore_editor_part_info** out, const kspcore_editor_part_resource_info** resources);
    size_t Crafts(const std::string& gameRoot, int facility, const kspcore_craft_file** out);
    // WP-40d (EditorPartList.cs:415 RefreshSubassemblies, EditorSubassemblyItem.cs OnDeleteConfirm)
    size_t Subassemblies(const kspcore_craft_file** out);
    void SubassemblyDelete(const std::string& path);

private:
    struct State;
    std::unique_ptr<State> s_;
};

}  // namespace ksp::host
