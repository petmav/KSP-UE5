// WP-57b: TutorialEditor.cs (training/A_VesselConstruction.sfs), the space center and the VAB. The part list's exclude filter of a page
// is EditorPartCatalog::lessonFilter.
#include "tutorial_lessons.hpp"

#include "ksp/editor/editor_logic.hpp"
#include "ksp/editor/part_catalog.hpp"
#include "ksp/modules/parachutes.hpp"
#include "ksp/parts/part_data.hpp"
#include "ksp/parts/part_loader.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/save/ship_construct.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;

bool Pod(const std::string& n) { return n == "mk1pod" || n == "mk1pod.v2"; }
bool Flea(const std::string& n) { return n == "solidBooster_sm" || n == "solidBooster.sm" || n == "solidBooster.sm.v2"; }
const std::string& NameOf(const Part* p) { return p->partInfo->name; }

EditorLogic* Logic() { return EditorLogic::fetch; }

std::vector<Part*> Sorted() { return Logic() != nullptr && Logic()->ship != nullptr ? Logic()->getSortedShipList() : std::vector<Part*>(); }

// Part.FindAttachNode(id).attachedPart
Part* At(Part* p, const char* node) {
    AttachNode* n = p->FindAttachNode(node);
    return n != nullptr ? n->attachedPart : nullptr;
}

// the list starts with the pod that carries the parachute
bool PodWithChute(const std::vector<Part*>& list) {
    if (list.size() < 2 || !Pod(NameOf(list[0]))) return false;
    Part* top = At(list[0], "top");
    return top != nullptr && NameOf(top) == "parachuteSingle";
}

// EditorLogic.CountAllSceneParts (EditorLogic.cs:5421): KSP's part prefabs are inactive and so not in Part.allParts, the port's are; the
// parts of the editor scene are asked from the host (a part held on the cursor is not counted, as in the C#)
int SceneParts() {
    const TutorialEnvironment& env = TutorialEnvironment::Current();
    if (Logic() == nullptr || !env.editorParts) return 0;
    const int count = env.editorParts();
    return Logic()->SelectedPart() != nullptr ? count - 1 : count;
}

class TutorialEditor : public PagedLesson {
public:
    TutorialEditor() : PagedLesson("TutorialEditor") {}

private:
    using Filter = std::function<bool(const std::string&)>;
    std::string stateName = "welcome";
    bool complete = false;
    std::string vesselName;

    void OnAssetSetup() override {
        instructorPrefabName = "Instructor_Wernher";
        const TutorialEnvironment& env = TutorialEnvironment::Current();
        const float width = env.screenWidth ? env.screenWidth() : 0.0f;
        // TutorialScenario.CalcDialogXRatio needs the editor's part list panel, which core has no size of: the C#'s fallback
        SetDialogRect(width > 0.0f ? dialogPadSides / width : 0.0f, 0.85f, 420.0f, 190.0f);
    }

    void OnLoad(ConfigNode& node) override {
        if (node.HasValue("statename")) stateName = *node.GetValue("statename");
        if (node.HasValue("complete")) complete = *node.GetValue("complete") == "True";
    }
    void OnSave(ConfigNode& node) override {
        stateName = GetCurrentStateName();
        node.AddValue("statename", stateName);
        node.AddValue("complete", complete ? "True" : "False");
    }

    // ExcludeFilters of the page: the parts the list shows ({} : every part)
    static void Show(const Filter& keep) {
        if (!keep) {
            EditorPartCatalog::lessonFilter = nullptr;
            return;
        }
        EditorPartCatalog::lessonFilter = [keep](const AvailablePart& a) { return keep(a.name); };
    }
    static void ShowNone() { Show([](const std::string&) { return false; }); }

