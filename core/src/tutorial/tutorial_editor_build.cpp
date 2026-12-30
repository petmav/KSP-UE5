// WP-57c: the second and third construction lessons, TutorialEditorMid.cs (training/B_VesselConstruction) and TutorialEditorAdvanced.cs
// (C_VesselConstruction). The C# repeats the whole stack test in every Check_ method with one more step each time; here each lesson has one
// test that stops after the step asked for. Where the steps differ (amount of fuel, number of children) the step decides.
#include <algorithm>
#include <filesystem>

#include "ksp/modules/base_event.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/parachutes.hpp"
#include "ksp/parts/part_data.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/save_enums.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "tutorial_editor_common.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;
using namespace editorlesson;

// ---- what both lessons test ------------------------------------------------------------------------------------------------------------

Part* RootPart() { return Logic() != nullptr && Logic()->ship != nullptr ? Logic()->RootPart() : nullptr; }
bool Named(const Part* p, const char* name) { return p != nullptr && NameOf(p) == name; }
// name or its "v2" replacement
bool Either(const Part* p, const char* name) { return p != nullptr && (NameOf(p) == name || NameOf(p) == std::string(name) + ".v2"); }
// part.FindAttachNodeByPart(other).id == id
bool OnNode(Part* p, Part* other, const char* id) {
    AttachNode* n = p->FindAttachNodeByPart(other);
    return n != nullptr && n->id == id;
}
bool Thrust(Part* p, float low, float high) {
    ModuleEngines* m = Engine(p);
    return m != nullptr && m->thrustPercentage() >= low && !(m->thrustPercentage() > high);
}
bool ChuteSet(Part* p, float pressure) {
    ModuleParachute* m = Chute(p);
    return m != nullptr && !(m->Get<float>("minAirPressureToOpen") < pressure) && m->Get<float>("deployAltitude") >= 999.0f;
}

// ---- TutorialEditorMid.cs:39-388 ---------------------------------------------------------------------------------------------------------

enum class Mid { Bare, Chute, Name, Goo, Dec, Tanks, Engine, Fins };

bool CheckMid(Mid step, const std::string& oldVesselName) {
    static const int parts[] = {2, 2, 2, 4, 5, 10, 11, 15};
    const int num = parts[static_cast<int>(step)];
    if (SceneParts() != num) return false;
    const std::vector<Part*> list = Sorted();
    if (static_cast<int>(list.size()) != num || !Pod(NameOf(list[0]))) return false;
    Part* root = list[0];
    Part* chute = At(root, "top");
    if (!Named(chute, "parachuteSingle")) return false;
    if (step == Mid::Bare) return true;
    if (!ChuteSet(chute, 0.74f)) return false;
    if (step == Mid::Chute) return true;
    if (Logic()->shipNameField == oldVesselName) return false;
    if (step == Mid::Name) return true;
    std::vector<Part*> goo;
    for (Part* p : root->children)
        if (NameOf(p) == "GooExperiment") goo.push_back(p);
    if (goo.size() != 2 || goo[0]->partTransform.position.y < root->partTransform.position.y) return false;
    if (step == Mid::Goo) return true;
    Part* dec = At(root, "bottom");
    if (!Named(dec, "Decoupler.1") || At(dec, "top") != root) return false;
    if (step == Mid::Dec) return true;
    Part* tank = At(dec, "bottom");
    if (!Named(tank, "fuelTankSmallFlat")) return false;
    for (int n = 3; n >= 0; --n) {
        if (tank->children.size() != 1 || At(tank, "bottom") == nullptr) return false;
        tank = tank->children[0];
        if (!Named(tank, "fuelTankSmallFlat")) return false;
    }
    if (step == Mid::Tanks) return tank->children.empty();
    if (tank->children.size() != (step == Mid::Engine ? 1u : 5u)) return false;
    Part* engine = tank->children[0];
    if (!Either(engine, "liquidEngine2") || !OnNode(engine, tank, "top")) return false;
    if (step == Mid::Engine) return true;
    std::vector<Part*> fins = tank->children;
    fins.erase(std::find(fins.begin(), fins.end(), engine));
    for (int n = 3; n >= 0; --n) {
        Part* fin = fins[static_cast<std::size_t>(n)];
        if (!Named(fin, "basicFin")) return false;
        const Vector3f d = fin->partTransform.up() - root->partTransform.up();
        if (!(d.x * d.x + d.y * d.y + d.z * d.z < 9.99999944e-11f)) return false;  // Vector3 !=
    }
    return true;
}

