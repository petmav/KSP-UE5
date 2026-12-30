// WP-57a: TutorialAscent.cs (training/B_goForOrbit.sfs).
#include <algorithm>

#include "tutorial_lessons.hpp"

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/log.hpp"
#include "ksp/curves/float_curve.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/save/game_parameters.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;

class TutorialAscent : public FlightLesson {
public:
    TutorialAscent() : FlightLesson("TutorialAscent") {}

private:
    FloatCurve velocityPitch, velocityAlt;
    std::unique_ptr<DirectionTarget> pitchTarget;
    Part* solidBooster = nullptr;
    ModuleEngines* engine = nullptr;
    std::shared_ptr<ManeuverNode> mNode;
    double nodeDvMag = 0.0;
    double srfVelMax = 0.0, pitchDesired = 0.0, altDesired = 0.0, margin = 0.0;
    bool checkAlt = false, offCourse = false, careOffCourse = true;
    TutorialPage* orbitPage = nullptr;

    bool HaveSolid() const { return Exists(solidBooster); }
    bool HaveEngine() const { return engine != nullptr && Exists(static_cast<PartModule*>(engine)); }

    // TutorialAscent.cs, UpdateDirectionTarget: the pitch program, and whether the ascent has gone off course
    void UpdateDirectionTarget() {
        Vessel* v = Av();
        if (v == nullptr) return;
        const float time = static_cast<float>(v->srfSpeed);
        srfVelMax = std::max(v->srfSpeed, srfVelMax);
        pitchDesired = velocityPitch.Evaluate(time);
        checkAlt = v->srfSpeed > 100.0 && pitchDesired < 85.0 && pitchDesired > 5.0 && v->altitude < 50000.0;
        altDesired = velocityAlt.Evaluate(time);
        margin = v->srfSpeed * 1.0;
        if (checkAlt) {
            const double num = 1.0 / margin;
            double num2 = v->altitude - altDesired;
            const double num3 = num2 * num;
            if (num3 < -1.0) {
                pitchDesired -= 3.0 * (num3 + 0.5);
                num2 = 0.0 - num2;
            } else if (num3 > 1.0) {
                pitchDesired -= 3.0 * (num3 - 0.5);
            }
            const Vector3d lhs = Vector3d::Exclude(v->upAxis, v->srf_velocity);
            if (num2 > 1000.0 * std::max(1.0, v->srfSpeed * 0.01) || v->srfSpeed + 50.0 < srfVelMax ||
                (lhs.sqrMagnitude() > 50.0 && Vector3d::Dot(lhs, v->east) < 0.95))
                offCourse = true;
        }
        pitchTarget->Point(*v, pitchDesired, 90.0);
    }

    static std::string N0(double value) { return career::FormatNumber(value, "N0"); }
    static std::string AltitudeText(const char* key) {
        Vessel* v = Av();
        if (v == nullptr) return std::string();
        return Loc(key, {N0(v->altitude), N0(v->orbit().ApA())});
    }

    TutorialPage* Page(const std::string& name, const char* titleKey, std::vector<TutorialItem> items, bool flying = false) {
        TutorialPage* p = NewPage(name, titleKey);
        p->dialog = TutorialDialog{p->name, std::move(items)};
        if (flying) OnFixedUpdate(p, [this] { UpdateDirectionTarget(); });
        Tutorial->AddPage(p);
        return p;
    }