    static void RemoveLocks() {
        for (const char* id : {"tutorialEditor_Stages", "tutorialEditor_Name", "tutorialEditor_Gizmos", "tutorialEditor_Reroot", "tutorialEditor_Modes",
                               "tutorialEditor_Copy", "tutorialEditor_Save", "tutorialEditor_PickPart", "tutorialEditor_PickIcon"})
            Unlock(id);
    }
    static void PickAllowed() {
        Unlock("tutorialEditor_PickPart");
        Unlock("tutorialEditor_PickIcon");
    }
    static void PickLocked() {
        Lock(ControlTypes::EDITOR_PAD_PICK_PLACE, "tutorialEditor_PickPart");
        Lock(ControlTypes::EDITOR_ICON_PICK, "tutorialEditor_PickIcon");
    }

    void OnOnDestroy() override {
        Show({});
        RemoveLocks();
        Unlock("tutorialEditor_Launch");
        Unlock("EditorTutorial");
    }

    TutorialItem Back(const char* key, std::function<bool()> enabled) {
        return Button(Loc(key), [this] { Tutorial->GoToLastPage(); }, std::move(enabled));
    }

    void OnTutorialSetup() override {
        if (complete) {
            CloseTutorialWindow();
            return;
        }
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;

        TutorialPage* welcome = Page("welcome", "#autoLOC_310122", {Label(Loc("#autoLOC_310129")), Next("#autoLOC_310130")});
        OnEnter(welcome, [this] { instructor.StopRepeatingEmote(); });

        TutorialPage* overview = Page("overview", "#autoLOC_310141", {Label(Loc("#autoLOC_310149", {hi})), Next("#autoLOC_310150")});
        Emote(overview, "anim_true_smileB");

        TutorialPage* center = Page("spaceCenter", "#autoLOC_310160", {Label(Loc("#autoLOC_310168"))});
        OnEnter(center, [this] {
            instructor.PlayEmote("anim_idle_lookAround");
            if (Game* g = HighLogic::CurrentGame()) g->Parameters->SpaceCenter.CanGoInVAB = true;
        });
        center->SetAdvanceCondition([] { return HighLogic::LoadedScene() == GameScenes::EDITOR; });

        TutorialPage* inside = Page("insideVAB", "#autoLOC_310181", {Label(Loc("#autoLOC_310206")), Next("#autoLOC_310207")});
        OnEnter(inside, [] {
            EditorDriver::SetInputLockFromGameParameters();
            ShowNone();
            Lock(ControlTypes::EDITOR_LOAD | ControlTypes::EDITOR_NEW, "EditorTutorial");
            Lock(ControlTypes::EDITOR_EDIT_STAGES, "tutorialEditor_Stages");
            Lock(ControlTypes::EDITOR_EDIT_NAME_FIELDS, "tutorialEditor_Name");
            Lock(ControlTypes::EDITOR_GIZMO_TOOLS, "tutorialEditor_Gizmos");
            Lock(ControlTypes::EDITOR_ROOT_REFLOW, "tutorialEditor_Reroot");
            Lock(ControlTypes::EDITOR_MODE_SWITCH, "tutorialEditor_Modes");
            Lock(ControlTypes::EDITOR_PAD_PICK_COPY, "tutorialEditor_Copy");
            Lock(ControlTypes::EDITOR_SAVE, "tutorialEditor_Save");
            Lock(ControlTypes::EDITOR_LAUNCH, "tutorialEditor_Launch");
        });

        TutorialPage* pod = Page("selectPod", "#autoLOC_310218", {Label(Loc("#autoLOC_310243", {hi}))});
        OnEnter(pod, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_smileA");
            PickAllowed();
            Show(Pod);
        });
        pod->SetAdvanceCondition([] {
            return Logic() != nullptr && Logic()->ship != nullptr && Logic()->ship->Parts().size() == 1 && Logic()->RootPart() != nullptr &&
                   Pod(NameOf(Logic()->RootPart()));
        });

        const auto noPod = [] { return Logic() == nullptr || Logic()->RootPart() == nullptr || !Pod(NameOf(Logic()->RootPart())); };

