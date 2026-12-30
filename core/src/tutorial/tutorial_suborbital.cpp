// WP-57a: TutorialFlightSuborbital.cs (training/B_fsuborbital.sfs).
#include "tutorial_lessons.hpp"

#include "ksp/core/log.hpp"
#include "ksp/curves/float_curve.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/dotnet/number.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;

class TutorialFlightSuborbital : public FlightLesson {
public:
    TutorialFlightSuborbital() : FlightLesson("TutorialFlightSuborbital") {}

private:
    FloatCurve velocityPitch;
    std::unique_ptr<DirectionTarget> pitchTarget;
    bool willClearAtmo = false;
    ModuleParachute* chute = nullptr;

    bool HaveChute() const { return chute != nullptr && Exists(static_cast<PartModule*>(chute)); }

    // TutorialFlightSuborbital.cs, UpdateDirectionTarget
    void UpdateDirectionTarget() {
        Vessel* v = Av();
        if (v == nullptr) return;
        pitchTarget->Point(*v, velocityPitch.Evaluate(static_cast<float>(v->srfSpeed)), 90.0);
    }

    TutorialPage* Page(const std::string& name, const char* titleKey, const std::string& text) {
        TutorialPage* p = NewPage(name, titleKey);
        SetDialog(p, {Label(text)});
        Tutorial->AddPage(p);
        return p;
    }

    TutorialPage* NextPage(const std::string& name, const char* titleKey, const std::string& text, const char* buttonKey,
                           std::function<bool()> enabled = {}) {
        TutorialPage* p = NewPage(name, titleKey);
        SetDialog(p, {Label(text), Button(Loc(buttonKey), [this] { Tutorial->GoToNextPage(); }, std::move(enabled))});
        Tutorial->AddPage(p);
        return p;
    }

    bool Burnout() const {
        Vessel* v = Av();
        if (v == nullptr) return false;
        ModuleEngines* engine = Engine(FindPartFromEnd(*v, {"liquidEngine2"}));
        return engine == nullptr ? true : engine->flameout();
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        const ControlTypes cameras = ControlTypes::UI | ControlTypes::PAUSE | ControlTypes::CAMERAMODES | ControlTypes::CAMERACONTROLS;

        const ConfigNode* node = GetTutorialNode("FlightSuborbital");
        if (node != nullptr && node->GetNode("velocityPitch") != nullptr)
            velocityPitch.Load(*node->GetNode("velocityPitch"));
        else
            log::Error("[Tutorial]: Could not find config node for FlightSuborbital tutorial!");
        pitchTarget = std::make_unique<DirectionTarget>("pitchTarget", "#autoLOC_1900853");

        TutorialPage* welcome = NextPage("welcome", "#autoLOC_315017", Loc("#autoLOC_315026", {c, Key(GameSettings::PAUSE)}), "#autoLOC_315027");
        OnEnter(welcome, [cameras] { Lock(~(cameras | ControlTypes::TARGETING), "flightTutorial"); });

        TutorialPage* plan = NextPage("flightPlan", "#autoLOC_315041", Loc("#autoLOC_315054"), "#autoLOC_315055");
        OnEnter(plan, [this] {
            instructor.StopRepeatingEmote();
            UpdateDirectionTarget();
            FlightGlobals::SetVesselTarget(pitchTarget.get());
            Lock(ControlTypes::TARGETING, "TutTargeting");
        });

        TutorialPage* throttle = NextPage("throttle", "#autoLOC_315069",
                                          Loc("#autoLOC_315079", {c, Key(GameSettings::THROTTLE_UP), c, Key(GameSettings::THROTTLE_DOWN), c,
                                                                  Key(GameSettings::THROTTLE_FULL), c, Key(GameSettings::THROTTLE_CUTOFF)}),
                                          "#autoLOC_315080");
        OnEnter(throttle, [this, cameras] {
            instructor.StopRepeatingEmote();
            Lock(~(cameras | ControlTypes::THROTTLE | ControlTypes::THROTTLE_CUT_MAX), "flightTutorial");
        });

        TutorialPage* sas = NextPage("SAS", "#autoLOC_315094",
                                     Loc("#autoLOC_315103", {c, Key(GameSettings::SAS_HOLD), c, Key(GameSettings::SAS_TOGGLE)}), "#autoLOC_315104");
        OnEnter(sas, [this, cameras] {
            instructor.StopRepeatingEmote();
            Lock(~(cameras | ControlTypes::SAS), "flightTutorial");
        });

        TutorialPage* prep = NextPage("prepForLaunch", "#autoLOC_315118",
                                      Loc("#autoLOC_315125", {hi, c, Key(GameSettings::SAS_TOGGLE)}), "#autoLOC_315126", [] {
                                          Vessel* v = Av();
                                          return v != nullptr && v->ctrlState.mainThrottle >= 0.62f && v->ctrlState.mainThrottle <= 0.75f &&
                                                 v->ActionGroups()[KSPActionGroup::SAS];
                                      });
        OnEnter(prep, [cameras] {
            Lock(~(cameras | ControlTypes::THROTTLE | ControlTypes::SAS | ControlTypes::THROTTLE_CUT_MAX), "flightTutorial");
        });

        TutorialPage* warning = NextPage("readingwarning", "#autoLOC_315144", Loc("#autoLOC_315153", {hi, c, Key(GameSettings::PAUSE)}),
                                         "#autoLOC_315154");
        OnEnter(warning, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
        });

