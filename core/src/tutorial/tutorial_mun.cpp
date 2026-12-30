// WP-57b: TutorialMunFlight1.cs (training/E_MunFlight1.sfs), TutorialMunDescent.cs (F_MunFlight2.sfs), TutorialFromMun.cs
// (F_MunFlight3.sfs).
#include <algorithm>

#include "tutorial_lessons.hpp"

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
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

std::string Fmt(double v, const char* format) { return career::FormatNumber(v, format); }

bool BodyIs(const Orbit* o, const char* name) { return o != nullptr && o->referenceBody != nullptr && o->referenceBody->bodyName == name; }
bool Home(const Orbit* o) { return o != nullptr && o->referenceBody != nullptr && o->referenceBody->isHomeWorld; }
bool ReturnPeriapsis(const Orbit* o) { return Home(o) && o->PeA() >= 5000.0 && o->PeA() <= 32000.0; }

void EnterMap() {
    const TutorialEnvironment& env = TutorialEnvironment::Current();
    if (!MapEnabled() && env.enterMapView) env.enterMapView();
}

std::vector<std::shared_ptr<ManeuverNode>> Nodes(Vessel* v) {
    if (v == nullptr || v->patchedConicSolver == nullptr) return {};
    return v->patchedConicSolver->maneuverNodes;
}

// =================================================================================================================================
class TutorialMunFlight1 : public PagedLesson {
public:
    TutorialMunFlight1() : PagedLesson("TutorialMunFlight1") {}

private:
    static constexpr const char* kLock = "munflight1lock";
    std::string stateName = "welcome";  // [KSPField(isPersistant = true)] StateName
    std::shared_ptr<ManeuverNode> mNode;

    void OnAssetSetup() override { instructorPrefabName = "Instructor_Gene"; }
    void OnOnDestroy() override { Unlock(kLock); }

    void OnLoad(ConfigNode& node) override {
        if (node.HasValue("StateName")) stateName = *node.GetValue("StateName");
    }
    void OnSave(ConfigNode& node) override { node.AddValue("StateName", stateName); }

    // the node search of maneuver2 and maneuversuccess: the last future node whose patches reach the Mun
    bool FindMunNode() {
        const std::vector<std::shared_ptr<ManeuverNode>> list = Nodes(Av());
        for (std::size_t i = list.size(); i-- > 0;) {
            mNode = list[i];
            if (mNode->UT < Planetarium::GetUniversalTime()) continue;
            const Orbit* next = mNode->nextPatch.get();
            if (BodyIs(mNode->patch.get(), "Mun") || BodyIs(next, "Mun") || (next != nullptr && BodyIs(next->nextPatch, "Mun"))) return true;
        }
        return false;
    }

    static bool InMunSoi() { return Av() != nullptr && BodyIs(&Av()->orbit(), "Mun"); }

