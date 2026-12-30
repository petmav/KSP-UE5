// WP-57b: TutorialDocking.cs (training/G_Docking.sfs), TutorialAsteroid1.cs (I_Asteroid1.sfs), TutorialAsteroid2.cs (J_Asteroid2.sfs).
// The pictures of MapView.orbitIconsMap are named "orbitIconsMap" for the shell.
#include <algorithm>

#include "tutorial_lessons.hpp"

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/ui/hud_host.hpp"
#include "tutorial_factory.hpp"

namespace ksp::tutorial {
namespace {

using namespace lesson;

TutorialItem Picture(const char* texture, float size, float r, float g, float b, float u, float v, float uw, float vh) {
    TutorialItem i = Image(texture, size, size);
    i.r = r;
    i.g = g;
    i.b = b;
    i.u = u;
    i.v = v;
    i.uw = uw;
    i.vh = vh;
    return i;
}
// XKCDColors.BrownishOrange over the normal marker of the icon sheet
TutorialItem NormalIcon() { return Picture("orbitIconsMap", 32.0f, 0.7960784f, 0.4666667f, 0.1372549f, 0.039f, 0.29f, 0.12f, 0.12f); }

ITargetable* Target() { return FlightGlobals::VesselTarget(); }
bool TargetMode() { return FlightGlobals::speedDisplayMode() == FlightGlobals::SpeedDisplayModes::Target; }

class RendezvousLesson : public PagedLesson {
public:
    using PagedLesson::PagedLesson;

protected:
    double separation1 = 0.0, separation2 = 0.0;  // the intersect markers' last separations (km)

    void OnAssetSetup() override { instructorPrefabName = "Instructor_Gene"; }

    void Repeating(TutorialPage* page, const char* emote, float interval) {
        OnEnter(page, [this, emote, interval] { instructor.PlayEmoteRepeating(emote, interval); });
    }

    // OrbitTargeter.GetSeparations (OrbitTargeter.cs:1058): the two intercept markers, 0 without one
    void ReadSeparations() {
        const std::vector<ui::TargetMarker>& markers = ui::Hud().targetMarkers;
        if (Target() == nullptr) separation1 = separation2 = 0.0;
        if (markers.empty()) return;  // the markers are only kept up in the map view
        separation1 = separation2 = 0.0;
        for (const ui::TargetMarker& m : markers) {
            if (m.kind == ui::TargetMarkerKind::Intersect1Own) separation1 = m.separation;
            if (m.kind == ui::TargetMarkerKind::Intersect2Own) separation2 = m.separation;
        }
    }

    void AddDeath(const char* titleKey, const char* textKey, const char* buttonKey, const std::string& eventName) {
        TutorialPage* death = NewPage("deathBonusPage", titleKey);
        OnEnter(death, [this, death] {
            death->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_false_disappointed");
        });
        SetDialog(death, {Label(Loc(textKey)), Button(Loc(buttonKey), [this] { CloseTutorialWindow(); })});
        death->SetAdvanceCondition([] { return Av() != nullptr && Av()->state != Vessel::State::DEAD; });
        Tutorial->AddState(death);
        KFSMEvent* died = NewEvent(eventName);
        died->GoToStateOnEvent = death;
        died->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return Dead(); });
        Tutorial->AddEventExcluding(died, {death});
    }
};

// =================================================================================================================================
class TutorialDocking : public RendezvousLesson {
public:
    TutorialDocking() : RendezvousLesson("TutorialDocking") {}

private:
    void OnOnDestroy() override { Unlock("docking"); }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;

        TutorialPage* welcome = Page("welcome", "#autoLOC_309362", {Label(Loc("#autoLOC_309369")), Next("#autoLOC_309370")});
        Emote(welcome, "");

        TutorialPage* map = Page("grappleDeploy", "#autoLOC_309381", {Label(Loc("#autoLOC_309388", {c, Key(GameSettings::MAP_VIEW_TOGGLE)}))});
        Repeating(map, "anim_true_nodB", 5.0f);
        map->SetAdvanceCondition([] { return MapEnabled(); });

        TutorialPage* target = Page("BeginApproach", "#autoLOC_309397", {Label(Loc("#autoLOC_309404", {c}))});
        Repeating(target, "anim_idle_lookAround", 5.0f);
        target->SetAdvanceCondition([] { return Target() != nullptr; });