        TutorialPage* ready = Page("readyToLaunch", "#autoLOC_315168",
                                   Loc("#autoLOC_315190", {c, Key(GameSettings::PAUSE), hi, c, Key(GameSettings::LAUNCH_STAGES)}));
        OnEnter(ready, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
            Unlock("flightTutorial");
            chute = nullptr;
            if (Part* p = FindPartFromEnd(*Av(), {"parachuteSingle"})) chute = lesson::Chute(p);
        });
        ready->SetAdvanceCondition([] { return Av() != nullptr && Av()->situation == Vessel::Situations::FLYING; });

        TutorialPage* pitchWait = Page("pitchProgramWait", "#autoLOC_315202", Loc("#autoLOC_315210"));
        OnEnter(pitchWait, [this] { instructor.StopRepeatingEmote(); });
        pitchWait->SetAdvanceCondition([] { return Av() != nullptr && Av()->srfSpeed >= 49.0; });
        OnFixedUpdate(pitchWait, [this] { UpdateDirectionTarget(); });

        TutorialPage* program1 = Page("pitchProgram1", "#autoLOC_315227", Loc("#autoLOC_315235"));
        TutorialPage* holdMid = Page("holdMid", "#autoLOC_315260", Loc("#autoLOC_315268"));
        TutorialPage* program2 = Page("pitchProgram2", "#autoLOC_315286", Loc("#autoLOC_315294"));
        TutorialPage* steady = Page("holdSteady", "#autoLOC_315313", Loc("#autoLOC_315321"));
        TutorialPage* steady2 = Page("holdSteady2", "#autoLOC_315358", Loc("#autoLOC_315366"));

        OnEnter(program1, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
        });
        program1->SetAdvanceCondition([this, program1, program2] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            if (v->srfSpeed >= 230.0) {
                program1->onAdvanceConditionMet.GoToStateOnEvent = program2;
                return true;
            }
            return v->srfSpeed >= 150.0 && Aligned(*v, *pitchTarget, 0.9994f);
        });
        OnFixedUpdate(program1, [this] { UpdateDirectionTarget(); });

        OnEnter(holdMid, [this] { instructor.StopRepeatingEmote(); });
        holdMid->SetAdvanceCondition([] { return Av() != nullptr && Av()->srfSpeed >= 249.0; });
        OnFixedUpdate(holdMid, [this] { UpdateDirectionTarget(); });

        OnEnter(program2, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
        });
        program2->SetAdvanceCondition([this] {
            Vessel* v = Av();
            return v != nullptr && (v->srfSpeed >= 550.0 || (v->srfSpeed >= 400.0 && Aligned(*v, *pitchTarget, 0.9994f)));
        });
        OnFixedUpdate(program2, [this] { UpdateDirectionTarget(); });

        OnEnter(steady, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodA");
        });
        steady->SetAdvanceCondition([this] { return (Av() != nullptr && Av()->ctrlState.mainThrottle >= 0.99f) || Burnout(); });
        OnFixedUpdate(steady, [this] { UpdateDirectionTarget(); });

        OnEnter(steady2, [this] { instructor.StopRepeatingEmote(); });
        steady2->SetAdvanceCondition([this] { return Burnout(); });
        OnFixedUpdate(steady2, [this] { UpdateDirectionTarget(); });

        TutorialPage* burnout = NewPage("burnout", "#autoLOC_315403");
        OnEnter(burnout, [this] {
            instructor.StopRepeatingEmote();
            if (Av()->orbit().ApA() >= 78000.0) {
                willClearAtmo = true;
                instructor.PlayEmote("anim_true_thumbsUp");
            } else {
                instructor.PlayEmote("anim_false_disappointed");
            }
        });
        SetDialog(burnout, {LiveLabel([this, hi, c] {
                                Vessel* v = Av();
                                if (willClearAtmo)
                                    return Loc("#autoLOC_315422",
                                               {hi, c, Key(GameSettings::PAUSE), c, Key(GameSettings::MAP_VIEW_TOGGLE)});
                                return Loc("#autoLOC_315424", {(v != nullptr && v->orbit().ApA() > 70000.0) ? std::string() : Loc("#autoLOC_5030003"), c,
                                                               Key(GameSettings::PAUSE), hi});
                            }),
                            Button(Loc("#autoLOC_315426"), [this] { Tutorial->GoToNextPage(); }, [this] { return willClearAtmo; })});
        burnout->SetAdvanceCondition([this] { return Av() != nullptr && Av()->altitude > 50000.0 && willClearAtmo; });
        auto prograde = [this] {
            if (Vessel* v = Av()) pitchTarget->Point(v->srf_vel_direction);
        };
        OnFixedUpdate(burnout, prograde);
        Tutorial->AddPage(burnout);

        TutorialPage* coast = Page("coast", "#autoLOC_315452", Loc("#autoLOC_315460"));
        OnEnter(coast, [this] { instructor.StopRepeatingEmote(); });
        coast->SetAdvanceCondition([] { return Av() != nullptr && Av()->altitude > 70000.0; });
        OnFixedUpdate(coast, prograde);

        TutorialPage* science = Page("science", "#autoLOC_315477", Loc("#autoLOC_315485"));
        OnEnter(science, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_idle_wonder");
        });
        science->SetAdvanceCondition([] { return Av() != nullptr && Av()->verticalSpeed < -1.0; });
        OnFixedUpdate(science, prograde);

        auto west = [this] {
            if (Vessel* v = Av()) pitchTarget->Point(*v, 70.0, 270.0);
        };
        TutorialPage* reorient = Page("reorient", "#autoLOC_315502", Loc("#autoLOC_315512", {hi, c, Key(GameSettings::PAUSE)}));
        OnEnter(reorient, [this, west] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_smileB");
            west();
        });
        reorient->SetAdvanceCondition([this] {
            Vessel* v = Av();
            return v != nullptr && (v->altitude < 75000.0 || Aligned(*v, *pitchTarget, 0.9994f));
        });
        OnFixedUpdate(reorient, west);

        TutorialPage* stabilize = Page("stabilize", "#autoLOC_315531", Loc("#autoLOC_315539"));
        OnEnter(stabilize, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
        });
        stabilize->SetAdvanceCondition([this] {
            Vessel* v = Av();
            return v != nullptr && ((v->altitude < 75000.0 && Aligned(*v, *pitchTarget, 0.9994f) && !(v->angularVelocity.sqrMagnitude() >= 0.0001f)) ||
                                    v->altitude < 72000.0);
        });
        OnFixedUpdate(stabilize, west);

        TutorialPage* decouple = Page("decouple", "#autoLOC_315558", Loc("#autoLOC_315568"));
        OnEnter(decouple, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_smileA");
            Unlock("TutTargeting");
            FlightGlobals::SetVesselTarget(nullptr);
        });
        decouple->SetAdvanceCondition([] { return StageManager::CurrentStage() <= 1; });

        TutorialPage* sasOff = Page("sasOff", "#autoLOC_315581", Loc("#autoLOC_315591"));
        OnEnter(sasOff, [this] {
            instructor.StopRepeatingEmote();
            Unlock("TutTargeting");
            FlightGlobals::SetVesselTarget(nullptr);
        });
        sasOff->SetAdvanceCondition([] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            if (!v->ActionGroups()[KSPActionGroup::SAS] && v->altitude < 70000.0) return true;
            if (v->altitude < 68000.0) {
                v->ActionGroups().SetGroup(KSPActionGroup::SAS, false);
                return true;
            }
            return false;
        });

        TutorialPage* reentry = Page("reentry", "#autoLOC_315613",
                                     Loc("#autoLOC_315621", {hi, c, Key(GameSettings::PAUSE), c, Key(GameSettings::LAUNCH_STAGES)}));
        OnEnter(reentry, [this] { instructor.StopRepeatingEmote(); });
        reentry->SetAdvanceCondition([this] { return HaveChute() && chute->deploymentState != ModuleParachute::deploymentStates::STOWED; });

        TutorialPage* chuteWait = Page("chuteWait", "#autoLOC_315636", Loc("#autoLOC_315644", {hi, c, Key(GameSettings::PAUSE)}));
        OnEnter(chuteWait, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
        });
        chuteWait->SetAdvanceCondition([this] { return HaveChute() && chute->deploymentState != ModuleParachute::deploymentStates::ACTIVE; });

        TutorialPage* deployed = Page("chuteDeployed", "#autoLOC_315659", Loc("#autoLOC_315668"));
        OnEnter(deployed, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodA");
        });
        deployed->SetAdvanceCondition([] {
            Vessel* v = Av();
            return v != nullptr && (v->state == Vessel::State::DEAD || v->situation == Vessel::Situations::LANDED ||
                                    v->situation == Vessel::Situations::SPLASHED);
        });

        TutorialPage* splash = NewPage("splashdown", "#autoLOC_315681");
        OnEnter(splash, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
        });
        SetDialog(splash, {Label(Loc("#autoLOC_315689")), Button(Loc("#autoLOC_315690"), [this] { CompleteTutorial(); })});
        Tutorial->AddPage(splash);

        AddIvaBonusPage("#autoLOC_315708",
                        Loc("#autoLOC_315720", {c, Key(GameSettings::CAMERA_NEXT), c, Key(GameSettings::CAMERA_MODE)}));

        TutorialPage* death = NewPage("deathBonusPage", "#autoLOC_315740");
        OnEnter(death, [this, death] {
            Lock(ControlTypes::STAGING, "flightTutorial");
            death->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
            instructor.PlayEmote("anim_false_disappointed");
        });
        SetDialog(death, {Label(Loc("#autoLOC_315749")), Button(Loc("#autoLOC_315750"), [this] { CloseTutorialWindow(); })});
        death->dialog->name = splash->name;  // the C# names this dialog after `page`, the last page built before it
        death->SetAdvanceCondition([] { return Av() != nullptr && Av()->state != Vessel::State::DEAD; });
        Tutorial->AddState(death);

        TutorialPage* burn = NewPage("chuteBurnBonusPage", "#autoLOC_315766");
        burn->onAdvanceConditionMet.GoToStateOnEvent = death;
        OnEnter(burn, [this, burn, death] {
            Lock(ControlTypes::STAGING, "flightTutorial");
            burn->onAdvanceConditionMet.GoToStateOnEvent = death;
            instructor.PlayEmote("anim_false_disappointed");
        });
        SetDialog(burn, {Label(Loc("#autoLOC_315776"))});
        burn->SetAdvanceCondition([this] {
            if (!Dead()) return false;
            DismissDisplay();
            return true;
        });
        Tutorial->AddState(burn);

        AddDockingBonusPage("#autoLOC_315795");

        TutorialPage* flipOut = NewPage("flipOutPage", "#autoLOC_315826");
        OnEnter(flipOut, [this, flipOut] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_false_disappointed");
            flipOut->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
        });
        SetDialog(flipOut, {Label(Loc("#autoLOC_315836", {c, Key(GameSettings::PAUSE)}))});
        flipOut->SetAdvanceCondition([this] {
            Vessel* v = Av();
            return v != nullptr && (Vector3f::Dot(v->ReferenceTransform().up(), v->srf_vel_direction.ToVector3f()) >= 0.98f ||
                                    !(Vector3f::Dot(v->ReferenceTransform().up(), pitchTarget->direction.normalized().ToVector3f()) < 0.98f));
        });
        Tutorial->AddState(flipOut);

        AddIvaEvent();
        KFSMEvent* died = NewEvent("Died");
        died->GoToStateOnEvent = death;
        died->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return Dead(); });
        Tutorial->AddEventExcluding(died, {death, burn});

        KFSMEvent* chuteBurn = NewEvent("ChuteBurn");
        chuteBurn->GoToStateOnEvent = burn;
        chuteBurn->OnCheckCondition = KFSMEventCondition::Lambda(this, [this](KFSMState*) {
            Vessel* v = Av();
            if (v == nullptr || v->state == Vessel::State::DEAD) return false;
            return v->situation == Vessel::Situations::FLYING && v->srfSpeed >= 100.0 && HaveChute() &&
                   chute->deploymentState == ModuleParachute::deploymentStates::CUT;
        });
        Tutorial->AddEventExcluding(chuteBurn, {burn, death});
        AddDockingEvent();

        KFSMEvent* flipped = NewEvent("onFlipOut");
        flipped->GoToStateOnEvent = flipOut;
        flipped->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) {
            Vessel* v = Av();
            return v != nullptr && Vector3f::Dot(v->ReferenceTransform().up(), v->srf_vel_direction.ToVector3f()) < 0.8f;
        });
        Tutorial->AddEvent(flipped, {program1, holdMid, program2, steady, steady2});
        Tutorial->StartTutorial(welcome);
    }

    // TutorialFlightSuborbital.cs, OnOnDestroy
    void OnOnDestroy() override {
        if (Game* g = HighLogic::CurrentGame()) g->Parameters->Flight.CanEVA = true;
        Unlock("TutTargeting");
        Unlock("flightTutorial");
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialFlightSuborbital() { return std::make_unique<TutorialFlightSuborbital>(); }

}  // namespace ksp::tutorial