    // the OnEnter that all the middle pages share
    void Enter(TutorialPage* page, const char* emote, ControlTypes locks, const char* state = nullptr, bool stopWarp = false) {
        OnEnter(page, [this, emote, locks, state, stopWarp] {
            instructor.StopRepeatingEmote();
            if (*emote != '\0') instructor.PlayEmote(emote);
            if (stopWarp) TimeWarp::SetRate(0, false);
            if (state != nullptr) stateName = state;
            Lock(locks, kLock);
        });
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        const ControlTypes noFlying = ControlTypes::THROTTLE | ControlTypes::STAGING | ControlTypes::TIMEWARP | ControlTypes::THROTTLE_CUT_MAX;

        TutorialPage* welcome = Page("welcome", "#autoLOC_317041", {Label(Loc("#autoLOC_317049", {hi})), Next("#autoLOC_317050")});
        Enter(welcome, "", ControlTypes::MAP | noFlying);

        TutorialPage* tmi = Page("explainTMI", "#autoLOC_317061", {Label(Loc("#autoLOC_317070", {c, Key(GameSettings::MAP_VIEW_TOGGLE)}))});
        OnEnter(tmi, [this, noFlying] {
            instructor.PlayEmote("anim_idle_lookAround");
            Lock(noFlying, kLock);
        });
        tmi->SetAdvanceCondition([] { return MapEnabled(); });

        TutorialPage* mapOpen1 = Page("mapOpen1", "#autoLOC_317079", {Label(Loc("#autoLOC_317087", {c, hi}))});
        Enter(mapOpen1, "", noFlying);
        // OrbitTargeter.HasManeuverNode
        mapOpen1->SetAdvanceCondition([] { return !Nodes(Av()).empty(); });

        TutorialPage* mapOpen2 = Page("mapOpen2", "#autoLOC_317098", {Label(Loc("#autoLOC_317109")), Next("#autoLOC_317110")});
        Enter(mapOpen2, "anim_true_nodB", ControlTypes::STAGING, "mapOpen2");

        TutorialPage* maneuver1 = Page("maneuver1", "#autoLOC_317121", {Label(Loc("#autoLOC_317132")), Next("#autoLOC_317133")});
        Enter(maneuver1, "anim_idle_sigh", ControlTypes::STAGING, "maneuver1");

        TutorialPage* maneuver2 = Page("maneuver2", "#autoLOC_317144",
                                       {Label(Loc("#autoLOC_317154")), Next("#autoLOC_317160", [this] {
                                            const bool reaches = FindMunNode();
                                            if (InMunSoi())
                                                Tutorial->GoToNextPage();
                                            else if (reaches)
                                                return true;
                                            return false;
                                        })});
        Enter(maneuver2, "", ControlTypes::STAGING, "maneuver2");

        TutorialPage* planned = Page("maneuversuccess", "#autoLOC_317203", {Label(Loc("#autoLOC_317210"))});
        OnEnter(planned, [this] { instructor.PlayEmote("anim_true_thumbUp"); });
        planned->SetAdvanceCondition([this] {
            if (!mNode && !FindMunNode()) return false;
            return mNode->UT - Planetarium::GetUniversalTime() < 58.0;
        });

        TutorialPage* execute = Page("maneuverexecute", "#autoLOC_317246", {Label(Loc("#autoLOC_317257"))});
        Enter(execute, "anim_true_nodB", ControlTypes::STAGING, "maneuverexecute");
        execute->SetAdvanceCondition([] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            const Orbit& o = v->orbit();
            return o.closestEncounterLevel != Orbit::EncounterSolutionLevel::NONE && o.nextPatch != nullptr &&
                   (BodyIs(o.nextPatch, "Mun") || BodyIs(o.nextPatch->nextPatch, "Mun"));
        });

        TutorialPage* executed = Page("executionsuccess", "#autoLOC_317276", {Label(Loc("#autoLOC_317284"))});
        OnEnter(executed, [this] {
            instructor.PlayEmote("anim_true_thumbUp");
            EnterMap();
        });
        executed->SetAdvanceCondition([] {
            if (!InMunSoi()) return false;
            TimeWarp::SetRate(0, false);
            return true;
        });

        TutorialPage* arrived = Page("transfersuccess2", "#autoLOC_317299",
                                     {LiveLabel([] { return Loc(InMunSoi() ? "#autoLOC_317313" : "#autoLOC_5030006"); }),
                                      Next("#autoLOC_317316", [] { return Av() != nullptr && Av()->orbit().PeA() > 10000.0; })});
        Enter(arrived, "", ControlTypes::STAGING, "transfersuccess2", true);

        TutorialPage* capture = Page(
            "transfersuccess2b", "#autoLOC_317332",
            {LiveLabel([] { return Loc(InMunSoi() ? "#autoLOC_317347" : "#autoLOC_5030007"); }),
             LiveLabel([] { return Av() == nullptr ? std::string() : Loc("#autoLOC_317351", {Fmt(Av()->orbit().eccentricity, "N2")}); }, true),
             LiveLabel([] {
                 const std::vector<std::shared_ptr<ManeuverNode>> list = Nodes(Av());
                 if (list.empty() || !list[0]->nextPatch) return Loc("#autoLOC_317355");
                 return Loc("#autoLOC_317357", {Fmt(list[0]->nextPatch->eccentricity, "N2")});
             }, true)});
        Enter(capture, "anim_true_nodA", ControlTypes::STAGING, "transfersuccess2b", true);
        capture->SetAdvanceCondition([] { return InMunSoi() && Av()->orbit().eccentricity < 0.8; });