        TutorialPage* targeted = Page("asteroidCatched", "#autoLOC_309412",
                                      {Label(Loc("#autoLOC_309419")), RowBegin(),
                                       Picture("orbitIconsMap", 48.0f, 0.6588235f, 1.0f, 0.01568628f, 0.45f, 0.85f, 0.3f, 0.2f),
                                       Label(Loc("#autoLOC_309422")), RowEnd(), Next("#autoLOC_309424")});
        Repeating(targeted, "anim_true_thumbUp", 0.0f);

        TutorialPage* alignment = Page("alignment", "#autoLOC_309435", {Label(Loc("#autoLOC_309444")), Next("#autoLOC_309445", [] {
                                                                            ITargetable* t = Target();
                                                                            if (t == nullptr || Av() == nullptr || t->GetOrbit() == nullptr) return false;
                                                                            const float low = static_cast<float>(t->GetOrbit()->inclination) * 0.99f;
                                                                            const float high = static_cast<float>(t->GetOrbit()->inclination) * 1.01f;
                                                                            return Av()->orbit().inclination > static_cast<double>(low) &&
                                                                                   Av()->orbit().inclination < static_cast<double>(high);
                                                                        })});
        Repeating(alignment, "anim_idle_wonder", 3.0f);

        TutorialPage* intercept = Page("attitude3", "#autoLOC_309463",
                                       {Label(Loc("#autoLOC_309470")), RowBegin(), NormalIcon(), Label(Loc("#autoLOC_309473")), RowEnd(),
                                        Next("#autoLOC_309475", [this] {
                                            ReadSeparations();
                                            if (separation1 == 0.0 && separation2 == 0.0) return false;
                                            return separation1 <= 5.0 || !(separation2 > 5.0);
                                        })});
        Repeating(intercept, "anim_true_thumbsUp", 0.0f);
        OnUpdate(intercept, [this] { ReadSeparations(); });

        TutorialPage* burn = Page("lowerPe3", "#autoLOC_309493", {Label(Loc("#autoLOC_309500")), Next("#autoLOC_309501", [] {
                                                                      if (Av() == nullptr || Av()->patchedConicSolver == nullptr) return false;
                                                                      const auto& list = Av()->patchedConicSolver->maneuverNodes;
                                                                      return list.empty() || list[0]->GetBurnVector(&Av()->orbit()).sqrMagnitude() <= 1.0;
                                                                  })});
        Emote(burn, "anim_true_thumbUp");

        // the C# names this page "lowerPe3" too
        TutorialPage* precision = Page("lowerPe3", "#autoLOC_309521", {Label(Loc("#autoLOC_309528")), Next("#autoLOC_309529", [] {
                                                                          return FlightGlobals::GetDisplaySpeed() < 50.0 && TargetMode();
                                                                      })});
        Emote(precision, "anim_true_nodA");

        TutorialPage* close = Page("closeToAsteroid", "#autoLOC_309545",
                                   {Label(Loc("#autoLOC_309553", {c, Key(GameSettings::RCS_TOGGLE), c, Key(GameSettings::TRANSLATE_FWD)})),
                                    Next("#autoLOC_309554", [] { return FlightGlobals::GetDisplaySpeed() < 0.5 && TargetMode(); })});
        Emote(close, "anim_true_smileB");

        TutorialPage* approach = Page("beginApproach", "#autoLOC_309570",
                                      {Label(Loc("#autoLOC_309578")), RowBegin(),
                                       Picture("ManeuverNode_vectors", 32.0f, 1.0f, 62.0f / 85.0f, 41.0f / 51.0f, 0.666f, 0.666f, 0.333f, 0.333f), RowEnd(),
                                       Label(Loc("#autoLOC_309582"))});
        Repeating(approach, "anim_idle_wonder", 5.0f);
        approach->SetAdvanceCondition([] {
            ITargetable* t = Target();
            if (t == nullptr || Av() == nullptr || t->GetVessel() == nullptr) return false;
            return Vector3f::Distance(t->GetVessel()->vesselTransform.position, Av()->vesselTransform.position) < 100.0f;
        });

        TutorialPage* docking = Page("conclusion", "#autoLOC_309596", {Label(Loc("#autoLOC_309605", {c, c, hi})), Next("#autoLOC_309606")});
        Repeating(docking, "anim_idle_wonder", 3.0f);

