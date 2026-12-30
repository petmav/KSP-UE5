// WP-57a: TutorialFlightBasics.cs (training/B_flightBasics.sfs). The pages, their texts and conditions in KSP's order; a page's
// `windowTitle`, `OnEnter` and widgets are those of the C# block that builds it.
#include "tutorial_lessons.hpp"

#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;

class TutorialFlightBasics : public FlightLesson {
public:
    TutorialFlightBasics() : FlightLesson("TutorialFlightBasics") {}

private:
    Part* srbPart = nullptr;
    Part* chutePart = nullptr;
    ModuleEngines* srb = nullptr;
    ModuleParachute* chute = nullptr;
    bool deadPage = false;

    bool HaveSrb() const { return srb != nullptr && Exists(static_cast<PartModule*>(srb)); }
    bool HaveChute() const { return chute != nullptr && Exists(static_cast<PartModule*>(chute)); }

    // a page with the single "next" button every briefing page has
    TutorialPage* Briefing(const std::string& name, const char* titleKey, std::vector<TutorialItem> items, const char* buttonKey) {
        TutorialPage* p = NewPage(name, titleKey);
        items.push_back(Button(Loc(buttonKey), [this] { Tutorial->GoToNextPage(); }));
        p->dialog = TutorialDialog{p->name, std::move(items)};
        Tutorial->AddPage(p);
        return p;
    }

