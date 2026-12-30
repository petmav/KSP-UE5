// WP-34a: the cockpit interiors. PartLoader.cs:1616-1760 (the PROP / INTERNAL prefabs), InternalModel.cs, InternalProp.cs,
// InternalModule.cs and InternalSeat.cs. There is no Unity scene here: an interior is a tree of named transforms (the GameObject
// hierarchy the .mu models give) with the modules that read the vessel and write `Output` records; the shell applies the records to
// its own copy of the same models by transform name.
//
// A model that cannot be read (the CI mirror has empty .mu placeholders) does not drop the prop as PartCompiler would
// (PartLoader.cs:1683): the lookups then give a stand-in transform of the asked name with identity pose, and the object reports
// hasModelData = false.
//
// Coordinates: the root's pose is the interior relative to the vessel's transform (InternalModel.cs:40-48 with InternalSpace
// taken out: InternalSpace.InternalToWorld adds the active vessel's pose back).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/config/config_node.hpp"
#include "ksp/interior/part_interior.hpp"
#include "ksp/unity/color.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp {

class GameDatabase;
class Part;
class Vessel;

namespace interior {

enum NodeComponent : unsigned { kCamera = 1u, kRenderer = 2u, kLight = 4u, kCollider = 8u };

struct Node {
    std::string name;
    Node* parent = nullptr;
    std::vector<std::unique_ptr<Node>> children;
    Vector3f position;
    Quaternionf rotation = Quaternionf::identity();
    Vector3f scale{1.0f, 1.0f, 1.0f};
    unsigned components = 0;
    std::vector<std::string> clips;  // legacy animation clips of the Animation components on this transform
    bool standIn = false;            // made because no model data is readable
    bool hasBox = false;             // the box around the first collider, in this node's frame
    Vector3f boxCenter, boxSize;

    Node* AddChild(const std::string& childName);
    std::unique_ptr<Node> Clone() const;
    // InternalProp.cs:138 FindHeirarchyTransform: preorder, this node included
    Node* Find(const std::string& childName);
    // InternalProp.cs:199 FindModelComponent: preorder, the first node with that name (empty = any) that has the component
    Node* FindComponent(const std::string& childName, unsigned component);
    void CollectComponents(const std::string& childName, unsigned component, std::vector<Node*>& out);  // empty name = every node
    void CollectClip(const std::string& clip, std::vector<Node*>& out);
    // Transform.TransformPoint / .rotation up to the root, the root's pose included
    Vector3f PointToRoot(Vector3f local) const;
    Quaternionf RotationToRoot() const;
};

// one MODEL node of a PROP or INTERNAL config (PartLoader.cs:1762); the values the .mu root gets whether or not it is readable
struct ModelEntry {
    std::string url, parent, name;
    Vector3f position;
    Quaternionf rotation = Quaternionf::identity();
    Vector3f scale{1.0f, 1.0f, 1.0f};
    std::vector<std::string> textures;  // "<old>,<new url>" (PartLoader.cs:1840)
};

// the compiled model of a PROP or INTERNAL config (PartLoader.cs:1762 CompileModel): `part` > `model` > the MODEL entries
struct CompiledModel {
    std::unique_ptr<Node> root;  // children only; empty when nothing could be read
    std::vector<ModelEntry> entries;      // the MODEL nodes (or the directory's first model)
    std::vector<std::string> textureSwaps;  // "<modelIndex>:<old>,<new url>" (PartLoader.cs:1840)
    bool loaded = false;                  // at least one .mu was readable
};

struct Definition {
    std::string name;    // config value `name`
    std::string url;     // the config's url
    std::string dirUrl;  // the directory url of the config file
    ConfigNode::NodePtr config;
    mutable std::shared_ptr<CompiledModel> model;  // compiled on first use
};

// PartLoader.internalProps / internalParts
class Library {
public:
    // model reader: url ("Squad/Props/VSI/model") -> the transform tree under a node, nullptr when unreadable
    using ReadModel = std::function<std::unique_ptr<Node>(const std::string& url)>;

