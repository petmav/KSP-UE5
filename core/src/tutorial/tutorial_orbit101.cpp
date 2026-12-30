// WP-57a: TutorialOrbit101.cs (training/C_Orbit101.sfs).
#include "tutorial_lessons.hpp"

#include "ksp/dotnet/number.hpp"
#include "ksp/career/format.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/unity/random.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;

constexpr const char* kLock = "Orbit101TutorialLock";

class TutorialOrbit101 : public TutorialScenario {
public:
    TutorialOrbit101() : TutorialScenario("TutorialOrbit101") {}

private:
    Vector3f nudge{};

    void OnAssetSetup() override { instructorPrefabName = "Instructor_Gene"; }

    // TutorialOrbit101.cs, remoteNudge: the push of attitude2, for its first three seconds
    void remoteNudge(FlightCtrlState& fcst) {
        if (Tutorial->TimeAtCurrentState() < 3.0) {
            fcst.pitch = nudge.x;
            fcst.yaw = nudge.y;
            fcst.roll = nudge.z;
        }
    }

    static std::string N0(double v) { return career::FormatNumber(v, "N0"); }

    TutorialPage* Page(const std::string& name, const char* titleKey, std::vector<TutorialItem> items) {
        TutorialPage* p = NewPage(name, titleKey);
        p->dialog = TutorialDialog{p->name, std::move(items)};
        Tutorial->AddPage(p);
        return p;
    }

    TutorialItem Next(const char* key) {
        return Button(Loc(key), [this] { Tutorial->GoToNextPage(); });
    }

    void Repeating(TutorialPage* page, const char* emote, float interval) {
        OnEnter(page, [this, emote, interval] { instructor.PlayEmoteRepeating(emote, interval); });
    }

    void Emote(TutorialPage* page, const char* emote) {
        OnEnter(page, [this, emote] { instructor.PlayEmote(emote); });
    }

    // a picture of the maneuver node handle sheet (AssetBase texture "ManeuverNode_vectors"), tinted as its handle is
    static TutorialItem Vectors(float width, float height, float r, float g, float b, float u, float v, float uw, float vh) {
        TutorialItem i = Image("ManeuverNode_vectors", width, height);
        i.r = r;
        i.g = g;
        i.b = b;
        i.u = u;
        i.v = v;
        i.uw = uw;
        i.vh = vh;
        return i;
    }
    static TutorialItem Lime(float w, float h, float u, float v, float uw) {
        return Vectors(w, h, 0.6588235f, 1.0f, 0.01568628f, u, v, uw, 0.333f);
    }
    static TutorialItem Cyan(float w, float h, float u, float v, float uw) {
        return Vectors(w, h, 0.4823529f, 0.9490196f, 0.854902f, u, v, uw, 0.333f);
    }
    static TutorialItem Pink(float w, float h, float u, float v, float uw) {
        return Vectors(w, h, 1.0f, 0.02745098f, 0.5372549f, u, v, uw, 0.333f);
    }