// ---- TutorialEditorAdvanced.cs:28-2524 ---------------------------------------------------------------------------------------------------

enum class Adv {
    Pod, Chute, ChuteStats, DecouplerPod, RCSTank, RCSTankLoading, Tanks, EngineUpper, TanksDry, TanksWet, RCSThrusters, Electric, LowerDec,
    LowerTanks, LowerEngine, LowerEngineStats, RadialDecs, Solids, SolidsStats, Nosecones, Fins, T45Staging, Abort
};

bool Rcs(const Part* p) { return Either(p, "RCSBlock"); }

// the last child of that name that hangs on one of `parent`'s nodes (the C# walks the children from the end); counts the RCS blocks passed
Part* ChildOnNode(Part* parent, const char* name, int& rcs) {
    Part* found = nullptr;
    for (std::size_t i = parent->children.size(); i-- > 0;) {
        Part* c = parent->children[i];
        if (Named(c, name) && parent->FindAttachNodeByPart(c) != nullptr) found = c;
        else if (Rcs(c)) ++rcs;
    }
    return found;
}

// TutorialEditorAdvanced.cs:2268 (CheckAbort's tail): the Abort group holds the two decouplers kinds and the two engines
bool AbortGroup() {
    const std::vector<BaseAction*> actions =
        BaseAction::CreateActionList(Logic()->ship->Parts(), static_cast<int64_t>(KSPActionGroup::Abort), 0, false, true);
    if (actions.size() != 5) return false;
    bool noDecoupler = true, noUpper = true, noLower = true;
    int radials = 0;
    for (BaseAction* a : actions) {
        const PartPrefab* owner = a->listParent->module != nullptr ? a->listParent->module->part : a->listParent->part;
        const Part* part = static_cast<const Part*>(owner);
        if (a->name == "DecoupleAction") {
            if (Named(part, "Decoupler.1")) noDecoupler = false;
            else if (Named(part, "radialDecoupler")) ++radials;
        } else if (a->name == "ShutdownAction") {
            if (Either(part, "liquidEngine3")) noUpper = false;
            else if (Either(part, "liquidEngine2")) noLower = false;
        }
    }
    return !(noDecoupler || noUpper || noLower) && radials == 2;
}