        TutorialPage* lower = Page(
            "transfersuccess3", "#autoLOC_317372",
            {Label(Loc("#autoLOC_317381", {Fmt(200000.0, "N0"), Fmt(200000.0, "N0")})),
             LiveLabel([] { return Av() == nullptr ? std::string() : Loc("#autoLOC_317383", {Fmt(Av()->orbit().PeA(), "N0")}); }, true),
             LiveLabel([] { return Av() == nullptr ? std::string() : Loc("#autoLOC_317385", {Fmt(Av()->orbit().ApA(), "N0")}); }, true),
             LiveLabel([] { return Av() == nullptr ? std::string() : Loc("#autoLOC_317387", {Fmt(Av()->orbit().eccentricity, "N2")}); }, true)});
        Enter(lower, "anim_true_smileA", ControlTypes::STAGING);
        lower->SetAdvanceCondition([] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            const Orbit& o = v->orbit();
            return o.PeA() < 200000.0 && o.PeA() > 10000.0 && o.ApA() < 200000.0 && o.eccentricity < 0.05;
        });

        TutorialPage* conclusion =
            Page("conclusion", "#autoLOC_317400", {Label(Loc("#autoLOC_317408")), Button(Loc("#autoLOC_317409"), [this] { CompleteTutorial(); })});
        OnEnter(conclusion, [this] {
            instructor.PlayEmote("anim_true_thumbsUp");
            Unlock(kLock);
        });
        Tutorial->StartTutorial(stateName);
    }
};

// =================================================================================================================================
// what TutorialMunDescent and TutorialFromMun share: the navball target, the locks and the death page
class MunSurfaceLesson : public PagedLesson {
public:
    using PagedLesson::PagedLesson;

protected:
    std::unique_ptr<DirectionTarget> pitchTarget;

    void OnAssetSetup() override { instructorPrefabName = "Instructor_Gene"; }

    void OnOnDestroy() override {
        if (Game* g = HighLogic::CurrentGame()) g->Parameters->Flight.CanEVA = true;
        Unlock("TutTargeting");
        Unlock("flightTutorial");
    }

    void TargetRetrograde() {
        if (Vessel* v = Av()) pitchTarget->Point(-v->srf_vel_direction);
    }

    void SetTarget() { FlightGlobals::SetVesselTarget(pitchTarget.get()); }
    static void ClearTarget() { FlightGlobals::SetVesselTarget(nullptr); }

    static ControlTypes AllButViews() { return AllBut({ControlTypes::UI, ControlTypes::PAUSE, ControlTypes::CAMERACONTROLS}); }

    void AddDeath(const char* titleKey, const char* textKey, const char* buttonKey) {
        TutorialPage* death = NewPage("deathBonusPage", titleKey);
        OnEnter(death, [this, death] {
            Lock(ControlTypes::STAGING, "flightTutorial");
            death->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_false_disappointed");
        });
        SetDialog(death, {Label(Loc(textKey)), Button(Loc(buttonKey), [this] { CloseTutorialWindow(); })});
        death->SetAdvanceCondition([] { return Av() != nullptr && Av()->state != Vessel::State::DEAD; });
        Tutorial->AddState(death);
        KFSMEvent* died = NewEvent("onDeath");
        died->GoToStateOnEvent = death;
        died->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return Dead(); });
        Tutorial->AddEventExcluding(died, {death});
    }
};

// =================================================================================================================================
class TutorialMunDescent : public MunSurfaceLesson {
public:
    TutorialMunDescent() : MunSurfaceLesson("TutorialMunDescent") {}

private:
    double tgtSpeed = 0.0;