    void Compile(const GameDatabase& db);
    void AddProp(Definition d) { props_.push_back(std::move(d)); }
    void AddSpace(Definition d) { spaces_.push_back(std::move(d)); }
    void SetModelReader(ReadModel r) { read_ = std::move(r); }
    const Definition* Prop(const std::string& name) const;   // PartLoader.cs:1616 (first of the name)
    const Definition* Space(const std::string& name) const;  // PartLoader.cs:1695 (last of the name)
    const CompiledModel& Model(const Definition& d) const;
    const std::vector<Definition>& props() const { return props_; }
    const std::vector<Definition>& spaces() const { return spaces_; }

private:
    std::vector<Definition> props_, spaces_;
    ReadModel read_;
    const GameDatabase* db_ = nullptr;
};

// ---- what the modules write -------------------------------------------------------------------------------------------------

enum class OutputKind : int {
    RotateFromInitial = 1,  // localRotation = <initial local rotation of `base`> * v (quaternion); value = degrees
    LocalRotation = 2,      // localRotation = v
    LocalPosition = 3,      // localPosition = v.xyz
    Active = 4,             // gameObject.SetActive(active)
    Emissive = 5,           // renderer material _EmissiveColor = v (rgba)
    Light = 6,              // Light.enabled = active, color = v, intensity = value
    Text = 7,               // a TextMeshPro under `target`: text, font, size = value, color = v
    Animation = 8,          // clip `text` at normalizedTime = value, speed 0
    Texture = 9             // renderer mainTexture = url `text`
};

struct Output {
    OutputKind kind = OutputKind::Active;
    std::string target;
    std::string base;  // RotateFromInitial: whose initial rotation (InternalAltimeterThreeHands.cs:39 quirk)
    float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float value = 0.0f;
    bool active = false;  // kinds Active, Emissive and Light only
    std::string text, font, align;
    bool wrapping = false;
};

class InternalModel;
class InternalProp;
class InternalModule;

// InternalButton.cs: the mouse events of one collider transform; the last registration of each kind wins
struct InternalButton {
    Node* node = nullptr;
    InternalModule* owner = nullptr;
    std::function<void()> onDown, onUp, onTap, onDoubleTap;
    std::function<void(float, float)> onDrag;  // (Input "Mouse X", "Mouse Y")
    // InternalButton.cs:139 TapRoutine
    bool isMouseDown = false, isTapStarted = false, tapped = false;
    double endTime = 0.0;
    void MouseDown(double now);
    void MouseUp(double now);
    void MouseDrag(float dx, float dy);
    void Tick(double now);
};

class InternalModule {
public:
    virtual ~InternalModule() = default;
    std::string className;
    int moduleID = 0;
    InternalProp* prop = nullptr;
    std::vector<Output> outputs;

    virtual void Load(const ConfigNode& node);  // InternalModule.cs:52: the KSPFields and OnLoad, then OnAwake
    virtual void OnAwake() {}
    virtual void OnUpdate() {}
    InternalModel& model() const;
    Part& part() const;
    Vessel* vessel() const;
    Output& Out(OutputKind kind, const std::string& target);

protected:
    virtual void LoadFields(const ConfigNode&) {}
};

class InternalProp {
public:
    InternalModel* internalModel = nullptr;
    std::string propName;
    int propID = 0;
    bool hasModel = false;      // InternalProp.cs:14 (false for a space's MODULE node)
    bool hasModelData = false;  // the .mu was readable
    std::vector<ModelEntry> entries;
    Node* node = nullptr;       // this prop's transform (a child of the interior's root)
    std::vector<std::unique_ptr<InternalModule>> modules;

