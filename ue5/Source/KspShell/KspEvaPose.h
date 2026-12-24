// The kerbals' animation (WP-UE-32): what Unity's legacy Animation component does with the clips a kerbal plays, the objects that follow
// others (TrackRigObject), and the skinning of the meshes that hang on several bones.
//
// Plain C++ without Unreal, so that ctest ue5.eva_pose can check it on every machine against ue5/Tools/eva_pose_reference.py. All values
// are Unity's: metres, left handed, y up, relative to the kerbal's root object; ToUnreal changes the axes at the very end.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace KspEva
{
struct FVec
{
	float X = 0.0f, Y = 0.0f, Z = 0.0f;
};

struct FRot
{
	float X = 0.0f, Y = 0.0f, Z = 0.0f, W = 1.0f;
};

struct FTrs
{
	FVec Position;
	FRot Rotation;
	FVec Scale{ 1.0f, 1.0f, 1.0f };
};

/** Rows of an affine transform: the linear part and the place. */
struct FAffine
{
	float M[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
};

FRot Mul(const FRot& A, const FRot& B);
FRot Inverse(const FRot& Q);
FRot Normalized(const FRot& Q);
FVec Rotate(const FRot& Q, const FVec& V);
FAffine Mul(const FAffine& A, const FAffine& B);
FVec Mul(const FAffine& A, const FVec& P);
FAffine Inverse(const FAffine& A);
FAffine ToAffine(const FTrs& T);
/** The same transform for points in Unreal's frame: (z, x, y) in centimetres. */
FAffine ToUnreal(const FAffine& A);

/** UnityEngine.WrapMode. */
enum : int { WrapDefault = 0, WrapOnce = 1, WrapLoop = 2, WrapPingPong = 4, WrapClampForever = 8 };

struct FCurve
{
	int Path = 0;
	/** 0 rotation, 1 position, 2 scale. */
	int Kind = 0;
	/** In FClips::Keys, counted in floats. */
	int First = 0;
	int NumKeys = 0;
};

struct FClip
{
	std::string Name;
	float Length = 0.0f;
	int WrapMode = WrapDefault;
	std::vector<FCurve> Curves;
};

/** Every clip of the extraction: clips.json and clips.bin. */
struct FClips
{
	std::vector<std::string> Paths;
	std::vector<FClip> Clips;
	/** Per key: time, value, in slope, out slope. */
	std::vector<float> Keys;
};

struct FNode
{
	std::string Name;
	int Parent = -1;
	bool bActive = true;
	std::string Tag;
	FTrs Rest;
};

struct FTrack
{
	int Node = -1, Target = -1;
	bool bKeepInitialOffset = false;
	/** TrackRigObject.pOff, rOff. */
	FVec Offset;
	FRot OffsetRotation;
};

/** One AnimationState of an Animation component. */
struct FState
{
	std::string Name;
	int Clip = -1;
	int Layer = 0;
	int WrapMode = WrapLoop;
	bool bAdditive = false;
	/** Object whose Animation component it is: the clip's paths count from there. */
	int Root = 0;
	/** AddMixingTransform: the objects it moves. Empty: all. */
	std::vector<std::uint8_t> Mask;
	/** The object of each curve; -1: the path leads nowhere (Unity leaves such a curve out). */
	std::vector<int> Targets;

	void AddMixing(const std::vector<FNode>& Nodes, int Node, bool bRecursive);
};

struct FPlay
{
	const FState* State = nullptr;
	/** Seconds since the start; runs past the clip's length, the wrap mode is applied here. */
	double Time = 0.0;
	float Weight = 1.0f;
};

struct FPose
{
	std::vector<FTrs> Local;
	std::vector<FRot> Rotation;
	std::vector<FAffine> World;

	FVec Position(int Node) const { return { World[Node].M[0][3], World[Node].M[1][3], World[Node].M[2][3] }; }
};

/** The object tree of one kerbal prefab with what is played on it. */
class FRig
{
public:
	std::vector<FNode> Nodes;
	std::vector<FTrack> Tracks;
	std::vector<FState> States;

	/** After Nodes and Tracks are set: the resting pose and the offsets the tracked objects keep. */
	void Build();
	/** Fills State.Targets from the clip's paths. Returns the number of curves without an object. */
	int Bind(FState& State, const FClips& Clips) const;
	const FState* Find(const std::string& Name) const;
	/** The object with this path below Root ("a/b/c"; "": Root itself); -1: there is none. */
	int FindPath(int Root, const std::string& Path) const;

	const FPose& Rest() const { return RestPose; }
	/** Blends the states as the legacy Animation component does, then lets the tracked objects follow. */
	void Evaluate(const FClips& Clips, const FPlay* Plays, int NumPlays, FPose& Out) const;
	/** Transform.rotation = Rotation, below the kerbal's root. */
	void SetRotation(FPose& Pose, int Node, const FRot& Rotation) const;

private:
	FPose RestPose;
	/** One past the last object below each one: the tree is stored parents first, children in a row. */
	std::vector<int> End;

	void Place(FPose& Pose, int First, int Last) const;
	void Follow(FPose& Pose) const;
	void SetPlace(FPose& Pose, int Node, const FVec& Position, const FRot& Rotation) const;
};

/** A state's time on the clip. */
float WrapTime(double Time, float Length, int WrapMode);
/** A curve's value; Out has 4 numbers for a rotation, 3 for the others. */
void Sample(const FClips& Clips, const FCurve& Curve, float Time, double* Out);

/** The weights of a mesh with bones (.kskin). */
struct FSkin
{
	int NumVertices = 0;
	std::vector<float> Weights;          // 4 per vertex
	std::vector<std::uint32_t> Numbers;  // 4 per vertex
	std::vector<FAffine> Bind;
	/** Bone number -> object of the rig. */
	std::vector<int> Bones;
};

/** Bone matrices for vertices in Unreal's frame. */
void Palette(const FSkin& Skin, const FPose& Pose, std::vector<FAffine>& Out);
/** Skins vertices First..Last-1. Tangents may be null. All arrays are packed float triples in Unreal's frame. */
void Deform(const FSkin& Skin, const std::vector<FAffine>& Palette, int First, int Last, const float* Positions, const float* Normals, const float* Tangents,
	float* OutPositions, float* OutNormals, float* OutTangents);
}