    // the landing pages' live line
    std::string Readout(const char* key, const char* slow, const char* fast, double floor, double share, double perHeight) {
        Vessel* v = Av();
        if (v == nullptr) return std::string();
        const double height = static_cast<double>(v->heightFromTerrain);
        tgtSpeed = perHeight * height;
        if (floor == 0.2) tgtSpeed = std::max(1.0, tgtSpeed);
        std::string text = Loc(key, {Fmt(height, "N0"), Fmt(v->verticalSpeed, "N1"), Fmt(v->srfSpeed, "N1"), Fmt(tgtSpeed, "N1")});
        if (tgtSpeed - std::max(floor, tgtSpeed * share) > v->srfSpeed) text += Loc(slow);
        else if (tgtSpeed + std::max(floor, tgtSpeed * share) < v->srfSpeed) text += Loc(fast);
        return text;
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        pitchTarget = std::make_unique<DirectionTarget>("pitchTarget", "#autoLOC_1900853");

        TutorialPage* welcome = Page("welcome", "#autoLOC_316653", {Label(Loc("#autoLOC_316662")), Next("#autoLOC_316663")});
        OnEnter(welcome, [this] {
            instructor.StopRepeatingEmote();
            Lock(AllButViews(), "flightTutorial");
        });

        TutorialPage* overview = Page("overview", "#autoLOC_316678", {Label(Loc("#autoLOC_316686")), Next("#autoLOC_316687")});
        Emote(overview, "anim_idle_lookAround");

        TutorialPage* doi = Page("burnDOI", "#autoLOC_316702",
                                 {Label(Loc("#autoLOC_316712", {c, Key(GameSettings::MAP_VIEW_TOGGLE)})),
                                  Next("#autoLOC_316713", [] { return Nodes(Av()).empty(); })});
        OnEnter(doi, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
            Unlock("flightTutorial");
        });

        TutorialPage* refine = Page("refineDO", "#autoLOC_316731", {Label(Loc("#autoLOC_316738")), Next("#autoLOC_316739", [] {
                                                                        if (Av() == nullptr) return false;
                                                                        const double pe = Av()->orbit().PeA();
                                                                        return pe < 6250.0 && pe > 5750.0;
                                                                    })});
        Emote(refine, "");

        TutorialPage* warpPe = Page("warpPe", "#autoLOC_316760",
                                    {Label(Loc("#autoLOC_316768", {hi})), Button(Loc("#autoLOC_316769"), [this] {
                                         EnterMap();
                                         if (Av() != nullptr && TimeWarp::fetch != nullptr)
                                             TimeWarp::fetch->WarpTo(Planetarium::GetUniversalTime() + Av()->orbit().timeToPe - 15.0);
                                         Tutorial->GoToNextPage();
                                     })});
        Emote(warpPe, "anim_true_thumbUp");

        TutorialPage* warping = Page("warpingPe", "#autoLOC_316787", {Label(Loc("#autoLOC_316795"))});
        Emote(warping, "anim_true_nodB");
        warping->SetAdvanceCondition([] {
            if (Av() == nullptr) return false;
            const Orbit& o = Av()->orbit();
            return o.timeToPe < 10.0 || o.timeToPe > o.timeToAp || o.PeA() < 0.0;
        });