    Node& SearchRoot() const;
    Node* FindModelTransform(const std::string& name) const;                        // InternalProp.cs:129
    Node* FindModelComponent(const std::string& name, unsigned component) const;    // :182
    std::vector<Node*> FindModelComponents(unsigned component) const;               // :233 (the name is ignored by the C#)
    std::vector<Node*> FindModelAnimators(const std::string& clip) const;           // :276
    InternalModule* AddModule(const ConfigNode& node);                             // :30
    void Load(const ConfigNode& node);                                             // :64
    void OnAwake();
    void OnUpdate();
};

class InternalSeat : public InternalModule {
public:
    std::string seatTransformName, displayseatName, displayseatIndex, portraitCameraName;
    std::string displayName;  // displayseatName after OnAwake's Localizer.Format
    bool allowCrewHelmet = true;
    Vector3f kerbalEyeOffset, kerbalScale{1.0f, 1.0f, 1.0f}, kerbalOffset, portraitOffset;
    Node* seatTransform = nullptr;
    Node* portraitCamera = nullptr;
    std::shared_ptr<ProtoCrewMember> crew;
    bool taken = false;
    bool spawned = false;  // kerbalRef != null: the IVA kerbal sits in the seat

    void OnAwake() override;
    void SpawnCrew();    // InternalSeat.cs:47
    void DespawnCrew();  // :62

protected:
    void LoadFields(const ConfigNode& node) override;
};

class InternalModel : public IPartInterior {
public:
    InternalModel() = default;
    InternalModel(const InternalModel&) = delete;
    InternalModel& operator=(const InternalModel&) = delete;

    Part* part = nullptr;
    std::string internalName;
    Node root;  // the InternalModel's own transform: pose relative to the vessel
    std::vector<std::unique_ptr<InternalProp>> props;
    std::vector<InternalSeat*> seats;
    std::vector<std::unique_ptr<InternalButton>> buttons;
    bool visible = false;
    bool hasModelData = false;
    const Library* library = nullptr;
    std::vector<std::string> textureSwaps;
    std::vector<ModelEntry> entries;

    void Instantiate(const Definition& space);  // PartLoader.cs:1740 LoadInternalSpace + Object.Instantiate
    void Load(const ConfigNode& node);          // InternalModel.cs:285
    InternalProp* AddProp(const ConfigNode& node);        // :329
    InternalProp* AddPropModule(const ConfigNode& node);  // :357
    void Initialize(Part& p);                   // :34
    void UpdatePose();                          // the pose part of :40 / :440
    void OnUpdate(bool internalCameraMode);     // :438
    Node* FindModelTransform(const std::string& name) { return root.Find(name); }
    InternalSeat* GetNextAvailableSeat();       // :180
    int GetNextAvailableSeatIndex();            // :199
    bool SitKerbalAt(const std::shared_ptr<ProtoCrewMember>& crew, InternalSeat* seat);  // :204
    void UnseatKerbalAt(InternalSeat& seat);    // :218
    void SpawnCrew();                           // :258
    void DespawnCrew();                         // :267
    void SetVisible(bool v) { visible = v; }    // :120
    InternalButton& Button(Node& node, InternalModule* owner);  // InternalButton.cs:26 Create

    bool SitKerbalAtNextSeat(ProtoCrewMember& crew) override;
    bool SitKerbalAtIndex(ProtoCrewMember& crew, int seatIndex) override;
    int SeatCount() const override { return static_cast<int>(seats.size()); }
    void UnseatKerbal(ProtoCrewMember& crew) override;  // :240

private:
    void AssignToSeat(const std::shared_ptr<ProtoCrewMember>& crew);  // :107
    void AddSeats(InternalProp& prop);
    Vector3f tmporgPos_;
    Quaternionf tmporgRot_ = Quaternionf::identity();
};

std::unique_ptr<InternalModule> MakeModule(const std::string& name);  // internal_modules.cpp

}  // namespace interior
}  // namespace ksp