bool CheckAdv(Adv step) {
    // the pod and the parachute
    Part* root = RootPart();
    if (root == nullptr || !Pod(NameOf(root))) return false;
    if (step == Adv::Pod) return true;
    Part* chute = At(root, "top");
    if (!Named(chute, "parachuteSingle")) return false;
    if (step == Adv::Chute) return true;
    if (step == Adv::ChuteStats) return ChuteSet(chute, 0.72f);
    // the upper stage
    Part* dec = At(root, "bottom");
    if (!Named(dec, "Decoupler.1") || !OnNode(dec, root, "top")) return false;
    if (step == Adv::DecouplerPod) return true;
    Part* mono = At(dec, "bottom");
    if (!Named(mono, "RCSFuelTank")) return false;
    if (step == Adv::RCSTank) return true;
    PartResource* fuel = mono->Resources.Get("MonoPropellant");
    if (fuel == nullptr) return false;
    if (step == Adv::RCSTankLoading) return fuel->amount < 105.0 && fuel->amount > 95.0;
    if (fuel->amount > 102.0 || !(fuel->amount >= 90.0)) return false;

    int rcs = 0;
    Part* flat = nullptr;
    if (step < Adv::RCSThrusters) {
        if (mono->children.size() != 1) return false;
        flat = mono->children[0];
        if (!Named(flat, "fuelTankSmallFlat") || mono->FindAttachNodeByPart(flat) == nullptr) return false;
    } else {
        if (mono->children.size() != 1 && mono->children.size() != 5) return false;
        flat = ChildOnNode(mono, "fuelTankSmallFlat", rcs);
        if (flat == nullptr) return false;
    }
    int unused = 0;
    Part* tank = ChildOnNode(flat, "fuelTank", step < Adv::RCSThrusters ? unused : rcs);
    if (tank == nullptr) return false;
    if (step == Adv::Tanks) return true;
    const double propellant = ResourceAmount(*flat, "LiquidFuel") + ResourceAmount(*flat, "Oxidizer") + ResourceAmount(*tank, "LiquidFuel") +
                              ResourceAmount(*tank, "Oxidizer");
    if (step == Adv::TanksDry && propellant > 0.5) return false;
    if (step >= Adv::TanksWet && propellant < 499.0) return false;

    Part* engine = nullptr;
    if (step < Adv::RCSThrusters) {
        if (tank->children.size() != 1) return false;
        engine = tank->children[0];
        return Either(engine, "liquidEngine3") && OnNode(engine, tank, "top");
    }
    if (step == Adv::RCSThrusters) {
        if (tank->children.size() != 1 && tank->children.size() != 5) return false;
    } else if (tank->children.size() != 9 && tank->children.size() != 13) {
        return false;
    }
    int batteries = 0, panels = 0;
    for (std::size_t i = tank->children.size(); i-- > 0;) {
        Part* c = tank->children[i];
        if (Either(c, "liquidEngine3") && OnNode(c, tank, "top")) engine = c;
        if (Rcs(c)) ++rcs;
        else if (Named(c, "batteryPack")) ++batteries;
        else if (Named(c, "solarPanels5")) ++panels;
    }
    if (rcs != 4 || engine == nullptr) return false;
    if (step == Adv::RCSThrusters) return true;
    if (batteries != 4 || panels != 4) return false;
    if (step == Adv::Electric) return true;

    // the lower stage
    Part* lowerDec = At(engine, "bottom");
    if (!Named(lowerDec, "Decoupler.1") || !OnNode(lowerDec, engine, "top")) return false;
    if (step == Adv::LowerDec) return true;
    if (lowerDec->children.size() != 1) return false;
    Part* upperTank = lowerDec->children[0];
    if (lowerDec->FindAttachNodeByPart(upperTank) == nullptr || upperTank->children.size() != 1) return false;
    Part* lowerTank = upperTank->children[0];
    if (upperTank->FindAttachNodeByPart(lowerTank) == nullptr) return false;
    if (!Named(upperTank, "fuelTank") || !Named(lowerTank, "fuelTank")) return false;
    if (step == Adv::LowerTanks) return true;
    Part* main = nullptr;
    std::vector<Part*> radials;
    int fins = 0;
    for (std::size_t i = lowerTank->children.size(); i-- > 0;) {
        Part* c = lowerTank->children[i];
        if (Either(c, "liquidEngine2") && OnNode(c, lowerTank, "top")) main = c;
        else if (Named(c, "radialDecoupler")) radials.push_back(c);
        else if (Named(c, "R8winglet")) ++fins;
    }
    if (main == nullptr) return false;
    if (step >= Adv::Fins && fins != 4) return false;
    if (step == Adv::LowerEngine) return true;
    if (!Thrust(main, 64.2f, 65.7f)) return false;
    if (step == Adv::LowerEngineStats) return true;
    if (radials.size() != 2) return false;
    if (step == Adv::RadialDecs) return true;
    std::vector<Part*> solids;
    for (std::size_t i = radials.size(); i-- > 0;) {
        if (radials[i]->children.size() != 1) return false;
        solids.push_back(radials[i]->children[0]);
    }
    for (std::size_t i = solids.size(); i-- > 0;) {
        Part* s = solids[i];
        if (!Either(s, "solidBooster")) return false;
        // lit with the T-45, after the radial decouplers' stage
        if (step >= Adv::T45Staging &&
            (s->fields.inverseStage != main->fields.inverseStage || s->fields.inverseStage <= radials[0]->fields.inverseStage))
            return false;
        if (step >= Adv::SolidsStats && !Thrust(s, 49.4f, 50.7f)) return false;
        if (step >= Adv::Nosecones && (s->children.size() != 1 || !Named(s->children[0], "noseCone"))) return false;
    }
    return step < Adv::Abort || AbortGroup();
}

