// WP-47b: the cameras of the game host's editor and space center scenes (ksp/cameras/editor_camera.hpp, space_center_camera.hpp).
// Each is one more PlayerLoop script after the scene's own; its pose is read through kspcore_camera.h.
#pragma once

#include <memory>

#include "kspcore/kspcore_camera.h"

namespace ksp {
class CelestialBody;
}

namespace ksp::host {

class EditorHost;

class SceneCameraHost {
public:
    SceneCameraHost();
    ~SceneCameraHost();
    SceneCameraHost(const SceneCameraHost&) = delete;
    SceneCameraHost& operator=(const SceneCameraHost&) = delete;

    // VABCamera / SPHCamera by EditorDriver.editorFacility, writing the pose of kspcore_editor_set_camera every frame.
    void StartEditor(EditorHost& editor);
    // SpaceCenterCamera2 at the KSC on `kerbin`, whose pqsController must answer GetSurfaceHeight.
    void StartSpaceCenter(CelestialBody& kerbin, const bool& uiHover);  // uiHover: the input frame's ui_hover_lock
    void Stop();
    bool Active() const;

    void Update();  // the PlayerLoop script
    void Info(kspcore_scene_camera_info& out) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