    void Emote(TutorialPage* page, const char* emote) {
        OnEnter(page, [this, emote] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote(emote);
        });
    }

    TutorialItem Next(const char* key, std::function<bool()> enabled = {}) {
        return Button(Loc(key), [this] { Tutorial->GoToNextPage(); }, std::move(enabled));
    }

    static void CutThrottle() {
        if (Av()->ctrlState.mainThrottle > 0.0f) {
            Av()->ctrlState.mainThrottle = 0.0f;
            FlightInputHandler::SetNeutralControls();
        }
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        const ControlTypes cameras = ControlTypes::UI | ControlTypes::PAUSE | ControlTypes::CAMERAMODES | ControlTypes::CAMERACONTROLS;

        const ConfigNode* node = GetTutorialNode("GoForOrbit");
        if (node != nullptr && node->GetNode("velocityPitch") != nullptr && node->GetNode("velocityAlt") != nullptr) {
            velocityPitch.Load(*node->GetNode("velocityPitch"));
            velocityAlt.Load(*node->GetNode("velocityAlt"));
        } else {
            log::Error("[Tutorial]: Could not find config node for GoForOrbit tutorial!");
        }
        pitchTarget = std::make_unique<DirectionTarget>("pitchTarget", "#autoLOC_1900853");

        TutorialPage* welcome = Page("welcome", "#autoLOC_307856",
                                     {Label(Loc("#autoLOC_307865", {c, Key(GameSettings::PAUSE), hi, hi})), Next("#autoLOC_307866")});
        OnEnter(welcome, [cameras] { Lock(~cameras, "flightTutorial"); });

        TutorialPage* plan = Page("flightPlan", "#autoLOC_307880",
                                  {Label(Loc("#autoLOC_307889", {c, Key(GameSettings::THROTTLE_FULL)})),
                                   Next("#autoLOC_307890", [] { return Av() != nullptr && Av()->ctrlState.mainThrottle > 0.98f; })});
        OnEnter(plan, [this, cameras] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_smileA");
            Lock(~(cameras | ControlTypes::THROTTLE | ControlTypes::THROTTLE_CUT_MAX), "flightTutorial");
        });

        TutorialPage* ready = Page("readyToLaunch", "#autoLOC_307907",
                                   {Label(Loc("#autoLOC_307924", {c, Key(GameSettings::LAUNCH_STAGES), hi}))});
        OnEnter(ready, [this] {
            instructor.StopRepeatingEmote();
            HighLogic::CurrentGame()->Parameters->Flight.CanIVA = true;
            Unlock("flightTutorial");
            UpdateDirectionTarget();
            FlightGlobals::SetVesselTarget(pitchTarget.get(), true);
            Lock(ControlTypes::TARGETING, "TutTargeting");
            instructor.PlayEmote("anim_true_thumbUp");
        });
        ready->SetAdvanceCondition([] { return Av() != nullptr && Av()->situation == Vessel::Situations::FLYING; });

        TutorialPage* liftoff = Page("liftoff", "#autoLOC_307936", {Label(Loc("#autoLOC_307943"))}, true);
        Emote(liftoff, "anim_true_smileB");
        liftoff->SetAdvanceCondition([] { return Av() != nullptr && Av()->verticalSpeed >= 60.0; });

        TutorialPage* turn = Page("turnStart", "#autoLOC_307959", {Label(Loc("#autoLOC_307968"))}, true);
        OnEnter(turn, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
            solidBooster = FindPart(*Av(), {"solidBooster", "solidBooster.v2"});
        });
        turn->SetAdvanceCondition([this] { return !HaveSolid() || ResourceAmount(*solidBooster, "SolidFuel") < 50.0; });

        TutorialPage* near = Page("solidsNear", "#autoLOC_307984",
                                  {Label(Loc("#autoLOC_307991", {c, Key(GameSettings::LAUNCH_STAGES)}))}, true);
        Emote(near, "anim_true_nodB");
        near->SetAdvanceCondition([this] { return !HaveSolid() || ResourceAmount(*solidBooster, "SolidFuel") < 0.5; });

        TutorialPage* done = Page("solidsDone", "#autoLOC_308007",
                                  {Label(Loc("#autoLOC_308014", {c, Key(GameSettings::LAUNCH_STAGES)}))}, true);
        OnEnter(done, [this] { instructor.StopRepeatingEmote(); });
        done->SetAdvanceCondition([this] { return !HaveSolid() || solidBooster->vessel != Av(); });

        TutorialPage* gone = Page("solidsGone", "#autoLOC_308030", {Label(Loc("#autoLOC_308041"))}, true);
        OnEnter(gone, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
            if (Part* p = FindPart(*Av(), {"liquidEngine2", "liquidEngine2.v2"})) engine = Engine(p);
        });
        gone->SetAdvanceCondition([this] {
            return !HaveEngine() || engine->part == nullptr || static_cast<Part*>(engine->part)->vessel != Av() || engine->flameout() ||
                   engine->Get<float>("propellantReqMet") < 10.0f;
        });

        TutorialPage* lowerNear = Page("lowerNear", "#autoLOC_308057",
                                       {Label(Loc("#autoLOC_308064", {c, Key(GameSettings::LAUNCH_STAGES)}))}, true);
        Emote(lowerNear, "anim_true_thumbUp");
        lowerNear->SetAdvanceCondition([this] { return !HaveEngine() || static_cast<Part*>(engine->part)->vessel != Av(); });

        TutorialPage* lowerGone = Page("lowerGone", "#autoLOC_308080", {Label(Loc("#autoLOC_308091"))}, true);
        OnEnter(lowerGone, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
            engine = nullptr;
            if (Part* p = FindPart(*Av(), {"liquidEngine3", "liquidEngine3.v2"})) engine = Engine(p);
        });
        lowerGone->SetAdvanceCondition([this] { return !HaveEngine() || engine->EngineIgnited(); });

        TutorialPage* upperLit = Page("upperLit", "#autoLOC_308107",
                                      {Label(Loc("#autoLOC_308114", {c, Key(GameSettings::MAP_VIEW_TOGGLE)}))}, true);
        Emote(upperLit, "anim_true_thumbUp");
        upperLit->SetAdvanceCondition([] { return MapEnabled() || (Av() != nullptr && Av()->orbit().ApA() > 60000.0); });

        TutorialPage* navball = Page("openNavball", "#autoLOC_308162",
                                     {Label(Loc("#autoLOC_308139", {c, Key(GameSettings::NAVBALL_TOGGLE)})),
                                      LiveLabel([] { return AltitudeText("#autoLOC_308142"); }, true)},
                                     true);
        OnEnter(navball, [this] {
            instructor.StopRepeatingEmote();
            const TutorialEnvironment& env = TutorialEnvironment::Current();
            if (!MapEnabled() && env.enterMapView) env.enterMapView();
        });
        navball->SetAdvanceCondition([] {
            Vessel* v = Av();
            const TutorialEnvironment& env = TutorialEnvironment::Current();
            return v != nullptr && (v->orbit().ApA() > 80000.0 || v->altitude > 70000.0 || !env.navBallExpanded || env.navBallExpanded());
        });

        TutorialPage* seco = Page("seco", "#autoLOC_308130",
                                  {Label(Loc("#autoLOC_308169", {c, c, Key(GameSettings::THROTTLE_CUTOFF)})),
                                   LiveLabel([] { return AltitudeText("#autoLOC_308172"); }, true)},
                                  true);
        Emote(seco, "anim_true_thumbsUp");
        seco->SetAdvanceCondition([] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            const double apA = v->orbit().ApA();
            return apA > 80000.0 && (v->ctrlState.mainThrottle == 0.0f || apA > 81000.0);
        });

        TutorialPage* coast = Page("coast", "#autoLOC_308193", {LiveLabel([] { return AltitudeText("#autoLOC_308212"); })});
        OnEnter(coast, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_idle_lookAround");
            CutThrottle();
            Unlock("TutTargeting");
            FlightGlobals::SetVesselTarget(nullptr);
            careOffCourse = false;
        });
        coast->SetAdvanceCondition([] { return Av() != nullptr && Av()->altitude > 70000.0; });

        TutorialPage* out = Page("outOfAtmo", "#autoLOC_308226",
                                 {Label(Loc("#autoLOC_308241", {hi})), Button(Loc("#autoLOC_308242"),
                                                                              [] {
                                                                                  TimeWarp::fetch->Mode = TimeWarp::Modes::HIGH;
                                                                                  TimeWarp::SetRate(2, false);
                                                                              },
                                                                              [] { return TimeWarp::CurrentRate() == 1.0f; })});
        OnEnter(out, [this] {
            instructor.StopRepeatingEmote();
            const Orbit& orbit = Av()->orbit();
            const double ut = orbit.timeToAp + Planetarium::GetUniversalTime();
            const double speed = dotnet::Math::Sqrt(Planetarium::fetch->Home->gravParameter / orbit.ApR());
            nodeDvMag = Vector3d(0.0, 0.0, speed - orbit.getOrbitalVelocityAtUT(ut).magnitude()).magnitude();
            careOffCourse = false;
        });
        out->SetAdvanceCondition([this] {
            if (Av() != nullptr && Av()->orbit().timeToAp < std::max(90.0, nodeDvMag * 0.5)) {
                TimeWarp::SetRate(0, false);
                return true;
            }
            return false;
        });

        TutorialPage* nearAp = Page("nearAp", "#autoLOC_308271", {Label(Loc("#autoLOC_308288", {hi}))});
        OnEnter(nearAp, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_idle_sigh");
            Vessel& v = *Av();
            const Orbit& orbit = v.orbit();
            const double ut = orbit.timeToAp + Planetarium::GetUniversalTime();
            const double speed = dotnet::Math::Sqrt(Planetarium::fetch->Home->gravParameter / orbit.ApR());
            const Vector3d velocity = orbit.getOrbitalVelocityAtUT(ut);
            if (v.patchedConicSolver != nullptr) {
                mNode = v.patchedConicSolver->AddManeuverNode(ut);
                mNode->DeltaV = Vector3d(0.0, 0.0, speed - velocity.magnitude());
                v.patchedConicSolver->UpdateFlightPlan();
            }
            careOffCourse = false;
        });
        nearAp->SetAdvanceCondition([this] {
            Vessel* v = Av();
            return v != nullptr && mNode && v->orbit().timeToAp < mNode->DeltaV.magnitude() / v->specificAcceleration * 0.75;
        });

        TutorialPage* circularize = Page("circularize", "#autoLOC_308302",
                                         {Label(Loc("#autoLOC_308311")),
                                          Next("#autoLOC_308312", [] { return Av() != nullptr && Av()->orbit().PeA() > 75000.0; })});
        OnEnter(circularize, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
            careOffCourse = false;
        });
        circularize->SetAdvanceCondition([this] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            if (mNode && HaveEngine() && !engine->flameout() && engine->Get<float>("propellantReqMet") > 0.0f)
                return mNode->GetBurnVector(&v->orbit()).sqrMagnitude() <= 1.0;
            const double pe = v->orbit().PeA(), ap = v->orbit().ApA();
            return (pe >= v->altitude - 1000.0 && pe > 70000.0) || pe >= 85000.0 || (pe > 71000.0 && ap > 120000.0);
        });

        orbitPage = Page("inOrbit", "#autoLOC_308340", {Label(Loc("#autoLOC_308362")), Next("#autoLOC_308363")});
        OnEnter(orbitPage, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
            Vessel& v = *Av();
            instructor.PlayEmote("anim_true_thumbsUp");
            CutThrottle();
            if (v.patchedConicSolver != nullptr) {
                const std::vector<std::shared_ptr<ManeuverNode>> list = v.patchedConicSolver->maneuverNodes;
                for (const std::shared_ptr<ManeuverNode>& n : list) n->RemoveSelf();
            }
            careOffCourse = false;
        });

        TutorialPage* summary = Page("summary", "#autoLOC_308378",
                                     {Label(Loc("#autoLOC_308387", {hi, hi})), Button(Loc("#autoLOC_308388"), [this] { CompleteTutorial(); })});
        OnEnter(summary, [this] {
            instructor.StopRepeatingEmote();
            careOffCourse = false;
        });

        AddIvaBonusPage("#autoLOC_308406", Loc("#autoLOC_308418", {Key(GameSettings::CAMERA_NEXT), Key(GameSettings::CAMERA_MODE)}));

        TutorialPage* death = NewPage("deathBonusPage", "#autoLOC_308438");
        OnEnter(death, [this, death] {
            Unlock("TutTargeting");
            death->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
            instructor.PlayEmote("anim_false_disappointed");
        });
        SetDialog(death, {Label(Loc("#autoLOC_308451")), Button(Loc("#autoLOC_308452"), [this] { CloseTutorialWindow(); })});
        death->SetAdvanceCondition([] { return Av() != nullptr && Av()->state != Vessel::State::DEAD; });
        Tutorial->AddState(death);

        AddDockingBonusPage("#autoLOC_308470");

        TutorialPage* fail = NewPage("failBonusPage", "#autoLOC_308501");
        OnEnter(fail, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_false_disappointed");
            Unlock("TutTargeting");
        });
        SetDialog(fail, {Label(Loc("#autoLOC_308512")), Button(Loc("#autoLOC_308513"), [this] { CloseTutorialWindow(); })});
        fail->onAdvanceConditionMet.GoToStateOnEvent = orbitPage;
        fail->SetAdvanceCondition([this] {
            if (Av() == nullptr || Av()->situation != Vessel::Situations::ORBITING) return false;
            DismissDisplay();
            careOffCourse = false;
            return true;
        });
        Tutorial->AddState(fail);

        AddIvaEvent();
        KFSMEvent* died = NewEvent("Vessel Died");
        died->GoToStateOnEvent = death;
        died->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return Dead(); });
        Tutorial->AddEventExcluding(died, {death});
        AddDockingEvent();
        KFSMEvent* off = NewEvent("Found IVA Mode");
        off->GoToStateOnEvent = fail;
        off->OnCheckCondition = KFSMEventCondition::Lambda(this, [this](KFSMState*) { return offCourse && careOffCourse; });
        Tutorial->AddEventExcluding(off, {death, fail});
        Tutorial->StartTutorial(welcome);
    }

    // TutorialAscent.cs, OnOnDestroy
    void OnOnDestroy() override {
        if (Game* g = HighLogic::CurrentGame()) g->Parameters->Flight.CanEVA = true;
        Unlock("flightTutorial");
        Unlock("TutTargeting");
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialAscent() { return std::make_unique<TutorialAscent>(); }

}  // namespace ksp::tutorial
