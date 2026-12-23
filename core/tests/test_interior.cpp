// WP-34a: what golden.wp34a_interior does not cover: the button's tap windows, and the camera switching between kerbals, camera
// points and the flight camera (CameraManager.cs, InternalCameraSwitch.cs) over a Mk1-3 interior of the game data.
#include <memory>
#include <string>
#include <vector>

#include "doctest/doctest.h"

#include "game_root.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/interior/interior_system.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/vessel/vessel.hpp"

using namespace ksp;

TEST_CASE("WP-34a InternalButton: tap inside 0.2 s, a second press inside the next window is a double tap") {
    interior::InternalButton b;
    int down = 0, tap = 0, doubled = 0, dragged = 0;
    b.onDown = [&] { ++down; };
    b.onTap = [&] { ++tap; };
    b.onDoubleTap = [&] { ++doubled; };
    b.onDrag = [&](float, float) { ++dragged; };
    b.MouseDrag(1.0f, 1.0f);  // not held
    CHECK(dragged == 0);
    b.MouseDown(10.0);
    b.MouseDrag(1.0f, 1.0f);
    b.MouseUp(10.05);
    CHECK(down == 1);
    CHECK(tap == 1);
    CHECK(dragged == 1);
    b.Tick(10.1);
    b.MouseDown(10.15);
    CHECK(doubled == 1);
    b.MouseUp(10.2);
    b.Tick(12.0);
    b.MouseDown(13.0);
    b.MouseUp(13.5);  // held too long: no tap
    CHECK(tap == 1);
    b.Tick(14.0);
    b.MouseDown(14.0);
    b.MouseUp(14.01);
    b.Tick(14.5);
    b.MouseDown(14.5);  // the window has passed
    CHECK(doubled == 1);
}

TEST_CASE("WP-34a cameras: kerbals, camera points and back to flight") {
    GameData data;
    GameData::Options o;
    o.gameRoot = ksp::testing::GameRoot();
    data.Load(o);

    Vessel* savedActive = FlightGlobals::ActiveVessel;
    {
        interior::InteriorSystem sys;
        sys.library.Compile(data.database);
        CameraManager manager;
        manager.Awake();
        CameraManager::env.setCameraIVA = [&] { return sys.SetCameraIVA(); };
        CameraManager::env.nextCameraIVA = [&] { sys.NextCameraIVA(); };
        CameraManager::env.leaveInterior = [&] { sys.LeaveInterior(); };

        Vessel vessel;
        vessel.loaded = true;
        Part part;
        part.vessel = &vessel;
        part.fields.CrewCapacity = 3;
        std::vector<std::shared_ptr<ProtoCrewMember>> crew;
        for (const char* n : {"Jeb", "Bill", "Bob"}) {
            crew.push_back(std::make_shared<ProtoCrewMember>(ProtoCrewMember::KerbalType::Crew, n));
            part.protoModuleCrew.push_back(crew.back());
        }
        vessel.parts = {&part};
        vessel.CrewListSetDirty();
        FlightGlobals::ActiveVessel = &vessel;

        const interior::Definition* space = sys.library.Space("Mk1-3");
        REQUIRE(space != nullptr);
        auto model = std::make_shared<interior::InternalModel>();
        model->library = &sys.library;
        model->Instantiate(*space);
        model->Initialize(part);
        model->SpawnCrew();
        part.internalModel = model;
        sys.Request();
        sys.camera.Start();

        using Mode = CameraManager::CameraMode;
        CHECK(manager.currentCameraMode == Mode::Flight);
        REQUIRE(sys.SetCameraIVA());
        CHECK(manager.currentCameraMode == Mode::IVA);
        CHECK(sys.activePart() == &part);
        CHECK(sys.activeKerbal() == crew[0]);
        interior::Pose pose;
        CHECK(sys.CameraPose(pose));
        sys.NextCameraIVA();
        CHECK(sys.activeKerbal() == crew[1]);
        sys.NextCameraIVA();
        sys.NextCameraIVA();
        CHECK(sys.activeKerbal() == crew[0]);
        CHECK(sys.activeKerbalIndex() == 0);

        // a camera point: InternalCameraSwitch's double click, there and back
        interior::InternalButton* windowButton = nullptr;
        for (const auto& b : model->buttons)
            if (b->onDoubleTap) {
                windowButton = b.get();
                break;
            }
        REQUIRE(windowButton != nullptr);
        windowButton->onDoubleTap();
        CHECK(manager.currentCameraMode == Mode::Internal);
        CHECK(sys.CameraPose(pose));
        windowButton->onDoubleTap();
        CHECK(manager.currentCameraMode == Mode::IVA);

        // looking through the same kerbal again leaves the interior (CameraManager.cs:283)
        CHECK(sys.SetCameraIVA(sys.activeKerbal(), true));
        CHECK(manager.currentCameraMode == Mode::Flight);
        CHECK_FALSE(sys.CameraPose(pose));
        CHECK(sys.activePart() == nullptr);

        // a kerbal who leaves frees the seat
        part.RemoveCrewmember(crew[1]);
        CHECK(model->seats[1]->crew == nullptr);
        CHECK_FALSE(model->seats[1]->spawned);
        CHECK(crew[1]->seatIdx == -1);

        sys.Close();
        CHECK_FALSE(sys.requested());
        CameraManager::env.setCameraIVA = nullptr;
        CameraManager::env.nextCameraIVA = nullptr;
        CameraManager::env.leaveInterior = nullptr;
        part.internalModel.reset();
        vessel.parts.clear();
        FlightGlobals::ActiveVessel = savedActive;
        manager.OnDestroy();
    }
}