        TutorialPage* keys = Page(
            "conclusion2", "#autoLOC_309617",
            {Label(Loc("#autoLOC_309626",
                       {c, Key(GameSettings::CAMERA_NEXT), c, Key(GameSettings::PITCH_DOWN), c, Key(GameSettings::YAW_LEFT), c,
                        Key(GameSettings::PITCH_UP), c, Key(GameSettings::YAW_RIGHT), c, Key(GameSettings::THROTTLE_UP), c,
                        Key(GameSettings::THROTTLE_DOWN), c, Key(GameSettings::TRANSLATE_DOWN), c, Key(GameSettings::TRANSLATE_UP), c,
                        Key(GameSettings::TRANSLATE_LEFT), c, Key(GameSettings::TRANSLATE_RIGHT), c, Key(GameSettings::TRANSLATE_FWD), c,
                        Key(GameSettings::TRANSLATE_BACK), hi})),
             Next("#autoLOC_309627")});
        Repeating(keys, "anim_idle_wonder", 3.0f);

        TutorialPage* dock = Page("conclusion3", "#autoLOC_309638",
                                  {Label(Loc("#autoLOC_309647", {c, Key(GameSettings::CAMERA_NEXT), c, Key(GameSettings::CAMERA_MODE), c,
                                                                 Key(GameSettings::QUICKSAVE), c, Key(GameSettings::QUICKLOAD)}))});
        OnEnter(dock, [this] {
            instructor.StopRepeatingEmote();
            instructor.PlayEmote("anim_idle_wonder");
            Lock(ControlTypes::QUICKSAVE, "docking");
        });
        dock->SetAdvanceCondition([] {
            Vessel* v = Av();
            return v != nullptr && FindPart(*v, {"Size3to2Adapter"}) != nullptr && FindPart(*v, {"rcsTankRadialLong"}) != nullptr;
        });

        TutorialPage* done =
            Page("conclusion4", "#autoLOC_309671",
                 {Label(Loc("#autoLOC_309679", {c, Key(GameSettings::MODIFIER_KEY)})), Button(Loc("#autoLOC_309680"), [this] { CompleteTutorial(); })});
        Repeating(done, "anim_true_thumbsUp", 3.0f);

        AddDeath("#autoLOC_309691", "#autoLOC_309699", "#autoLOC_309700", "Died");
        Tutorial->StartTutorial(welcome);
    }
};

// =================================================================================================================================
class TutorialAsteroid1 : public RendezvousLesson {
public:
    TutorialAsteroid1() : RendezvousLesson("TutorialAsteroid1") {}

private:
    static constexpr const char* kLock = "Asteroid1TutorialLock";
    void OnOnDestroy() override { Unlock(kLock); }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;

        TutorialPage* welcome = Page("welcome", "#autoLOC_308648", {Label(Loc("#autoLOC_308656")), Next("#autoLOC_308657")});
        OnEnter(welcome, [this] {
            instructor.StopRepeatingEmote();
            Lock(ControlTypes::THROTTLE | ControlTypes::STAGING | ControlTypes::THROTTLE_CUT_MAX, kLock);
        });

        TutorialPage* rendezvous = Page("rendezvous", "#autoLOC_308667", {Label(Loc("#autoLOC_308674"))});
        Repeating(rendezvous, "anim_true_smileA", 5.0f);
        rendezvous->SetAdvanceCondition([] { return MapEnabled(); });

        TutorialPage* mapView = Page("mapView", "#autoLOC_308682", {Label(Loc("#autoLOC_308689")), Next("#autoLOC_308690")});
        Repeating(mapView, "anim_idle_lookAround", 5.0f);

        TutorialPage* attitude1 = Page("attitude1", "#autoLOC_308701", {Label(Loc("#autoLOC_308708")), Next("#autoLOC_308709")});
        Repeating(attitude1, "anim_true_nodB", 0.0f);

        TutorialPage* attitude2 = Page("attitude2", "#autoLOC_308719",
                                       {Label(Loc("#autoLOC_308728")), RowBegin(), NormalIcon(), Label(Loc("#autoLOC_308731")), RowEnd(),
                                        Next("#autoLOC_308733")});
        OnEnter(attitude2, [this] {
            instructor.PlayEmoteRepeating("anim_idle_wonder", 3.0f);
            Unlock(kLock);
        });