        TutorialPage* retro = Page(
            "retroBraking", "#autoLOC_316809",
            {Label(Loc("#autoLOC_316824", {c, Key(GameSettings::LANDING_GEAR), hi})), LiveLabel([] {
                 Vessel* v = Av();
                 if (v == nullptr) return std::string();
                 std::string text = Loc("#autoLOC_316828", {Fmt(v->heightFromTerrain, "N0"), Fmt(v->verticalSpeed, "N1"), Fmt(v->srfSpeed, "N1")});
                 const double throttle = static_cast<double>(v->ctrlState.mainThrottle);
                 if (throttle > 0.35) text += Loc("#autoLOC_316831");
                 else if (throttle < 0.31) text += Loc("#autoLOC_316832");
                 return text;
             }, true)});
        OnEnter(retro, [this] {
            instructor.StopRepeatingEmote();
            TimeWarp::SetRate(0, false);
            instructor.PlayEmote("anim_true_thumbUp");
            TargetRetrograde();
            SetTarget();
            Lock(ControlTypes::TARGETING, "TutTargeting");
        });
        retro->SetAdvanceCondition([] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            const double h = static_cast<double>(v->heightFromTerrain);
            if (h > 2500.0 && v->verticalSpeed > -75.0) return false;
            return h > 0.0 && (h < 1500.0 || h < (0.0 - v->verticalSpeed) * 25.0 ||
                               v->srfSpeed > h / (0.0 - v->verticalSpeed) * v->specificAcceleration * 0.8 || v->srfSpeed <= 100.0);
        });
        OnFixedUpdate(retro, [this] {
            Vessel* v = Av();
            if (v == nullptr) return;
            double over = 0.0 - (v->verticalSpeed + 50.0);
            if (over < 0.0) {
                pitchTarget->Point(-v->srf_vel_direction);
            } else {
                over *= 0.01;
                pitchTarget->Point(Vector3d::Lerp(-v->srf_vel_direction, v->upAxis, static_cast<float>(over)));
            }
        });

        TutorialPage* finalDescent =
            Page("finalDescent", "#autoLOC_316863", {Label(Loc("#autoLOC_316871")), LiveLabel([this] {
                                                         return Readout("#autoLOC_316876", "#autoLOC_316880", "#autoLOC_316881", 1.0, 0.05, 0.1);
                                                     }, true)});
        Emote(finalDescent, "anim_true_nodB");
        finalDescent->SetAdvanceCondition([] { return Av() != nullptr && static_cast<double>(Av()->heightFromTerrain) < 100.0; });
        OnFixedUpdate(finalDescent, [this] { TargetRetrograde(); });

        TutorialPage* soft =
            Page("softLanding", "#autoLOC_316899", {Label(Loc("#autoLOC_316907")), LiveLabel([this] {
                                                        return Readout("#autoLOC_316912", "#autoLOC_316916", "#autoLOC_316917", 0.2, 0.1, 0.05);
                                                    }, true)});
        Emote(soft, "anim_true_thumbUp");
        soft->SetAdvanceCondition([] { return Av() != nullptr && Av()->situation == Vessel::Situations::LANDED; });
        OnFixedUpdate(soft, [this] { TargetRetrograde(); });

        TutorialPage* summary =
            Page("summary", "#autoLOC_316939", {Label(Loc("#autoLOC_316949")), Button(Loc("#autoLOC_316950"), [this] { CompleteTutorial(); })});
        OnEnter(summary, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
            Unlock("TutTargeting");
            ClearTarget();
        });
        AddDeath("#autoLOC_316966", "#autoLOC_316977", "#autoLOC_316978");
        Tutorial->StartTutorial(welcome);
    }
};

// =================================================================================================================================
class TutorialFromMun : public MunSurfaceLesson {
public:
    TutorialFromMun() : MunSurfaceLesson("TutorialFromMun") {}

private:
    FloatCurve velocityPitch;
    double pitchDesired = 90.0, terrainHeightLast = 0.0, vSpeed = 0.0;
    std::shared_ptr<ManeuverNode> mNode;
    Part* decoupler = nullptr;
    ModuleParachute* chute = nullptr;

    // TutorialFromMun.cs, UpdateDirectionTarget
    void UpdateDirectionTarget() {
        Vessel* v = Av();
        if (v == nullptr) return;
        const float speed = static_cast<float>(v->srfSpeed);
        pitchDesired = velocityPitch.Evaluate(speed);
        const double dt = TimeWarp::fixedDeltaTime();
        if (dt > 0.0) vSpeed = (static_cast<double>(v->heightFromTerrain) - terrainHeightLast) / dt;
        vSpeed -= 3.0;
        vSpeed = 0.0 - vSpeed;
        if (vSpeed >= 0.0 && speed > 15.0f && static_cast<double>(v->heightFromTerrain) < vSpeed * 20.0)
            pitchDesired += std::min(vSpeed * 0.25, 30.0);
        vSpeed = 0.0 - vSpeed;
        terrainHeightLast = v->heightFromTerrain;
        pitchTarget->Point(*v, pitchDesired, 90.0);
    }