    TutorialPage* Waiting(const std::string& name, const char* titleKey, const std::string& text) {
        TutorialPage* p = NewPage(name, titleKey);
        SetDialog(p, {Label(text)});
        return p;
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        const ControlTypes cameras = ControlTypes::UI | ControlTypes::PAUSE | ControlTypes::CAMERAMODES | ControlTypes::CAMERACONTROLS;

        TutorialPage* welcome =
            Briefing("welcome", "#autoLOC_314461", {Label(Loc("#autoLOC_314470", {Loc(instructor.CharacterName), hi}))}, "#autoLOC_314471");
        OnEnter(welcome, [this, cameras] {
            Lock(~cameras, "flightTutorial");
            instructor.StopRepeatingEmote();
        });

        TutorialPage* basic = Briefing("basic controls", "#autoLOC_314482", {Label(Loc("#autoLOC_314489"))}, "#autoLOC_314490");
        OnEnter(basic, [this] { instructor.PlayEmote("anim_idle_sigh"); });

        TutorialItem diagram = Image("Squad/Tutorials/YPRDiagram", 256.0f, 256.0f);
        TutorialPage* pitch = Briefing("yprdiag", "#autoLOC_314502",
                                       {Label(Loc("#autoLOC_314509")), diagram, Label(Loc("#autoLOC_314511"))}, "#autoLOC_314512");
        OnEnter(pitch, [cameras] { Lock(~cameras, "flightTutorial"); });

        TutorialPage* pyr = Briefing("PYRsummary", "#autoLOC_314523",
                                     {Label(Loc("#autoLOC_314532",
                                                {c, Key(GameSettings::PITCH_UP), c, Key(GameSettings::PITCH_DOWN), c, Key(GameSettings::YAW_LEFT), c,
                                                 Key(GameSettings::YAW_RIGHT), c, Key(GameSettings::ROLL_LEFT), c, Key(GameSettings::ROLL_RIGHT)}))},
                                     "#autoLOC_314533");
        OnEnter(pyr, [this, cameras] {
            Lock(~(cameras | ControlTypes::PITCH | ControlTypes::ROLL | ControlTypes::YAW), "flightTutorial");
            instructor.PlayEmote("anim_true_nodA");
        });

        TutorialPage* summary = Briefing("basicControlsSummary", "#autoLOC_314544", {Label(Loc("#autoLOC_314551"))}, "#autoLOC_314552");
        OnEnter(summary, [cameras] {
            Lock(~(cameras | ControlTypes::PITCH | ControlTypes::ROLL | ControlTypes::YAW | ControlTypes::THROTTLE | ControlTypes::THROTTLE_CUT_MAX),
                 "flightTutorial");
        });

        TutorialPage* staging = Briefing("staging", "#autoLOC_314563", {Label(Loc("#autoLOC_314570", {c, Key(GameSettings::LAUNCH_STAGES)}))},
                                         "#autoLOC_314571");
        OnEnter(staging, [this] { instructor.PlayEmote("anim_true_nodB"); });

        Briefing("navball", "#autoLOC_314582", {Label(Loc("#autoLOC_314589"))}, "#autoLOC_314590");

        TutorialPage* altimeter = Briefing("altimeter", "#autoLOC_314601", {Label(Loc("#autoLOC_314608"))}, "#autoLOC_314609");
        OnEnter(altimeter, [this] { instructor.PlayEmote("anim_idle_lookAround"); });

        TutorialItem chuteDiagram = Image("Squad/Tutorials/ChuteColors", 192.0f, 32.0f);
        Briefing("chuteColors", "#autoLOC_314620", {Label(Loc("#autoLOC_314627")), chuteDiagram, Label(Loc("#autoLOC_314629"))}, "#autoLOC_314630");

        TutorialPage* ready = Waiting("readyToLaunch", "#autoLOC_314642",
                                      Loc("#autoLOC_314660", {c, Key(GameSettings::PAUSE), hi, c, Key(GameSettings::LAUNCH_STAGES)}));
        OnEnter(ready, [this] {
            Lock(ControlTypes::STAGING, "flightTutorial");
            HighLogic::CurrentGame()->Parameters->Flight.CanIVA = true;
            instructor.PlayEmote("anim_true_thumbsUp");
            if (Av()->ctrlState.killRot) {
                Av()->ctrlState.killRot = false;
                Av()->ActionGroups().ToggleGroup(KSPActionGroup::SAS);
            }
            Av()->ActionGroups().SetGroup(KSPActionGroup::SAS, false);
            Unlock("flightTutorial");
            Lock(ControlTypes::SAS, "onFlightTutorial");
        });
        ready->SetAdvanceCondition([] { return Av() != nullptr && Av()->situation == Vessel::Situations::FLYING; });
        Tutorial->AddPage(ready);

        TutorialPage* launched =
            Waiting("shipLaunched", "#autoLOC_314671", Loc("#autoLOC_314692", {c, Key(GameSettings::PAUSE), hi}));
        OnEnter(launched, [this] {
            Vessel& v = *Av();
            for (size_t count = v.parts.size(); count-- > 0;) {
                Part* part = v.parts[count];
                if (part->partInfo->name.find("solidBooster") != std::string::npos) {
                    srbPart = part;
                    srb = Engine(part);
                }
                if (part->partInfo->name == "parachuteSingle") {
                    chutePart = part;
                    chute = lesson::Chute(part);
                }
            }
            instructor.PlayEmote("anim_true_thumbsUp");
        });
        launched->SetAdvanceCondition([this] {
            Vessel* v = Av();
            if (!HaveSrb() || !HaveChute()) return true;
            return (v != nullptr && v->verticalSpeed < 10.0 && srb->flameout() && srb->EngineIgnited() && srb->Get<float>("propellantReqMet") < 1.0f &&
                    v->missionTime > 5.0) ||
                   chute->deploymentState == ModuleParachute::deploymentStates::DEPLOYED ||
                   chute->deploymentState == ModuleParachute::deploymentStates::SEMIDEPLOYED;
        });
        Tutorial->AddPage(launched);

        TutorialPage* readyChute = Waiting("readyChute", "#autoLOC_314708", Loc("#autoLOC_314715"));
        OnEnter(readyChute, [this] { instructor.PlayEmote("anim_idle_lookAround"); });
        readyChute->SetAdvanceCondition([this] { return !HaveChute() || chute->deploymentState != ModuleParachute::deploymentStates::STOWED; });
        Tutorial->AddPage(readyChute);

        TutorialPage* wait = Waiting("waitToSlow", "#autoLOC_314727", Loc("#autoLOC_314734"));
        OnEnter(wait, [this] { instructor.PlayEmote("anim_idle_lookAround"); });
        wait->SetAdvanceCondition([this] {
            return !HaveChute() || (chute->deploymentState != ModuleParachute::deploymentStates::STOWED &&
                                    chute->deploymentState != ModuleParachute::deploymentStates::ACTIVE);
        });
        Tutorial->AddPage(wait);

        TutorialPage* coast = Waiting("coastDown", "#autoLOC_314746", Loc("#autoLOC_314754"));
        OnEnter(coast, [this] { instructor.PlayEmote("anim_true_thumbsUp"); });
        coast->SetAdvanceCondition([] {
            return Av() != nullptr && (Av()->situation == Vessel::Situations::LANDED || Av()->situation == Vessel::Situations::SPLASHED);
        });
        Tutorial->AddPage(coast);

        TutorialPage* landed = NewPage("landed", "#autoLOC_314766");
        OnEnter(landed, [this] {
            instructor.PlayEmote("anim_true_thumbUp");
            HighLogic::CurrentGame()->Parameters->Flight.CanEVA = true;
        });
        SetDialog(landed, {Label(Loc("#autoLOC_314775", {c, Key(GameSettings::PAUSE), hi})),
                           Button(Loc("#autoLOC_314776"), [this] { CompleteTutorial(); })});
        Tutorial->AddPage(landed);

        AddIvaBonusPage("#autoLOC_314788",
                        Loc("#autoLOC_314800", {c, Key(GameSettings::CAMERA_NEXT), c, Key(GameSettings::CAMERA_MODE)}));

        TutorialPage* death = NewPage("deathBonusPage", "#autoLOC_314820");
        OnEnter(death, [this, death] {
            Lock(ControlTypes::STAGING, "flightTutorial");
            death->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
            instructor.PlayEmote("anim_false_disappointed");
            deadPage = true;
        });
        SetDialog(death, {Label(Loc("#autoLOC_314830")), Button(Loc("#autoLOC_314831"), [this] { CloseTutorialWindow(); })});
        death->SetAdvanceCondition([] { return Av() != nullptr && Av()->state != Vessel::State::DEAD; });
        Tutorial->AddState(death);

        TutorialPage* burn = NewPage("chuteBurnBonusPage", "#autoLOC_314847");
        burn->onAdvanceConditionMet.GoToStateOnEvent = death;
        OnEnter(burn, [this, burn, death] {
            Lock(ControlTypes::STAGING, "flightTutorial");
            burn->onAdvanceConditionMet.GoToStateOnEvent = death;
            instructor.PlayEmote("anim_false_disappointed");
        });
        SetDialog(burn, {Label(Loc("#autoLOC_314857"))});
        burn->SetAdvanceCondition([this] {
            if (!Dead()) return false;
            DismissDisplay();
            return true;
        });
        Tutorial->AddState(burn);

        AddDockingBonusPage("#autoLOC_314876");
        AddIvaEvent();

        KFSMEvent* died = NewEvent("Died");
        died->GoToStateOnEvent = death;
        died->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return Dead(); });
        Tutorial->AddEventExcluding(died, {death, burn});

        KFSMEvent* chuteBurn = NewEvent("ChuteBurn");
        chuteBurn->GoToStateOnEvent = burn;
        chuteBurn->OnCheckCondition = KFSMEventCondition::Lambda(this, [this](KFSMState*) {
            Vessel* v = Av();
            if (deadPage || v == nullptr || v->state == Vessel::State::DEAD) return false;
            if (v->situation != Vessel::Situations::FLYING || !(v->srfSpeed >= 100.0)) return false;
            Part* p = FindPartFromEnd(*v, {"parachuteSingle"});
            ModuleParachute* found = lesson::Chute(p);
            return found != nullptr && found->deploymentState == ModuleParachute::deploymentStates::CUT;
        });
        Tutorial->AddEventExcluding(chuteBurn, {burn, death});

        AddDockingEvent();
        Tutorial->StartTutorial(welcome);
    }

    // TutorialFlightBasics.cs, OnOnDestroy
    void OnOnDestroy() override {
        if (Game* g = HighLogic::CurrentGame()) g->Parameters->Flight.CanEVA = true;
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialFlightBasics() { return std::make_unique<TutorialFlightBasics>(); }

}  // namespace ksp::tutorial