    static void NeutralAfter(TutorialFSM& fsm, double seconds, float throttle) {
        if (fsm.TimeAtCurrentState() > seconds && throttle != 0.0f) FlightInputHandler::SetNeutralControls();
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;

        TutorialPage* welcome = Page("welcome", "#autoLOC_317452",
                                     {Label(Loc("#autoLOC_317460", {instructor.CharacterName})), Next("#autoLOC_317461")});
        OnEnter(welcome, [] { Lock(ControlTypes::THROTTLE | ControlTypes::STAGING | ControlTypes::THROTTLE_CUT_MAX, kLock); });

        TutorialPage* what = Page("whatsAnOrbit", "#autoLOC_317472", {Label(Loc("#autoLOC_317479", {c, Key(GameSettings::MAP_VIEW_TOGGLE)}))});
        Repeating(what, "anim_true_smileA", 5.0f);
        what->SetAdvanceCondition([] { return MapEnabled(); });

        TutorialPage* mapView = Page("mapView", "#autoLOC_317487", {Label(Loc("#autoLOC_317494", {c, Key(GameSettings::MAP_VIEW_TOGGLE)}))});
        Repeating(mapView, "anim_idle_lookAround", 5.0f);
        mapView->SetAdvanceCondition([] { return !MapEnabled(); });

        TutorialPage* attitude1 =
            Page("attitude1", "#autoLOC_317502", {Label(Loc("#autoLOC_317510", {c, Key(GameSettings::SAS_TOGGLE)})), Next("#autoLOC_317511")});
        OnEnter(attitude1, [this] {
            instructor.PlayEmoteRepeating("anim_true_nodB", 0.0f);
            Av()->ActionGroups().SetGroup(KSPActionGroup::SAS, false);
        });

        TutorialPage* attitude2 = Page("attitude2", "#autoLOC_317522", {LiveLabel([this] {
                                           Vessel* v = Av();
                                           if (Tutorial->TimeAtCurrentState() < 3.0 || v == nullptr) return Loc("#autoLOC_317538");
                                           return Loc("#autoLOC_317542", {dotnet::FormatDoubleF(f32store(fx(v->angularVelocity.magnitude()) * fx(57.29578f)), 1)});
                                       })});
        OnEnter(attitude2, [this] {
            instructor.PlayEmoteRepeating("anim_idle_wonder", 3.0f);
            nudge = UnityRandom::Global().onUnitSphere();
            Vessel* v = Av();
            v->OnPostAutopilotUpdate = v->OnPostAutopilotUpdate + Delegate<void(FlightCtrlState&)>::Bind(this, &TutorialOrbit101::remoteNudge);
        });
        OnLeave(attitude2, [this] {
            Vessel* v = Av();
            if (v != nullptr)
                v->OnPostAutopilotUpdate = v->OnPostAutopilotUpdate - Delegate<void(FlightCtrlState&)>::Bind(this, &TutorialOrbit101::remoteNudge);
        });
        attitude2->SetAdvanceCondition([this] {
            return Tutorial->TimeAtCurrentState() > 4.0 && Av() != nullptr && static_cast<double>(Av()->angularVelocity.magnitude()) < 0.05;
        });

        TutorialPage* attitude3 = Page("attitude3", "#autoLOC_317563",
                                       {Label(Loc("#autoLOC_317570")), Button(Loc("#autoLOC_317571"), [this] { Tutorial->GoToLastPage(); }),
                                        Next("#autoLOC_317576")});
        Repeating(attitude3, "anim_true_thumbsUp", 0.0f);

        TutorialPage* navball = Page("navball", "#autoLOC_317587",
                                     {Label(Loc("#autoLOC_317594")), RowBegin(), Lime(64.0f, 32.0f, 0.0f, 0.666f, 0.666f),
                                      Label(Loc("#autoLOC_317598")), RowEnd(), RowBegin(), Cyan(64.0f, 32.0f, 0.0f, 0.333f, 0.666f),
                                      Label(Loc("#autoLOC_317603")), RowEnd(), RowBegin(), Pink(64.0f, 32.0f, 0.0f, 0.0f, 0.666f),
                                      Label(Loc("#autoLOC_317608")), RowEnd(), Next("#autoLOC_317611")});
        OnEnter(navball, [] {});

        TutorialPage* waitMap = Page("waitForMap1", "#autoLOC_317622", {Label(Loc("#autoLOC_317629"))});
        Repeating(waitMap, "anim_idle_sigh", 0.0f);
        waitMap->SetAdvanceCondition([] { return MapEnabled(); });

        TutorialPage* raiseAp1 =
            Page("raiseAp1", "#autoLOC_317638", {Label(Loc("#autoLOC_317645", {c, Key(GameSettings::TIME_WARP_INCREASE)}))});
        Repeating(raiseAp1, "anim_true_nodA", 0.0f);
        raiseAp1->SetAdvanceCondition([] { return TimeWarp::CurrentRate() > 1.0f; });

        const std::string rate = TimeWarp::fetch != nullptr && TimeWarp::fetch->warpRates.size() > 1
                                     ? dotnet::FormatDoubleF(TimeWarp::fetch->warpRates[1], 0)
                                     : std::string();
        TutorialPage* waitPe = Page("waitForPeriapsis1", "#autoLOC_317653",
                                    {Label(Loc("#autoLOC_317660", {rate, c, Key(GameSettings::TIME_WARP_INCREASE), c,
                                                                  Key(GameSettings::TIME_WARP_DECREASE)}))});
        OnEnter(waitPe, [] { TimeWarp::SetRate(1, false); });
        waitPe->SetAdvanceCondition([] {
            if (Av() == nullptr) return false;
            const double timeToPe = Av()->orbit().timeToPe;
            if (static_cast<double>(TimeWarp::CurrentRateIndex()) * 50.0 > timeToPe) TimeWarp::SetRate(TimeWarp::CurrentRateIndex() - 1, false);
            return timeToPe < 60.0;
        });
        OnEventFired(waitPe->onAdvanceConditionMet, [] {
            TimeWarp::SetRate(0, false);
            TimeWarp::fetch->CancelAutoWarp(0);
        });

        TutorialPage* raiseAp2 = Page("raiseAp2", "#autoLOC_317679",
                                      {Label(Loc("#autoLOC_317686", {c, Key(GameSettings::NAVBALL_TOGGLE), c, Key(GameSettings::SAS_TOGGLE), hi}))});
        Repeating(raiseAp2, "anim_idle_sigh", 0.0f);
        raiseAp2->SetAdvanceCondition([] {
            const TutorialEnvironment& env = TutorialEnvironment::Current();
            return !env.navBallManeuverMode || env.navBallManeuverMode();
        });

        TutorialPage* raiseAp3a = Page("raiseAp3a", "#autoLOC_317694",
                                       {Label(Loc("#autoLOC_317701", {c, Key(GameSettings::SAS_TOGGLE)})), RowBegin(), Label(Loc("#autoLOC_317703")),
                                        Lime(32.0f, 32.0f, 0.0f, 0.666f, 0.333f), RowEnd(), Label(Loc("#autoLOC_317706"))});
        Repeating(raiseAp3a, "anim_true_nodA", 0.0f);
        raiseAp3a->SetAdvanceCondition([] {
            Vessel* v = Av();
            if (v == nullptr) return false;
            const float dot = Vector3f::Dot(v->ReferenceTransform().up(), v->obt_velocity.normalized().ToVector3f());
            const float angle = static_cast<float>(dotnet::Math::Acos(static_cast<double>(dot)));  // Mathf.Acos
            return f32store(fx(angle) * fx(57.29578f)) < 5.0f;
        });

        TutorialPage* raiseAp3b =
            Page("raiseAp3b", "#autoLOC_317715", {Label(Loc("#autoLOC_317725", {c, Key(GameSettings::THROTTLE_FULL)}))});
        OnEnter(raiseAp3b, [this] {
            instructor.PlayEmoteRepeating("anim_true_nodA", 0.0f);
            Av()->ActionGroups().SetGroup(KSPActionGroup::SAS, true);
            Lock(ControlTypes::STAGING, kLock);
        });
        raiseAp3b->SetAdvanceCondition([] { return Av() != nullptr && Av()->ctrlState.mainThrottle > 0.0f; });

        TutorialPage* raiseAp4 = Page("raiseAp4", "#autoLOC_317733",
                                      {Label(Loc("#autoLOC_317740")), LiveLabel(
                                                                          [] {
                                                                              return Av() ? Loc("#autoLOC_317743", {N0(Av()->orbit().ApA())})
                                                                                          : std::string();
                                                                          },
                                                                          true)});
        raiseAp4->SetAdvanceCondition([] { return Av() != nullptr && Av()->orbit().ApA() >= 800000.0; });

        TutorialPage* raiseAp5 = Page("raiseAp5", "#autoLOC_317753",
                                      {Label(Loc("#autoLOC_317767", {c, Key(GameSettings::THROTTLE_DOWN), c, Key(GameSettings::THROTTLE_CUTOFF)}))});
        Repeating(raiseAp5, "anim_true_thumbUp", 0.0f);
        OnUpdate(raiseAp5, [this] {
            if (Av() != nullptr) NeutralAfter(*Tutorial, 6.0, Av()->ctrlState.mainThrottle);
        });
        raiseAp5->SetAdvanceCondition([] { return Av() != nullptr && Av()->ctrlState.mainThrottle == 0.0f; });

        TutorialPage* raiseAp6 = Page("raiseAp6", "#autoLOC_317775", {Label(Loc("#autoLOC_317782", {hi})), Next("#autoLOC_317783")});
        Repeating(raiseAp6, "anim_true_thumbsUp", 0.0f);
        raiseAp6->SetAdvanceCondition([] { return TimeWarp::CurrentRate() > 1.0f; });

        TutorialPage* waitAp = Page("waitForApoapsis1", "#autoLOC_317795", {Label(Loc("#autoLOC_317803"))});
        OnEnter(waitAp, [this] {
            TimeWarp::SetRate(3, false);
            instructor.PlayEmoteRepeating("anim_true_nodB", 0.0f);
        });
        waitAp->SetAdvanceCondition([] {
            if (Av() == nullptr) return false;
            const double timeToAp = Av()->orbit().timeToAp;
            if (static_cast<double>(TimeWarp::CurrentRateIndex()) * 50.0 > timeToAp) TimeWarp::SetRate(TimeWarp::CurrentRateIndex() - 1, false);
            return timeToAp < 60.0;
        });
        OnEventFired(waitAp->onAdvanceConditionMet, [] {
            TimeWarp::SetRate(0, false);
            TimeWarp::fetch->CancelAutoWarp(0);
        });

        TutorialPage* raisePe1 = Page("raisePe1", "#autoLOC_317822", {Label(Loc("#autoLOC_317829"))});
        raisePe1->SetAdvanceCondition([] { return FlightInputHandler::state.mainThrottle > 0.0f; });

        TutorialPage* raisePe2 = Page("raisePe2", "#autoLOC_317837",
                                      {Label(Loc("#autoLOC_317844")),
                                       LiveLabel(
                                           [] {
                                               if (!Av()) return std::string();
                                               const Orbit& o = Av()->orbit();
                                               return Loc("#autoLOC_317847", {N0(o.PeA()), dotnet::FormatDoubleF(o.eccentricity, 3)});
                                           },
                                           true)});
        raisePe2->SetAdvanceCondition([] { return Av() != nullptr && Av()->orbit().PeA() >= 750000.0; });

        TutorialPage* raisePe3 = Page("raisePe3", "#autoLOC_317856", {Label(Loc("#autoLOC_317870", {hi})), Next("#autoLOC_317871")});
        Emote(raisePe3, "anim_true_thumbUp");
        OnUpdate(raisePe3, [this] { NeutralAfter(*Tutorial, 5.0, FlightInputHandler::state.mainThrottle); });

        TutorialPage* inc1 = Page("incChange1", "#autoLOC_317882", {Label(Loc("#autoLOC_317889")), Next("#autoLOC_317890")});
        Emote(inc1, "anim_idle_sigh");

        TutorialPage* normal = Page("NormalVectors", "#autoLOC_317901",
                                    {Label(Loc("#autoLOC_317908")), RowBegin(), Label(Loc("#autoLOC_317910")),
                                     Pink(32.0f, 32.0f, 0.0f, 0.0f, 0.333f), RowEnd(), Label(std::string())});
        Emote(normal, "anim_idle");
        normal->SetAdvanceCondition([] { return FlightInputHandler::state.mainThrottle > 0.0f; });

        TutorialPage* inc2 = Page("incChange2", "#autoLOC_317921",
                                  {Label(Loc("#autoLOC_317928")),
                                   LiveLabel(
                                       [] {
                                           return Av() ? Loc("#autoLOC_317931", {dotnet::FormatDoubleF(Av()->orbit().inclination, 1)})
                                                       : std::string();
                                       },
                                       true)});
        Emote(inc2, "anim_idle_sigh");
        inc2->SetAdvanceCondition([] { return Av() != nullptr && Av()->orbit().inclination >= 9.9; });

        TutorialPage* inc3 = Page("incChange3", "#autoLOC_317940", {Label(Loc("#autoLOC_317954")), Next("#autoLOC_317955")});
        Emote(inc3, "anim_idle_sigh");
        OnUpdate(inc3, [this] { NeutralAfter(*Tutorial, 5.0, FlightInputHandler::state.mainThrottle); });

        TutorialPage* lowerPe1 = Page("lowerPe1", "#autoLOC_317966",
                                      {Label(Loc("#autoLOC_317973")), RowBegin(), Label(Loc("#autoLOC_317975")),
                                       Lime(32.0f, 32.0f, 0.333f, 0.666f, 0.333f), RowEnd()});
        lowerPe1->SetAdvanceCondition([] { return FlightInputHandler::state.mainThrottle > 0.0f; });

        TutorialPage* lowerPe2 = Page("lowerPe2", "#autoLOC_317985",
                                      {Label(Loc("#autoLOC_317992", {c, Key(GameSettings::THROTTLE_DOWN), c, Key(GameSettings::THROTTLE_UP)})),
                                       LiveLabel(
                                           [] {
                                               return Av() ? Loc("#autoLOC_317995", {N0(Av()->orbit().PeA())}) : std::string();
                                           },
                                           true)});
        lowerPe2->SetAdvanceCondition([] { return Av() != nullptr && Av()->orbit().PeA() <= 20000.0; });

        TutorialPage* lowerPe3 = Page("lowerPe3", "#autoLOC_318004", {Label(Loc("#autoLOC_318011")), Next("#autoLOC_318012")});
        Emote(lowerPe3, "anim_true_thumbUp");

        TutorialPage* conclusion =
            Page("conclusion", "#autoLOC_318023",
                 {Label(Loc("#autoLOC_318031")), Button(Loc("#autoLOC_318032"), [this] { CompleteTutorial(); })});
        Emote(conclusion, "anim_true_smileB");

        Tutorial->StartTutorial(welcome);
    }

    // TutorialOrbit101.cs, OnOnDestroy
    void OnOnDestroy() override { Unlock(kLock); }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialOrbit101() { return std::make_unique<TutorialOrbit101>(); }

}  // namespace ksp::tutorial