    // the node search of createReturn: a future node whose Kerbin patch has its periapsis in the reentry window
    bool ReturnPlanned() {
        const std::vector<std::shared_ptr<ManeuverNode>> list = Nodes(Av());
        for (std::size_t i = list.size(); i-- > 0;) {
            mNode = list[i];
            if (mNode->UT < Planetarium::GetUniversalTime()) continue;
            const Orbit* back = nullptr;
            const Orbit* next = mNode->nextPatch.get();
            if (Home(mNode->patch.get())) back = mNode->patch.get();
            else if (Home(next)) back = next;
            else if (next != nullptr && Home(next->nextPatch)) back = next->nextPatch;
            if (back != nullptr && back->PeA() <= 32000.0 && !(back->PeA() < 5000.0)) return true;
        }
        return false;
    }

    static bool ReturnOrbit() {
        const Orbit& o = Av()->orbit();
        if (o.nextPatch != nullptr && (ReturnPeriapsis(o.nextPatch) || ReturnPeriapsis(o.nextPatch->nextPatch))) return true;
        return ReturnPeriapsis(&o);
    }

    void FindChute(const char* part) {
        chute = nullptr;
        if (Vessel* v = Av())
            if (Part* p = FindPartFromEnd(*v, {part})) chute = Chute(p);
    }

    bool ChuteGone() const { return chute == nullptr || !Exists(static_cast<PartModule*>(chute)) || chute->deploymentState != ModuleParachute::deploymentStates::STOWED; }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;
        if (const ConfigNode* n = GetTutorialNode("FromMun"))
            if (const ConfigNode* curve = n->GetNode("velocityPitch")) velocityPitch.Load(*curve);
        pitchTarget = std::make_unique<DirectionTarget>("pitchTarget", "#autoLOC_1900853");

        TutorialPage* welcome = Page("welcome", "#autoLOC_315980", {Label(Loc("#autoLOC_315989")), Next("#autoLOC_315990")});
        OnEnter(welcome, [this] {
            instructor.StopRepeatingEmote();
            Lock(AllButViews(), "flightTutorial");
        });