// TutorialEditorAdvanced.cs:28 AttachedNum. EditorLogic::AreAllPartsConnected walks Part.allParts, which in the port holds the part prefabs
// too, so it is asked here over the editor's parts: every one of them is in the ship (a held part is not).
bool Attached(int n) {
    return Logic() != nullptr && Logic()->ship != nullptr && Logic()->SelectedPart() == nullptr && SceneParts() == n &&
           static_cast<int>(Logic()->ship->Parts().size()) == n;
}

// ---- the lessons ---------------------------------------------------------------------------------------------------------------------------

// what the two have in common: the save keys, the locks, the pages before the player takes over
class BuildLesson : public PagedLesson {
public:
    using PagedLesson::PagedLesson;

protected:
    std::string stateName = "welcome";
    bool complete = false;

    void OnAssetSetup() override {
        instructorPrefabName = "Instructor_Wernher";
        const TutorialEnvironment& env = TutorialEnvironment::Current();
        const float width = env.screenWidth ? env.screenWidth() : 0.0f;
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

    static ControlTypes Most() {
        return ControlTypes::EDITOR_ICON_HOVER | ControlTypes::EDITOR_ICON_PICK | ControlTypes::EDITOR_LOAD | ControlTypes::EDITOR_NEW |
               ControlTypes::EDITOR_PAD_PICK_PLACE | ControlTypes::EDITOR_PAD_PICK_COPY | ControlTypes::EDITOR_SYM_SNAP_UI |
               ControlTypes::EDITOR_EDIT_STAGES | ControlTypes::EDITOR_UNDO_REDO;
    }

    void OnOnDestroy() override {
        Show({});
        for (const char* id : {"tutorialEditor_Stages", "tutorialEditor_Name", "tutorialEditor_Gizmos", "tutorialEditor_Reroot",
                               "tutorialEditor_Modes", "tutorialEditor_Copy", "tutorialEditor_Save", "tutorialEditor_PickPart",
                               "tutorialEditor_PickIcon", "tutorialEditor_Most", "tutorialEditor_Launch"})
            Unlock(id);
    }

    void Welcome(const char* titleKey, const char* textKey) {
        TutorialPage* welcome = Page("welcome", titleKey, {Label(Loc(textKey))});
        OnEnter(welcome, [this] {
            instructor.StopRepeatingEmote();
            if (Game* g = HighLogic::CurrentGame()) g->Parameters->SpaceCenter.CanGoInVAB = true;
        });
        welcome->SetAdvanceCondition([] { return HighLogic::LoadedScene() == GameScenes::EDITOR; });
    }
    void Start() {
        stateName = HighLogic::LoadedScene() != GameScenes::EDITOR ? "welcome" : "overview";
        Tutorial->StartTutorial(stateName);
    }
};

class TutorialEditorMid : public BuildLesson {
public:
    TutorialEditorMid() : BuildLesson("TutorialEditorMid") {}

private:
    const std::string oldVesselName = "Hopper";

    static bool MidPart(const std::string& n) {
        return n == "Decoupler.1" || n == "GooExperiment" || n == "fuelTankSmallFlat" || n == "mk1pod" || n == "mk1pod.v2" ||
               n == "liquidEngine2" || n == "liquidEngine2.v2" || n == "parachuteSingle" || n == "basicFin";
    }

    // TutorialEditorMid.cs:390 CheckCraftFile, :402 CopyCraftFile
    static std::filesystem::path CraftFile() {
        return std::filesystem::path(TutorialEnvironment::Current().savesDir) / HighLogic::SaveFolder() / "Ships" / "VAB" / "Hopper.craft";
    }
    void CopyCraftFile() {
        const std::filesystem::path from =
            std::filesystem::path(TutorialEnvironment::Current().gameRoot) / "GameData" / "Squad" / "Tutorials" / "Hopper.craft";
        std::error_code ec;
        if (!std::filesystem::exists(from, ec)) {
            CloseTutorialWindow();
            return;
        }
        std::filesystem::create_directories(CraftFile().parent_path(), ec);
        std::filesystem::copy_file(from, CraftFile(), std::filesystem::copy_options::overwrite_existing, ec);
    }

