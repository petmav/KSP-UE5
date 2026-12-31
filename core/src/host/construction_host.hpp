// WP-33d: EVA construction with the mouse in the game host (kspcore/kspcore_construction.h). The rules are the EVAConstructionModeEditor port
// (inventory/construction.cpp); this file is what KSP gets from Unity's scene: the camera's rays, Mouse.HoveredPart, the ground and surface
// raycasts, the attach node icons, the trigger contacts of the held part, the gizmo handles, sounds.
#pragma once

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ksp/editor/editor_gizmos.hpp"
#include "ksp/editor/editor_types.hpp"
#include "ksp/host/editor_pick.hpp"
#include "ksp/inventory/construction.hpp"
#include "kspcore/kspcore_construction.h"

namespace ksp::host {

struct InventoryHostScene;

class ConstructionHost {
public:
    ConstructionHost(const InventoryHostScene& scene, EVAConstructionModeController& controller, EVAConstructionModeEditor& editor,
                     EVAConstructionToolsUI& tools);
    ~ConstructionHost();
    ConstructionHost(const ConstructionHost&) = delete;
    ConstructionHost& operator=(const ConstructionHost&) = delete;

    void Update();                                  // once per frame, after the part modules' Update
    void SetCamera(const double position[3], const float rotation[4], float fov, float nearClip);
    bool SetMode(int mode);
    void Snap() { editor_.SnapButton(); }
    void CoordSpace() { editor_.ChangeCoordSpace(); }
    void Rotate(int key) { rotateKey_ = key; }
    bool View(kspcore_construction_view& out);
    void BeforeSave();                              // a part taken off the ship goes back onto it

private:
    struct Handle {
        Vector3f local{}, direction{}, position{};
        float radius = 0.0f;
        bool visible = true, hovered = false, dragged = false;
    };

    bool Open() const;
    Vector3d BodyCentre() const;
    Vector3f CameraPosition() const;                // world
    Vector3f CameraForward() const;
    void ScreenRay(const Vector3f& screen, double o[3], double d[3]) const;
    Vector3f WorldToScreen(const Vector3f& world) const;
    EditorRay MouseRay() const;
    std::vector<Part*> Pickable(const Part* held) const;
    std::optional<EditorPickHit> PickPart(const EditorRay& ray, const Part* except);
    bool NodeIconUnderCursor(Part& part, AttachNode& node, const Vector3f& worldPoint) const;
    std::vector<Part*> HeldContacts(Part& held);    // Part.cargoColliders: nullptr stands for a collider of no part
    void Poll();                                    // Mouse.HoveredPart, Input, EventSystem
    void Effect(const std::string& name, Part* part);
    void Moved(Part* part);                         // the physics bodies are made again around the part's new pose
    // gizmos
    void SyncGizmos();
    void PlaceHandles();
    int HandleUnderMouse();
    void UpdateGizmos();
    void EndDrag();
    const char* Keep(const std::string& s) {
        text_.push_back(s);
        return text_.back().c_str();
    }

    const InventoryHostScene& scene_;
    EVAConstructionModeController& controller_;
    EVAConstructionModeEditor& editor_;
    EVAConstructionToolsUI& tools_;
    std::unique_ptr<EditorPick> pick_;

    bool camera_ = false;
    double camPos_[3] = {};                         // relative to the body's centre
    Quaternionf camRot_ = Quaternionf::identity();
    float fov_ = 60.0f, nearClip_ = 0.0f;
    Vector3f lastMouse_{};

    int rotateKey_ = 0;
    std::vector<Part*> contacts_;
    std::string highlight_;
    Part* highlightPart_ = nullptr;

    std::optional<EditorGizmos::GizmoOffset> offset_;
    std::optional<EditorGizmos::GizmoRotate> rotate_;
    Part* gizmoPart_ = nullptr;
    std::vector<Handle> handles_;
    int drag_ = -1;
    Vector3f handlePos0_{}, handleAxis0_{}, mouse0_{}, planeNormal_{}, v0_{};
    float pixel2World_ = 0.0f, dAngle_ = 0.0f;

    std::vector<kspcore_editor_gizmo_handle> viewHandles_;
    std::vector<kspcore_editor_node> viewNodes_;
    std::deque<std::string> text_;  // a deque: the view keeps pointers into it
};

}  // namespace ksp::host