        TutorialPage* eva = Page("eva", "#autoLOC_316004",
                                 {Label(Loc("#autoLOC_316014",
                                            {hi, c, Key(GameSettings::EVA_forward), c, Key(GameSettings::EVA_left), c, Key(GameSettings::EVA_back), c,
                                             Key(GameSettings::EVA_right), c, Key(GameSettings::EVA_TogglePack), c, Key(GameSettings::EVA_Pack_up), c,
                                             Key(GameSettings::EVA_Pack_down), c, Key(GameSettings::EVA_Pack_forward), c, Key(GameSettings::EVA_Pack_left), c,
                                             Key(GameSettings::EVA_Pack_back), c, Key(GameSettings::EVA_Pack_right)})),
                                  Next("#autoLOC_316015", [] { return Av() != nullptr && !Av()->isEVA(); })});
        OnEnter(eva, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_idle_lookAround");
            Lock(ControlTypes::THROTTLE | ControlTypes::STAGING | ControlTypes::TIMEWARP | ControlTypes::THROTTLE_CUT_MAX, "flightTutorial");
        });

        TutorialPage* plan = Page("flightPlan", "#autoLOC_316033", {Label(Loc("#autoLOC_316043")), Next("#autoLOC_316044")});
        OnEnter(plan, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
            Lock(AllButViews(), "flightTutorial");
        });

        TutorialPage* ready =
            Page("readyToLaunch", "#autoLOC_316058", {Label(Loc("#autoLOC_316074", {c, Key(GameSettings::THROTTLE_FULL)}))});
        OnEnter(ready, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbsUp");
            Unlock("flightTutorial");
            if (Av() != nullptr) terrainHeightLast = Av()->heightFromTerrain;
            UpdateDirectionTarget();
            SetTarget();
            Lock(ControlTypes::TARGETING, "TutTargeting");
        });
        ready->SetAdvanceCondition([] { return Av() != nullptr && Av()->ctrlState.mainThrottle > 0.1f; });

        TutorialPage* liftoff = Page(
            "liftoff", "#autoLOC_316086",
            {Label(Loc("#autoLOC_316093", {Fmt(50000.0, "N0")})),
             LiveLabel([] { return Av() == nullptr ? std::string() : Loc("#autoLOC_316096", {Fmt(Av()->orbit().ApA(), "N0")}); }, true),
             LiveLabel([] { return Av() == nullptr ? std::string() : Loc("#autoLOC_316100", {Fmt(Av()->heightFromTerrain, "N0")}); }, true),
             LiveLabel([this] { return Loc("#autoLOC_316104", {Fmt(vSpeed, "N0")}); }, true),
             Next("#autoLOC_316106", [] { return Av() != nullptr && Av()->orbit().ApA() >= 50000.0; })});
        Emote(liftoff, "");
        liftoff->SetAdvanceCondition([] { return Av() != nullptr && Av()->orbit().ApA() >= 100000.0; });
        OnFixedUpdate(liftoff, [this] { UpdateDirectionTarget(); });

        TutorialPage* coast = Page(
            "coast", "#autoLOC_316132",
            {Label(Loc("#autoLOC_316157", {hi})), Button(Loc("#autoLOC_316158"), [this] {
                 EnterMap();
                 if (Av() != nullptr && mNode && TimeWarp::fetch != nullptr)
                     TimeWarp::fetch->WarpTo(Av()->orbit().timeToAp + Planetarium::GetUniversalTime() - 45.0 - mNode->DeltaV.magnitude() * 0.1);
             }, [this] {
                 return Av() != nullptr && mNode && TimeWarp::CurrentRate() == 1.0f && Av()->orbit().timeToAp > 60.0 + mNode->DeltaV.magnitude() * 0.1;
             })});
        OnEnter(coast, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
            Vessel* v = Av();
            if (v == nullptr) return;
            if (v->ctrlState.mainThrottle > 0.0f) v->ctrlState.mainThrottle = 0.0f;
            FlightInputHandler::SetNeutralControls();
            Unlock("TutTargeting");
            ClearTarget();
            const Orbit& orbit = v->orbit();
            const double ut = orbit.timeToAp + Planetarium::GetUniversalTime();
            if (v->patchedConicSolver == nullptr) return;
            mNode = v->patchedConicSolver->AddManeuverNode(ut);
            const double speed = dotnet::Math::Sqrt(v->mainBody()->gravParameter / orbit.ApR());
            mNode->DeltaV = Vector3d(0.0, 0.0, speed - orbit.getOrbitalVelocityAtUT(ut).magnitude());
            v->patchedConicSolver->UpdateFlightPlan();
        });
        coast->SetAdvanceCondition([this] { return Av() != nullptr && mNode && Av()->orbit().timeToAp < 42.0 + mNode->DeltaV.magnitude() * 0.1; });

        TutorialPage* circularize = Page("circularize", "#autoLOC_316183",
                                         {Label(Loc("#autoLOC_316191", {hi})), Next("#autoLOC_316192", [this] {
                                              Vessel* v = Av();
                                              return v != nullptr && v->orbit().PeA() > v->altitude - 5000.0 &&
                                                     (!mNode || mNode->GetBurnVector(&v->orbit()).sqrMagnitude() <= 1.0);
                                          })});
        Emote(circularize, "anim_true_nodA");

        TutorialPage* howTo = Page("howToEject", "#autoLOC_316211",
                                   {Label(Loc("#autoLOC_316218", {c, Key(GameSettings::MAP_VIEW_TOGGLE)})), Next("#autoLOC_316219", [] { return MapEnabled(); })});
        Emote(howTo, "");

        TutorialPage* create = Page("createReturn", "#autoLOC_316237", {Label(Loc("#autoLOC_316245")), Next("#autoLOC_316246", [this] {
                                                                            Vessel* v = Av();
                                                                            if (v == nullptr) return false;
                                                                            if (v->orbit().referenceBody->isHomeWorld) {
                                                                                Tutorial->GoToNextPage();
                                                                                return true;
                                                                            }
                                                                            return ReturnPlanned() || ReturnOrbit();
                                                                        })});
        Emote(create, "anim_idle_sigh");

        TutorialPage* burn = Page("burnReturn", "#autoLOC_316312", {Label(Loc("#autoLOC_316319")), Next("#autoLOC_316320", [] {
                                                                        if (Av() == nullptr || !Nodes(Av()).empty()) return false;
                                                                        return ReturnOrbit();
                                                                    })});
        Emote(burn, "");

        TutorialPage* warp = Page("warpToKerbin", "#autoLOC_316354",
                                  {Label(Loc("#autoLOC_316362", {c, hi, c, Key(GameSettings::TIME_WARP_INCREASE)}))});
        Emote(warp, "anim_true_thumbsUp");
        warp->SetAdvanceCondition([] { return Av() != nullptr && Av()->mainBody()->isHomeWorld && Av()->altitude <= 120000.0; });

        // the stock save's vessel has a Decoupler.1 and no "stackDecoupler" (another vessel of the save has one): the page passes at once, as in the C#
        TutorialPage* prep = Page("prepForReentry", "#autoLOC_316376", {Label(Loc("#autoLOC_316388"))});
        OnEnter(prep, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_nodB");
            TimeWarp::SetRate(0, false);
            decoupler = Av() != nullptr ? FindPart(*Av(), {"stackDecoupler"}) : nullptr;
        });
        prep->SetAdvanceCondition([this] { return decoupler == nullptr || !Exists(decoupler) || decoupler->vessel != Av(); });

        TutorialPage* reentry = Page("reentry", "#autoLOC_316401", {Label(Loc("#autoLOC_316420"))});
        OnEnter(reentry, [this] {
            instructor.StopRepeatingEmote();
            FindChute("radialDrogue");
        });
        reentry->SetAdvanceCondition([this] { return ChuteGone(); });

        TutorialPage* drogue = Page("drogueDep", "#autoLOC_316432", {Label(Loc("#autoLOC_316452"))});
        OnEnter(drogue, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_thumbUp");
            FindChute("parachuteSingle");
        });
        drogue->SetAdvanceCondition([this] { return ChuteGone(); });

        TutorialPage* mainChute = Page("mainDep", "#autoLOC_316464", {Label(Loc("#autoLOC_316472"))});
        Emote(mainChute, "anim_true_smileA");
        mainChute->SetAdvanceCondition([] {
            Vessel* v = Av();
            return v != nullptr && (v->situation == Vessel::Situations::LANDED || v->situation == Vessel::Situations::SPLASHED);
        });

        TutorialPage* splash =
            Page("splashdown", "#autoLOC_316485", {Label(Loc("#autoLOC_316493")), Button(Loc("#autoLOC_316494"), [this] { CompleteTutorial(); })});
        Emote(splash, "anim_true_thumbsUp");

        TutorialPage* summary =
            Page("summary", "#autoLOC_316509", {Label(Loc("#autoLOC_316518")), Button(Loc("#autoLOC_316519"), [this] { CompleteTutorial(); })});
        OnEnter(summary, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_true_smileB");
            TimeWarp::SetRate(0, false);
        });
        AddDeath("#autoLOC_316537", "#autoLOC_316548", "#autoLOC_316549");
        Tutorial->StartTutorial(welcome);
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialMunFlight1() { return std::make_unique<TutorialMunFlight1>(); }
std::unique_ptr<ScenarioModule> MakeTutorialMunDescent() { return std::make_unique<TutorialMunDescent>(); }
std::unique_ptr<ScenarioModule> MakeTutorialFromMun() { return std::make_unique<TutorialFromMun>(); }

}  // namespace ksp::tutorial