    // a page of the player's work: its button is open when the craft is as asked and nothing is on the cursor
    TutorialPage* Work(const char* name, const char* titleKey, std::vector<TutorialItem> items, const char* buttonKey, Mid step,
                       std::function<bool()> also = {}) {
        items.push_back(Next(buttonKey, [this, step, also] {
            return CheckMid(step, oldVesselName) && (!also || also()) && Logic()->SelectedPart() == nullptr;
        }));
        return Page(name, titleKey, std::move(items));
    }

    void OnTutorialSetup() override {
        if (complete) {
            CloseTutorialWindow();
            return;
        }
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;

        Welcome("#autoLOC_314034", "#autoLOC_314043");

        TutorialPage* overview = Page("overview", "#autoLOC_314055",
                                      {Label(Loc("#autoLOC_314077")), Button(Loc("#autoLOC_314078"), [this] {
                                           GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
                                           CopyCraftFile();
                                           Tutorial->GoToNextPage();
                                       })});
        OnEnter(overview, [] {
            EditorDriver::SetInputLockFromGameParameters();
            ShowNone();
            Lock(ControlTypes::EDITOR_GIZMO_TOOLS, "tutorialEditor_Gizmos");
            Lock(ControlTypes::EDITOR_ROOT_REFLOW, "tutorialEditor_Reroot");
            Lock(ControlTypes::EDITOR_MODE_SWITCH, "tutorialEditor_Modes");
            Lock(ControlTypes::EDITOR_LAUNCH, "tutorialEditor_Launch");
            Lock(ControlTypes::EDITOR_SAVE, "tutorialEditor_Save");
            Lock(Most(), "tutorialEditor_Most");
        });

        const auto unlock = [this] {
            instructor.StopRepeatingEmote();
            Unlock("tutorialEditor_Most");
            Show(MidPart);
        };

        TutorialPage* load = Work("newLoad", "#autoLOC_314093", {Label(Loc("#autoLOC_314106", {c, hi, hi}))}, "#autoLOC_314107", Mid::Bare);
        OnEnter(load, unlock);
        OnUpdate(load, [this] {
            std::error_code ec;
            if (!std::filesystem::exists(CraftFile(), ec)) CopyCraftFile();
        });

        TutorialPage* fix = Work("fixChute", "#autoLOC_314126", {Label(Loc("#autoLOC_314140"))}, "#autoLOC_314141", Mid::Chute);
        OnEnter(fix, unlock);

        TutorialPage* rename = Work("rename", "#autoLOC_314156", {Label(Loc("#autoLOC_314166"))}, "#autoLOC_314167", Mid::Name);
        Emote(rename, "anim_true_thumbUp");

        TutorialPage* goo = Work("addGoo", "#autoLOC_314181", {Label(Loc("#autoLOC_314189", {hi}))}, "#autoLOC_314190", Mid::Name, [] {
            return Logic()->partListGroup == static_cast<int>(EditorPartCatalog::Group::Function) && Logic()->partListCategory == "Science";
        });
        OnEnter(goo, [this] { instructor.PlayEmote("anim_true_nodB"); });

        TutorialPage* test = Work("gooTest", "#autoLOC_314205",
                                  {Label(Loc("#autoLOC_314213")), RowBegin(), Image("Squad/Tutorials/EditorSymm", 92.0f, 92.0f),
                                   Label(Loc("#autoLOC_314216", {hi, c, Key(GameSettings::Editor_toggleSymMode)})), RowEnd(),
                                   Label(Loc("#autoLOC_314218", {hi, hi}))},
                                  "#autoLOC_314219", Mid::Goo);
        Emote(test, "");

        TutorialPage* dec = Work("addDecoupler", "#autoLOC_314233", {Label(Loc("#autoLOC_314242", {hi, hi}))}, "#autoLOC_314243", Mid::Dec);
        Emote(dec, "anim_true_nodA");

        TutorialPage* autostage =
            Work("autostageExplain", "#autoLOC_314257", {Label(Loc("#autoLOC_314266", {c}))}, "#autoLOC_314267", Mid::Dec);
        Emote(autostage, "anim_true_thumbUp");

        TutorialPage* tanks = Work("placeTanks", "#autoLOC_314281",
                                   {Label(Loc("#autoLOC_314289", {c, Key(GameSettings::MODIFIER_KEY), hi}))}, "#autoLOC_314290", Mid::Tanks);
        Emote(tanks, "");

        TutorialPage* engine =
            Work("placeEngine", "#autoLOC_314304", {Label(Loc("#autoLOC_314312", {hi, hi}))}, "#autoLOC_314313", Mid::Engine);
        Emote(engine, "anim_true_nodB");

        TutorialPage* fins = Work("placeFins", "#autoLOC_314327",
                                  {Label(Loc("#autoLOC_314335", {hi, hi})), RowBegin(), Image("Squad/Tutorials/EditorSnap4x", 92.0f, 92.0f),
                                   Label(Loc("#autoLOC_314338", {c, Key(GameSettings::Editor_toggleAngleSnap)})), RowEnd(),
                                   Label(Loc("#autoLOC_314340", {hi}))},
                                  "#autoLOC_314341", Mid::Fins);
        Emote(fins, "");

        TutorialPage* conclusion = Page("conclusion", "#autoLOC_314355",
                                        {Label(Loc("#autoLOC_314364", {hi})), Button(Loc("#autoLOC_314365"), [this] {
                                             Show({});
                                             complete = true;
                                             CompleteTutorial();
                                         })});
        OnEnter(conclusion, [this] {
            instructor.PlayEmote("anim_true_thumbsUp");
            Unlock("tutorialEditor_Gizmos");
        });

        Start();
    }
};

class TutorialEditorAdvanced : public BuildLesson {
public:
    TutorialEditorAdvanced() : BuildLesson("TutorialEditorAdvanced") {}

private:
    static bool AdvPart(const std::string& n) {
        for (const char* k : {"mk1pod", "mk1pod.v2", "parachuteSingle", "Decoupler.1", "RCSFuelTank", "fuelTankSmallFlat", "fuelTank",
                              "liquidEngine3", "liquidEngine3.v2", "RCSBlock", "RCSBlock.v2", "solarPanels5", "batteryPack", "liquidEngine2",
                              "liquidEngine2.v2", "radialDecoupler", "solidBooster", "solidBooster.v2", "noseCone", "R8winglet"})
            if (n == k) return true;
        return false;
    }

