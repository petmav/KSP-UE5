// WP-FIX-19: what two modules without a port of their own do to the transforms of a part's model, and which transforms of a model its modules switch on and off.
// PartModelHost applies the rules, MovingColliders asks for the names.
//
//   FlagDecalBackground  the flag parts hold every size, orientation and panel at once (up to 34 colliders); the module keeps one of them active
//                        (FlagDecalBackground.cs:417 EnableCurrentFlagMesh, the MESH nodes of :560 OnLoad)
//   CModuleLinkedMesh    a strut's or a fuel line's far end (obj_targetAnchor with obj_targetCollider): with a target it stands at the target, without one it is
//                        off (CompoundParts/CModuleLinkedMesh.cs:95 OnStart, :130 OnTargetSet, :179 OnTargetLost). WP-FIX-26, for the colliders only
//   ModuleLight          the two lamps that can be aimed: ModuleLight.cs:419 ModifyLightVector (called from OnStart and whenever an angle changes)
#pragma once

#include <string>
#include <vector>

#include "ksp/unity/quaternion.hpp"

namespace ksp {
class ConfigNode;
class Part;
class PartModule;
namespace mu {
class PartModelRig;
}
}  // namespace ksp

namespace ksp::host {

// FlagDecalBackground.cs:560: one MESH node
struct FlagMesh {
    std::string name, meshName, variantNames;
    bool portrait = false;
    int index = 0;  // meshes with the same name share one, in the order of the names: what `flagSize` selects
};
std::vector<FlagMesh> FlagMeshes(const ConfigNode& module);
// the MESH nodes of a module of the part (the MODULE node of its cfg)
std::vector<FlagMesh> FlagMeshesOf(const Part& part, const PartModule& module);
// EnableCurrentFlagMesh: is this one active? `portrait`: the module's displayingPortrait, which OnLoad makes false for a part without a portrait mesh (:612)
bool FlagMeshShown(const FlagMesh& mesh, int flagSize, bool portrait, const std::string& variant);

// The transforms ModuleLight turns and the local rotations it gives them now; -1: none
struct LampPose {
    int both = -1, rotate = -1, pitch = -1;  // movementTransform, movementTransformRotate, movementTransformPitch
    Quaternionf bothRotation = Quaternionf::identity(), rotateRotation = Quaternionf::identity(), pitchRotation = Quaternionf::identity();
};
LampPose LampPoseOf(const PartModule& light, const mu::PartModelRig& rig);

// The far end of a compound part's model in flight, put into `rig` (a copy of the part's). At the prefab's place the end is a sphere in the open, 1.7 m beside
// a strut: it held the halves of a jettisoned fairing. false: the part is no such part, or has not started (OnStart is what switches the end off, so the
// colliders PutShipToGround measures are still the prefab's); `rig` is as it was then.
bool PoseLinkedMesh(const Part& part, mu::PartModelRig& rig);

// The transforms of the part's model that its modules switch on and off (GameObject.SetActive) or hand to another part or throw away, by module:
// ModulePartVariants (GAMEOBJECTS), FlagDecalBackground (MESH), ModuleJettison, ModuleAnchoredDecoupler, ModuleStructuralNode, ModuleServiceModule,
// ModuleParachute. Not the wheels' and the ladders' (hosts of their own).
std::vector<std::string> SwitchedTransforms(Part& part);

}  // namespace ksp::host
