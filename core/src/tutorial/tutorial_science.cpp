// WP-57b: TutorialScience.cs (training/D_Science.sfs), played at the space center. What the C# does to the second Wernher of the
// science archives (lights, position) is drawing and is not ported.
#include "tutorial_lessons.hpp"

#include "ksp/events/game_events.hpp"
#include "ksp/parts/part_loader.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/science/science.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

class TutorialScience : public PagedLesson {
public:
    TutorialScience() : PagedLesson("TutorialScience") {}

private:
    std::string stateName = "welcome";
    bool complete = false;
    bool enteredRDComplex = false;
    bool listening = false;

    // TutorialScience.cs, EnterRD
    void EnterRD() { enteredRDComplex = true; }

    void OnAssetSetup() override {
        instructorPrefabName = "Instructor_Wernher";
        const TutorialEnvironment& env = TutorialEnvironment::Current();
        const float width = env.screenWidth ? env.screenWidth() : 0.0f;
        SetDialogRect(width > 0.0f ? dialogPadSides / width : 0.0f, 0.9f, 400.0f, 250.0f);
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

    void OnOnDestroy() override {
        if (listening) events::GameEvents::onGUIRnDComplexSpawn.Remove(this, &TutorialScience::EnterRD);
        listening = false;
    }

    static bool Unlocked(const char* part) {
        const PartLoader* loader = PartLoader::Instance();
        const AvailablePart* ap = loader != nullptr ? loader->getPartInfoByName(part) : nullptr;
        return ap != nullptr && ResearchAndDevelopment::PartTechAvailable(ap);
    }

    void OnTutorialSetup() override {
        if (complete) {
            CloseTutorialWindow();
            return;
        }
        events::GameEvents::onGUIRnDComplexSpawn.Add(this, &TutorialScience::EnterRD);
        listening = true;

        TutorialPage* welcome = Page("welcome", "#autoLOC_318504", {Label(Loc("#autoLOC_318512", {instructor.CharacterName})), Next("#autoLOC_318513")});
        OnEnter(welcome, [this] { instructor.StopRepeatingEmote(); });

        TutorialPage* building = Page("rndBuilding", "#autoLOC_318525", {Label(Loc("#autoLOC_318533"))});
        OnEnter(building, [this] {
            instructor.StopRepeatingEmote();
            if (Game* g = HighLogic::CurrentGame()) g->Parameters->SpaceCenter.CanGoToRnD = true;
        });
        building->SetAdvanceCondition([this] { return enteredRDComplex; });

        TutorialPage* inside = Page("insideRnD", "#autoLOC_318545", {Label(Loc("#autoLOC_318553")), Next("#autoLOC_318554")});
        OnEnter(inside, [this] { instructor.PlayEmote("anim_idle_lookAround"); });

        TutorialPage* unlock = Page("unlockNextNode", "#autoLOC_318566",
                                    {Label(Loc("#autoLOC_318575", {tutorialControlColorString, tutorialHighlightColorString}))});
        OnEnter(unlock, [this] { instructor.PlayEmote("anim_true_smileA"); });
        unlock->SetAdvanceCondition([] { return Unlocked("stackDecoupler") || Unlocked("fuelTankSmallFlat"); });

        TutorialPage* unlocked = Page("nodeUnlocked", "#autoLOC_318587", {Label(Loc("#autoLOC_318595")), Next("#autoLOC_318596")});
        OnEnter(unlocked, [this] { instructor.PlayEmote("anim_true_thumbUp"); });

        TutorialPage* where = Page("whereDoesIt", "#autoLOC_318608", {Label(Loc("#autoLOC_318615")), Next("#autoLOC_318616")});
        OnEnter(where, [this] { instructor.StopRepeatingEmote(); });

        TutorialPage* situations = Page("situations", "#autoLOC_318628", {Label(Loc("#autoLOC_318636", {tutorialControlColorString}))});
        OnEnter(situations, [this] { instructor.StopRepeatingEmote(); });
        // RDController's UIStatePanel state "archives": the shell tells which panel of R&D it shows (command 452)
        situations->SetAdvanceCondition([] {
            const TutorialEnvironment& env = TutorialEnvironment::Current();
            return env.rndArchivesShown && env.rndArchivesShown();
        });

        TutorialPage* archives = Page("scienceArchives", "#autoLOC_318654", {Label(Loc("#autoLOC_318678")), Next("#autoLOC_318679")});
        OnEnter(archives, [this] { instructor.PlayEmote("anim_idle_lookAround"); });

        TutorialPage* planets = Page("scienceArchivsPlanets", "#autoLOC_318711", {Label(Loc("#autoLOC_318719")), Next("#autoLOC_318720")});
        OnEnter(planets, [this] { instructor.PlayEmote("anim_idle_lookAround"); });

        TutorialPage* conclusion = Page("conclusion", "#autoLOC_318732",
                                        {Label(Loc("#autoLOC_318740", {tutorialHighlightColorString})), Button(Loc("#autoLOC_318741"), [this] {
                                             complete = true;
                                             CompleteTutorial();
                                         })});
        OnEnter(conclusion, [this] { instructor.PlayEmote("anim_true_thumbsUp"); });
        Tutorial->StartTutorial(stateName);
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialScience() { return std::make_unique<TutorialScience>(); }

}  // namespace ksp::tutorial