        TutorialPage* precision = Page("precision", "#autoLOC_308743", {Label(Loc("#autoLOC_308751"))});
        Repeating(precision, "anim_idle_wonder", 3.0f);
        precision->SetAdvanceCondition([this] {
            ReadSeparations();
            return Av() != nullptr && (separation1 <= 100.0 || separation2 <= 100.0) && Av()->orbit().ApA() > 3200000.0;
        });

        TutorialPage* matched = Page("attitude3", "#autoLOC_308769", {Label(Loc("#autoLOC_308776", {hi})), Next("#autoLOC_308777")});
        Repeating(matched, "anim_true_thumbsUp", 0.0f);

        TutorialPage* match = Page("lowerPe3", "#autoLOC_308787",
                                   {Label(Loc("#autoLOC_308794", {c})), Next("#autoLOC_308795", [] { return FlightGlobals::ship_tgtSpeed < 1.0; })});
        Emote(match, "anim_true_thumbUp");

        TutorialPage* close = Page(
            "closeToAsteroid", "#autoLOC_308811",
            {Label(Loc("#autoLOC_308819", {c, Key(GameSettings::TRANSLATE_FWD), c, Key(GameSettings::TRANSLATE_BACK), c,
                                           Key(GameSettings::TRANSLATE_UP), c, Key(GameSettings::TRANSLATE_DOWN), c, Key(GameSettings::TRANSLATE_RIGHT), c,
                                           Key(GameSettings::TRANSLATE_LEFT)})),
             Next("#autoLOC_308820", [] {
                 ITargetable* t = Target();
                 Vessel* other = t != nullptr ? t->GetVessel() : nullptr;
                 return other != nullptr && Av() != nullptr &&
                        Vector3f::Distance(Av()->vesselTransform.position, other->vesselTransform.position) < 10000.0f;
             })});
        Emote(close, "anim_true_smileB");

        TutorialPage* conclusion =
            Page("conclusion", "#autoLOC_308840", {Label(Loc("#autoLOC_308848")), Button(Loc("#autoLOC_308849"), [this] { CompleteTutorial(); })});
        Repeating(conclusion, "anim_idle_wonder", 3.0f);

        AddDeath("#autoLOC_308860", "#autoLOC_308868", "#autoLOC_308869", Loc("#autoLOC_308884"));
        Tutorial->StartTutorial(welcome);
    }
};

// =================================================================================================================================
class TutorialAsteroid2 : public RendezvousLesson {
public:
    TutorialAsteroid2() : RendezvousLesson("TutorialAsteroid2") {}

private:
    Part* claw = nullptr;
    ModuleGrappleNode* grapple = nullptr;

    void OnOnDestroy() override { Unlock("Asteroid1TutorialLock"); }

    // FindObjectOfType<ModuleAsteroid>().GetComponent<Vessel>() == null: the rock is a part of a vessel that is not the rock itself
    static bool Caught() {
        for (Vessel* v : FlightGlobals::VesselsLoaded())
            for (Part* p : v->parts)
                if (p->FindModuleImplementing([](PartModule& m) { return m.ClassName() == "ModuleAsteroid"; }) != nullptr) return p != v->rootPart;
        return false;
    }