    enum class Hands { Keep, Take, Give };  // the "tutorialEditor_Most" lock of the page's OnEnter

    // one page of TutorialEditorAdvanced.OnTutorialSetup: a text (with its arguments), a button and what opens it
    void Step(const char* name, const char* titleKey, const char* textKey, const std::vector<std::string>& args, const char* buttonKey,
              std::function<bool()> open = {}, const char* emote = "", Hands hands = Hands::Keep, std::vector<TutorialItem> extra = {},
              std::function<void()> also = {}) {
        std::vector<TutorialItem> items{Label(Loc(textKey, args))};
        items.insert(items.end(), extra.begin(), extra.end());
        items.push_back(Next(buttonKey, std::move(open)));
        TutorialPage* page = Page(name, titleKey, std::move(items));
        OnEnter(page, [this, emote, hands, also] {
            instructor.StopRepeatingEmote();
            if (*emote != '\0') instructor.PlayEmote(emote);
            if (hands == Hands::Take) Lock(Most() | ControlTypes::EDITOR_SAVE, "tutorialEditor_Most");
            if (hands == Hands::Give) Unlock("tutorialEditor_Most");
            if (also) also();
        });
    }
    // open when the craft is at `step` and has `n` parts, all connected
    static std::function<bool()> When(Adv step, int n) {
        return [step, n] { return CheckAdv(step) && Attached(n); };
    }