        TutorialPage* camera = Page(
            "camControls", "#autoLOC_310254",
            {Label(Loc("#autoLOC_310279", {c, c, c, Key(GameSettings::SCROLL_VIEW_UP), c, Key(GameSettings::SCROLL_VIEW_DOWN), c, "Mouse ScrollWheel", c,
                                           Key(GameSettings::ZOOM_IN), c, Key(GameSettings::ZOOM_OUT), c, c, "Mouse ScrollWheel"})),
             Back("#autoLOC_310280", noPod), Next("#autoLOC_310289", [] {
                 const std::vector<Part*> list = Sorted();
                 return list.size() == 1 && Pod(NameOf(list[0]));
             })});
        OnEnter(camera, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_idle_lookAround");
            PickLocked();
            ShowNone();
        });

        TutorialPage* chute = Page("addParachute", "#autoLOC_310307",
                                   {Label(Loc("#autoLOC_310327", {hi, hi, c, c})), Back("#autoLOC_310328", noPod), Next("#autoLOC_310337", [] {
                                        const std::vector<Part*> list = Sorted();
                                        return SceneParts() == 2 && list.size() == 2 && PodWithChute(list) && Logic()->SelectedPart() == nullptr;
                                    })});
        OnEnter(chute, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodA");
            Show([](const std::string& n) { return n == "parachuteSingle"; });
            PickAllowed();
        });

        TutorialPage* params = Page(
            "parachuteParams", "#autoLOC_310356",
            {Label(Loc("#autoLOC_310376", {c})), Button(Loc("#autoLOC_310377"), [this] {
                 PickAllowed();
                 Tutorial->GoToLastPage();
             }, [] {
                 const std::vector<Part*> list = Sorted();
                 return list.size() != 2 || !PodWithChute(list);
             }),
             Next("#autoLOC_310392", [] {
                 const std::vector<Part*> list = Sorted();
                 if (list.size() != 2 || !PodWithChute(list)) return false;
                 PartModule* m = list[1]->FindModuleImplementing([](PartModule& x) { return dynamic_cast<ModuleParachute*>(&x) != nullptr; });
                 if (m == nullptr) return false;
                 const float pressure = m->Get<float>("minAirPressureToOpen");
                 return pressure > 0.18f && pressure < 0.22f && m->Get<float>("deployAltitude") >= 999.0f;
             })});
        OnEnter(params, [this] {
            instructor.StopRepeatingEmote();
            PickLocked();
            ShowNone();
        });

        // a page of the booster: back while the pod and parachute are gone, next when the stack under the pod is as asked
        const auto lost = [] { return !PodWithChute(Sorted()); };
        const auto stack = [](std::size_t parts, const std::function<bool(Part*)>& bottom) {
            const std::vector<Part*> list = Sorted();
            return SceneParts() == static_cast<int>(parts) && list.size() == parts && PodWithChute(list) && bottom(At(list[0], "bottom")) &&
                   Logic()->SelectedPart() == nullptr;
        };

        TutorialPage* bacc = Page("addBacc", "#autoLOC_310414",
                                  {Label(Loc("#autoLOC_310434", {c, hi})), Back("#autoLOC_310435", lost), Next("#autoLOC_310446", [stack] {
                                       return stack(3, [](Part* p) { return p != nullptr && NameOf(p) == "solidBooster1-1"; });
                                   })});
        OnEnter(bacc, [this] {
            instructor.StopRepeatingEmote();
            PickAllowed();
            Show([](const std::string& n) { return n == "solidBooster1-1"; });
        });

        TutorialPage* remove = Page("removeBACC", "#autoLOC_310465",
                                    {Label(Loc("#autoLOC_310482", {hi, c})), Back("#autoLOC_310483", lost), Next("#autoLOC_310494", [stack] {
                                         return stack(2, [](Part* p) { return p == nullptr; });
                                     })});
        OnEnter(remove, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_false_disappointed");
            ShowNone();
        });

        TutorialPage* flea = Page("addFlea", "#autoLOC_310513",
                                  {Label(Loc("#autoLOC_310530", {hi})), Back("#autoLOC_310531", lost), Next("#autoLOC_310542", [stack] {
                                       return stack(3, [](Part* p) { return p != nullptr && Flea(NameOf(p)); });
                                   })});
        OnEnter(flea, [this] {
            instructor.StopRepeatingEmote();
            Show(Flea);
        });

        const auto rocketGone = [] {
            const std::vector<Part*> list = Sorted();
            if (SceneParts() != 3 || list.size() != 3 || !PodWithChute(list)) return true;
            Part* bottom = At(list[0], "bottom");
            return bottom == nullptr || !Flea(NameOf(bottom));
        };

        TutorialItem picture = Image("Squad/Tutorials/StagingStack", 64.0f, 128.0f);
        TutorialPage* staging = Page(
            "staging", "#autoLOC_310561",
            {Label(Loc("#autoLOC_310582")), RowBegin(), picture, Label(Loc("#autoLOC_310585")), RowEnd(), Label(Loc("#autoLOC_310587", {c, hi})),
             Button(Loc("#autoLOC_310588"), [this] {
                 Lock(ControlTypes::EDITOR_EDIT_STAGES, "tutorialEditor_Stages");
                 Tutorial->GoToLastPage();
             }, rocketGone),
             Next("#autoLOC_310603", [] { return StageManager::StageCount() == 2; })});
        OnEnter(staging, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
            ShowNone();
            Unlock("tutorialEditor_Stages");
            Lock(ControlTypes::EDITOR_PAD_PICK_PLACE, "tutorialEditor_PickPart");
        });

        TutorialPage* staging2 = Page("staging2", "#autoLOC_310617",
                                      {Label(Loc("#autoLOC_310625", {c})), Back("#autoLOC_310626", rocketGone), Next("#autoLOC_310640", [] {
                                           if (StageManager::StageCount() != 2) return false;
                                           Part* parachute = nullptr;
                                           Part* booster = nullptr;
                                           const std::vector<Part*> list = Sorted();
                                           for (std::size_t i = list.size(); i-- > 0;) {
                                               if (NameOf(list[i]) == "parachuteSingle") parachute = list[i];
                                               else if (Flea(NameOf(list[i]))) booster = list[i];
                                           }
                                           return parachute != nullptr && booster != nullptr && parachute->fields.inverseStage == 0 &&
                                                  booster->fields.inverseStage == 1;
                                       })});
        OnEnter(staging2, [this] { instructor.StopRepeatingEmote(); });

        TutorialPage* name = Page("nameSave1", "#autoLOC_310672",
                                  {Label(Loc("#autoLOC_310686", {c, hi})), Next("#autoLOC_310687", [this] {
                                       return Logic() != nullptr && Logic()->shipNameField != vesselName;
                                   })});
        OnEnter(name, [this] {
            instructor.StopRepeatingEmote();
            Unlock("tutorialEditor_Name");
            Unlock("tutorialEditor_Save");
            vesselName = Logic() != nullptr ? Logic()->shipNameField : std::string();
            GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
        });

        TutorialPage* conclusion = Page("conclusion", "#autoLOC_310701",
                                        {Label(Loc("#autoLOC_310726", {hi})), Button(Loc("#autoLOC_310727"), [this] {
                                             Show([](const std::string& n) {
                                                 return n == "parachuteSingle" || n == "mk1pod" || n == "mk1pod.v2" || Flea(n) || n == "solidBooster1-1";
                                             });
                                             complete = true;
                                             CompleteTutorial(false);
                                         })});
        OnEnter(conclusion, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
            if (Logic() != nullptr) {
                Logic()->allowSrfAttachment = true;
                Logic()->allowNodeAttachment = true;
            }
            RemoveLocks();
            Unlock("EditorTutorial");
        });

        stateName = HighLogic::LoadedScene() != GameScenes::EDITOR ? "welcome" : "insideVAB";
        Tutorial->StartTutorial(stateName);
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialEditor() { return std::make_unique<TutorialEditor>(); }

}  // namespace ksp::tutorial