    void OnTutorialSetup() override {
        const std::string& hi = tutorialHighlightColorString;
        const std::string& c = tutorialControlColorString;

        TutorialPage* welcome = Page("welcome", "#autoLOC_308926",
                                     {Label(Loc("#autoLOC_308937", {c, hi})), Next("#autoLOC_308938", [this] {
                                          return claw != nullptr && Exists(claw) && grapple != nullptr && grapple->state != "Disabled";
                                      })});
        OnEnter(welcome, [this] {
            instructor.StopRepeatingEmote();
            claw = Av() != nullptr ? FindPart(*Av(), {"GrapplingDevice"}) : nullptr;
            grapple = claw != nullptr ? dynamic_cast<ModuleGrappleNode*>(claw->FindModuleImplementing(
                                            [](PartModule& m) { return dynamic_cast<ModuleGrappleNode*>(&m) != nullptr; }))
                                      : nullptr;
        });

        TutorialPage* deploy = Page("grappleDeploy", "#autoLOC_308955", {Label(Loc("#autoLOC_308962")), Next("#autoLOC_308963")});
        Repeating(deploy, "anim_true_nodB", 5.0f);

        TutorialPage* approach = Page("BeginApproach", "#autoLOC_308974", {Label(Loc("#autoLOC_308981"))});
        Repeating(approach, "anim_idle_lookAround", 5.0f);
        approach->SetAdvanceCondition([] { return Caught(); });

        TutorialPage* caught = Page("asteroidCatched", "#autoLOC_308995", {Label(Loc("#autoLOC_309002", {c, hi, c, hi})), Next("#autoLOC_309003")});
        Repeating(caught, "anim_true_thumbUp", 0.0f);

        TutorialPage* alignment = Page("alignment", "#autoLOC_309013", {Label(Loc("#autoLOC_309024", {c, hi})), Next("#autoLOC_309025")});
        OnEnter(alignment, [this] {
            instructor.PlayEmoteRepeating("anim_idle_wonder", 3.0f);
            if (Av() == nullptr) return;
            Av()->ActionGroups().SetGroup(KSPActionGroup::SAS, false);
            Av()->ActionGroups().SetGroup(KSPActionGroup::RCS, false);
        });

        TutorialPage* turned = Page("attitude3", "#autoLOC_309035", {Label(Loc("#autoLOC_309042")), Next("#autoLOC_309043")});
        Repeating(turned, "anim_true_thumbsUp", 0.0f);

        // FindObjectOfType<ManeuverGizmo>: a node of the flight plan (core has no gizmo object of its own)
        TutorialPage* plan = Page("lowerPe3", "#autoLOC_309053", {Label(Loc("#autoLOC_309060")), Next("#autoLOC_309061")});
        Emote(plan, "anim_true_thumbUp");
        plan->SetAdvanceCondition([] {
            return Av() != nullptr && Av()->patchedConicSolver != nullptr && !Av()->patchedConicSolver->maneuverNodes.empty();
        });

        TutorialPage* close = Page("closeToAsteroid", "#autoLOC_309076", {Label(Loc("#autoLOC_309084")), Next("#autoLOC_309085", [this] {
                                                                             Vessel* v = Av();
                                                                             if (v == nullptr) return false;
                                                                             const bool reaches = ReachesHome(*v);
                                                                             if (v->orbit().referenceBody->isHomeWorld)
                                                                                 Tutorial->GoToNextPage();
                                                                             else if (reaches)
                                                                                 return true;
                                                                             return false;
                                                                         })});
        Emote(close, "anim_true_smileB");

        TutorialPage* conclusion =
            Page("conclusion", "#autoLOC_309137", {Label(Loc("#autoLOC_309146")), Button(Loc("#autoLOC_309147"), [this] { CompleteTutorial(); })});
        OnEnter(conclusion, [this] {
            instructor.PlayEmoteRepeating("anim_idle_wonder", 3.0f);
            Unlock("Asteroid1TutorialLock");
        });

        AddDeath("#autoLOC_309158", "#autoLOC_309166", "#autoLOC_309167", "Died");
        Tutorial->StartTutorial(welcome);
    }

    static bool ReachesHome(Vessel& v) {
        auto home = [](const Orbit* o) { return o != nullptr && o->referenceBody != nullptr && o->referenceBody->isHomeWorld; };
        if (v.patchedConicSolver == nullptr) return false;
        const auto& list = v.patchedConicSolver->maneuverNodes;
        for (std::size_t i = list.size(); i-- > 0;) {
            const ManeuverNode& n = *list[i];
            if (n.UT < Planetarium::GetUniversalTime()) continue;
            const Orbit* next = n.nextPatch.get();
            if (home(n.patch.get()) || home(next) || (next != nullptr && home(next->nextPatch))) return true;
        }
        return false;
    }
};

}  // namespace

std::unique_ptr<ScenarioModule> MakeTutorialDocking() { return std::make_unique<TutorialDocking>(); }
std::unique_ptr<ScenarioModule> MakeTutorialAsteroid1() { return std::make_unique<TutorialAsteroid1>(); }
std::unique_ptr<ScenarioModule> MakeTutorialAsteroid2() { return std::make_unique<TutorialAsteroid2>(); }

}  // namespace ksp::tutorial