    void OnTutorialSetup() override {
        if (complete) {
            CloseTutorialWindow();
            return;
        }
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        const std::string pitchDown = Key(GameSettings::Editor_pitchDown), yawLeft = Key(GameSettings::Editor_yawLeft),
                          pitchUp = Key(GameSettings::Editor_pitchUp), yawRight = Key(GameSettings::Editor_yawRight),
                          rollLeft = Key(GameSettings::Editor_rollLeft), rollRight = Key(GameSettings::Editor_rollRight);
        const auto actions = [] { return Logic() != nullptr && Logic()->editorScreen == EditorScreen::Actions; };

        Welcome("#autoLOC_312688", "#autoLOC_312696");

        Step("overview", "#autoLOC_312709", "#autoLOC_312730", {}, "#autoLOC_312731", {}, "", Hands::Keep, {}, [] {
            EditorDriver::SetInputLockFromGameParameters();
            Show(AdvPart);
            Lock(ControlTypes::EDITOR_ROOT_REFLOW, "tutorialEditor_Reroot");
            Lock(ControlTypes::EDITOR_MODE_SWITCH, "tutorialEditor_Modes");
            Lock(ControlTypes::EDITOR_LAUNCH, "tutorialEditor_Launch");
            Lock(Most() | ControlTypes::EDITOR_SAVE, "tutorialEditor_Most");
        });
        Step("undoRedo", "#autoLOC_312744", "#autoLOC_312752", {c, Loc("#autoLOC_5030004"), c}, "#autoLOC_312753", {},
             "anim_idle_lookAround");
        Step("grabPod", "#autoLOC_312766", "#autoLOC_312777", {c}, "#autoLOC_312778", When(Adv::Pod, 1), "", Hands::Give);
        Step("addChute", "#autoLOC_312794", "#autoLOC_312803", {}, "#autoLOC_312804", When(Adv::Chute, 2), "anim_true_thumbUp");
        Step("chuteParams", "#autoLOC_312820", "#autoLOC_312828", {hi}, "#autoLOC_312829", When(Adv::ChuteStats, 2));
        Step("overviewUpper", "#autoLOC_312845", "#autoLOC_312855", {}, "#autoLOC_312856", {}, "anim_true_nodA", Hands::Take);
        Step("addDecoupler", "#autoLOC_312869", "#autoLOC_312879", {c, pitchDown, c, yawLeft, c, pitchUp, c, yawRight}, "#autoLOC_312880",
             When(Adv::DecouplerPod, 3), "anim_true_nodB", Hands::Give);
        Step("addRCSTank", "#autoLOC_312896", "#autoLOC_312904", {hi, hi}, "#autoLOC_312905", When(Adv::RCSTank, 4));
        Step("tweakRCSTank", "#autoLOC_312921", "#autoLOC_312929", {c}, "#autoLOC_312930", When(Adv::RCSTankLoading, 4));
        Step("addT100", "#autoLOC_312946", "#autoLOC_312954", {hi, hi}, "#autoLOC_312955", When(Adv::Tanks, 6), "anim_true_thumbUp");
        Step("add909", "#autoLOC_312971", "#autoLOC_312979", {hi}, "#autoLOC_312980", When(Adv::EngineUpper, 7));
        Step("turnOnCoM", "#autoLOC_312996", "#autoLOC_313006", {c}, "#autoLOC_313010",
             [] { return Logic() != nullptr && Logic()->comMarkerShown; }, "anim_true_thumbsUp", Hands::Take,
             {RowBegin(), Image("Squad/Tutorials/EditorCoM", 92.0f, 32.0f), RowEnd()});
        Step("moveCoM", "#autoLOC_313026", "#autoLOC_313036", {c}, "#autoLOC_313037", When(Adv::TanksDry, 7), "", Hands::Give);
        Step("refillTank", "#autoLOC_313053", "#autoLOC_313061", {}, "#autoLOC_313062", When(Adv::TanksWet, 7), "anim_idle_lookAround");
        Step("placeRCS", "#autoLOC_313078", "#autoLOC_313088", {}, "#autoLOC_313089",
             [] { return CheckAdv(Adv::TanksWet) && (Attached(7) || Attached(11)); }, "", Hands::Take);
        Step("placeRCS2", "#autoLOC_313105", "#autoLOC_313115",
             {c, Key(GameSettings::Editor_toggleAngleSnap), hi, hi, c, Key(GameSettings::Editor_resetRotation)}, "#autoLOC_313116",
             [] { return CheckAdv(Adv::RCSThrusters) && Attached(11) && !Logic()->comMarkerShown; }, "", Hands::Give);
        Step("placeElec", "#autoLOC_313132", "#autoLOC_313143", {}, "#autoLOC_313144", {}, "anim_idle_sigh", Hands::Take);
        Step("placeElec2", "#autoLOC_313157", "#autoLOC_313166",
             {hi, hi, c, pitchDown, c, yawLeft, c, pitchUp, c, yawRight, c, rollLeft, c, rollRight, hi, c, yawLeft, c, hi}, "#autoLOC_313167",
             When(Adv::Electric, 19), "", Hands::Give);
        Step("summaryUpper", "#autoLOC_313183", "#autoLOC_313194", {}, "#autoLOC_313195", {}, "anim_true_thumbUp", Hands::Take);
        Step("addDecouplerLower", "#autoLOC_313208", "#autoLOC_313218", {hi}, "#autoLOC_313219", When(Adv::LowerDec, 20), "", Hands::Give);
        Step("addLowerTanks", "#autoLOC_313235", "#autoLOC_313243", {hi}, "#autoLOC_313244", When(Adv::LowerTanks, 22), "anim_true_nodB");
        Step("addT45", "#autoLOC_313260", "#autoLOC_313268", {hi}, "#autoLOC_313269", When(Adv::LowerEngine, 23));
        Step("tweakT45", "#autoLOC_313285", "#autoLOC_313293", {c}, "#autoLOC_313294", When(Adv::LowerEngineStats, 23));
        Step("addRadials", "#autoLOC_313310", "#autoLOC_313318", {hi, hi}, "#autoLOC_313319", When(Adv::RadialDecs, 25), "anim_true_nodA");
        Step("addRT10s", "#autoLOC_313335", "#autoLOC_313343", {hi}, "#autoLOC_313344", When(Adv::Solids, 27));
        Step("tweakRT10s", "#autoLOC_313359", "#autoLOC_313367", {c}, "#autoLOC_313368", When(Adv::SolidsStats, 27));
        Step("addNosecones", "#autoLOC_313384", "#autoLOC_313392", {hi, hi, hi}, "#autoLOC_313393", When(Adv::Nosecones, 29));
        Step("addFins", "#autoLOC_313409", "#autoLOC_313417", {hi, hi}, "#autoLOC_313418", When(Adv::Fins, 33));
        Step("changeStaging", "#autoLOC_313434", "#autoLOC_313442", {}, "#autoLOC_313443", When(Adv::T45Staging, 33), "anim_true_thumbUp");
        Step("rotateVessel", "#autoLOC_313459", "#autoLOC_313467", {c, rollLeft, c, rollRight}, "#autoLOC_313468", [] {
            if (!(CheckAdv(Adv::T45Staging) && Attached(33))) return false;
            const float z = RootPart()->partTransform.right().z;
            return z > 0.99f || z < -0.99f;
        });
        Step("actionEditor", "#autoLOC_313484", "#autoLOC_313493", {c}, "#autoLOC_313494",
             [actions] { return CheckAdv(Adv::T45Staging) && Attached(33) && actions(); }, "", Hands::Keep, {},
             [] { Unlock("tutorialEditor_Modes"); });
        Step("actionGroups", "#autoLOC_313510", "#autoLOC_313518", {c, Key(GameSettings::AbortActionGroup), c, hi}, "#autoLOC_313519",
             [actions] {
                 const TutorialEnvironment& env = TutorialEnvironment::Current();
                 return CheckAdv(Adv::T45Staging) && Attached(33) && actions() && env.editorActionGroup &&
                        env.editorActionGroup() == static_cast<int>(KSPActionGroup::Abort);
             });
        Step("actionAbort", "#autoLOC_313535", "#autoLOC_313543", {c, hi, c, hi, c, hi}, "#autoLOC_313544", When(Adv::Abort, 33),
             "anim_true_nodB");

        TutorialPage* summary = Page("summary", "#autoLOC_313560",
                                     {Label(Loc("#autoLOC_313568", {hi})), Button(Loc("#autoLOC_313569"), [this] {
                                          complete = true;
                                          CompleteTutorial();
                                      })});
        Emote(summary, "anim_true_thumbsUp");

        Start();
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialEditorMid() { return std::make_unique<TutorialEditorMid>(); }
std::unique_ptr<ScenarioModule> MakeTutorialEditorAdvanced() { return std::make_unique<TutorialEditorAdvanced>(); }

}  // namespace ksp::tutorial
