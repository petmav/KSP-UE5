set(KSP_LOAD_LOG "${PROJECT_SOURCE_DIR}/testdata/logs/ksp-capture-capture2-final2-KSP.log")

# ---- unit tests (doctest) -------------------------------------------------------------------------------------------
add_executable(kspcore_tests
    test_main.cpp
    test_flight_panels.cpp
    test_map_overlay.cpp  # WP-UE-71
    test_dotnet_number.cpp
    test_dotnet_text.cpp
    test_math.cpp
    test_curves.cpp
    test_config_node.cpp
    test_wp01_misc.cpp
    test_netfx_reference.cpp
    test_celestial.cpp
    test_orbit.cpp
    test_celestial_orbit.cpp
    test_events.cpp
    test_util.cpp
    test_wp51b.cpp
    test_wp03_reference.cpp
    test_patched_conics.cpp
    test_transfer.cpp
    test_timewarp.cpp
    test_terrain.cpp
    test_pqs_quadtree.cpp
    test_terrain_colliders.cpp
    test_pqs_colors.cpp
    test_pqs_ocean.cpp
    test_scatter_stream.cpp
    test_scene_light.cpp
    test_pqs_surface.cpp
    test_pqs_surface_scenes.cpp
    test_ksc_facilities.cpp
    test_partloader.cpp
    test_modules.cpp
    test_part.cpp
    test_resource_flow.cpp
    test_resource_modules.cpp
    test_resource_processing.cpp
    test_deployables.cpp
    test_kerbals.cpp
    test_vessel.cpp
    test_ship_construct.cpp
    test_aero.cpp
    test_engines.cpp
    test_staging.cpp
    test_docking.cpp
    test_free_joints.cpp
    test_thermal.cpp
    test_lighting.cpp
    test_structural_modules.cpp
    test_misc_modules.cpp
    test_deltav.cpp
    test_timing.cpp
    test_physics_world.cpp
    test_vessel_physics.cpp
    test_mu_colliders.cpp
    test_mu_render.cpp
    test_effects.cpp
    test_fx_legacy.cpp
    test_cameras.cpp
    test_cameras_wp47b.cpp
    test_air_fx_wpue65.cpp
    test_interior.cpp
    test_hud_view.cpp
    test_part_shading.cpp
    test_hud_panels.cpp
    test_burn_target.cpp
    test_wheel_models.cpp
    test_wheel_gear.cpp
    test_wheel_visual.cpp
    test_aircraft.cpp
    test_scenery_colliders.cpp
    test_scenery_scenarios.cpp
    test_structure.cpp
    test_structure_events.cpp
    test_swept_joints.cpp
    test_physics_bubble.cpp
    test_physics_bubble_ref.cpp
    test_flight_integrator.cpp
    test_contact_scenarios.cpp
    test_contact_reference.cpp
    test_flight_input_feed.cpp
    test_host_wiring.cpp
    test_debug_cheats.cpp
    test_crew_mass_flight.cpp
    test_vab_launch.cpp
    test_flight_slice.cpp
    test_unique_ids.cpp
    test_part_model_host.cpp
    test_moving_colliders.cpp
    test_fairing_colliders.cpp
    test_flight.cpp
    test_flight2.cpp
    test_flight3.cpp
    test_wp19c_quicksave.cpp
    test_wp19c_registry.cpp
    test_wp19c_flows.cpp
    test_command.cpp
    test_science.cpp
    test_biome_map.cpp
    test_commnet.cpp
    test_editor.cpp
    test_science_dialog.cpp
    test_editor_fsm.cpp
    test_tutorial_frame.cpp  # WP-57a
    test_compound_editor.cpp
    test_progress.cpp
    test_contracts.cpp
    test_serenity.cpp
    test_robotics.cpp
    test_robotics_controller.cpp
    test_robotics_joint.cpp
    test_robotics_derived.cpp
    test_robotics_behaviour.cpp
    test_robotics_controller_derived.cpp
    test_servo_backend.cpp
    test_servo_scenarios.cpp
    test_fineprint.cpp
    test_fineprint2.cpp
    test_fineprint3.cpp
    test_space_objects.cpp
    test_space_objects_host.cpp  # WP-38e
    test_space_object_flight.cpp  # WP-09b
    test_space_center.cpp
    test_missions.cpp
    test_missions_runtime.cpp
    test_missions2.cpp
    test_missions3.cpp
    test_mission_system.cpp
    test_mission_spawn.cpp
    test_mission_setup.cpp
    test_node_library.cpp
    test_inventory.cpp
    test_inventory_rules.cpp
    test_construction.cpp
    test_inventory_ui.cpp
    test_inventory_deploy.cpp
    test_inventory_misc.cpp
    test_construction_flow.cpp
    test_eva.cpp
    test_eva_motion.cpp
    test_eva_conditions.cpp
    test_eva_misc.cpp
    test_eva_behaviour.cpp
    test_eva_behaviour2.cpp
    test_eva_host.cpp
    test_input.cpp
    test_input_flight.cpp
    test_input_devices.cpp
    test_input_ui.cpp
    test_settings_screen.cpp
    test_wheels.cpp
    test_wheel_modules.cpp
    test_wheel_modules_derived.cpp
    test_wheel_collider.cpp
    test_vessel_wheels.cpp
    test_wheel_damage.cpp
    ${PROJECT_SOURCE_DIR}/tools/golden_runner/sha256.cpp
    test_save.cpp
    test_safe_save.cpp
    test_hygiene.cpp
)
target_link_libraries(kspcore_tests PRIVATE kspcore)
ksp_set_build_flags(kspcore_tests)
target_include_directories(kspcore_tests PRIVATE ${PROJECT_SOURCE_DIR}/third_party ${PROJECT_SOURCE_DIR}/tools/golden_runner ${PROJECT_SOURCE_DIR}/tools/wp12d
                           ${PROJECT_SOURCE_DIR}/tools/support)
target_compile_definitions(kspcore_tests PRIVATE KSPCORE_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           KSPCORE_HARNESS_DIR="${KSP_HARNESS_DIR}" KSPCORE_PROJECT_ROOT="${KSP_PROJECT_ROOT}"
                           KSPCORE_DATA_DIR="${PROJECT_SOURCE_DIR}/data"
                           KSPCORE_TESTDATA_DIR="${PROJECT_SOURCE_DIR}/testdata"
                           KSPCORE_DEFAULT_GAME_ROOT="${KSP_GAMEDATA_ROOT}")
# The unit suite (~860 doctest cases, one process, ~3 min) is split into fixed-size shards by case index (this doctest
# has no --shard-count; -f/-l take the 1-based range of the filtered, in-file-order list) so `ctest -j` overlaps them.
# The last shard is open-ended, so cases added later are never skipped. Cases must not share state across shards
# (tests/test_hygiene.cpp, unique temp dirs). Whole suite in one process:  kspcore_tests
set(KSP_UNIT_SHARDS 8)
set(KSP_UNIT_SHARD_SIZE 120)
math(EXPR _last_shard "${KSP_UNIT_SHARDS} - 1")
foreach(shard RANGE 0 ${_last_shard})
    math(EXPR _first "${shard} * ${KSP_UNIT_SHARD_SIZE} + 1")
    math(EXPR _last "(${shard} + 1) * ${KSP_UNIT_SHARD_SIZE}")
    if(shard EQUAL _last_shard)
        add_test(NAME unit.shard.${shard} COMMAND kspcore_tests -f=${_first})
    else()
        add_test(NAME unit.shard.${shard} COMMAND kspcore_tests -f=${_first} -l=${_last})
    endif()
    set_tests_properties(unit.shard.${shard} PROPERTIES LABELS unit TIMEOUT 1200)
endforeach()
if(KSPCORE_PCH)
    # doctest + nlohmann + the std/ksp headers most test files include (tests/pch.hpp). test_main.cpp defines
    # DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN before including doctest, so it must not get the PCH.
    target_precompile_headers(kspcore_tests PRIVATE pch.hpp)
    set_source_files_properties(test_main.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endif()
# WP-FIX-20 / WP-FIX-21: the thrust, gimbal, RCS and intake transforms of the parts' models against the tables of core/data, bit for bit; here with the models of the
# repository, by hand with an install's
add_executable(model_transforms ${PROJECT_SOURCE_DIR}/tools/wpfix20/model_transforms.cpp)
target_link_libraries(model_transforms PRIVATE kspcore)
ksp_set_build_flags(model_transforms)
target_include_directories(model_transforms PRIVATE ${PROJECT_SOURCE_DIR}/third_party ${PROJECT_SOURCE_DIR}/tools/support)
add_test(NAME tools.wpfix21_model_and_table COMMAND model_transforms ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_BINARY_DIR}/model_transforms_work ${CMAKE_CURRENT_SOURCE_DIR}/data)
if(KSPCORE_BUILD_DEV_TOOLS)
# WP-PERF-1: per-frame timing of the flight host (tools/perf/frame_bench.py runs it; not a test)
add_executable(frame_bench ${PROJECT_SOURCE_DIR}/tools/perf/frame_bench.c capi/hud_probe.cpp)
target_include_directories(frame_bench PRIVATE ${PROJECT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/capi)
target_link_libraries(frame_bench PRIVATE kspcore)
target_compile_definitions(frame_bench PRIVATE KSP_BENCH_HUD_PROBE)
# WP-FIX-17: which colliders of an install's parts move, and by which module (local listing, not a test)
add_executable(collider_motion ${PROJECT_SOURCE_DIR}/tools/wpfix17/collider_motion.cpp)
target_link_libraries(collider_motion PRIVATE kspcore)
ksp_set_build_flags(collider_motion)
target_include_directories(collider_motion PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
# WP-FIX-17: something inside the bays of the real game, before and after they open (by hand, not a test)
add_executable(bays_by_hand ${PROJECT_SOURCE_DIR}/tools/wpfix17/bays_by_hand.c)
target_include_directories(bays_by_hand PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(bays_by_hand PRIVATE kspcore)
# WP-FIX-19: claws, ports and fairings of the real game (by hand, not a test)
add_executable(contacts_by_hand ${PROJECT_SOURCE_DIR}/tools/wpfix19/contacts_by_hand.c)
target_include_directories(contacts_by_hand PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(contacts_by_hand PRIVATE kspcore)
# WP-FIX-26: where the panels of a stock craft's fairing go (by hand, not a test)
add_executable(fairing_dump ${PROJECT_SOURCE_DIR}/tools/wpfix26/fairing_dump.c)
target_include_directories(fairing_dump PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(fairing_dump PRIVATE kspcore)
# WP-12a: the height oracle tools/wp12/pqs_reference.py calls to regenerate tests/data/wp12_reference.json (not a test)
add_executable(wp12_height_oracle ${PROJECT_SOURCE_DIR}/tools/wp12/height_oracle.cpp)
target_link_libraries(wp12_height_oracle PRIVATE kspcore)
ksp_set_build_flags(wp12_height_oracle)
target_include_directories(wp12_height_oracle PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_compile_definitions(wp12_height_oracle PRIVATE KSPCORE_DATA_DIR="${PROJECT_SOURCE_DIR}/data")
# WP-12d: the inputs of tools/wp12d/scatter_reference.py (wp12d_scatter_inputs <out.json>)
add_executable(wp12d_scatter_inputs ${PROJECT_SOURCE_DIR}/tools/wp12d/scatter_inputs.cpp)
target_link_libraries(wp12d_scatter_inputs PRIVATE kspcore)
ksp_set_build_flags(wp12d_scatter_inputs)
target_include_directories(wp12d_scatter_inputs PRIVATE ${PROJECT_SOURCE_DIR}/third_party ${PROJECT_SOURCE_DIR}/tools/wp12d)
target_compile_definitions(wp12d_scatter_inputs PRIVATE KSPCORE_DATA_DIR="${PROJECT_SOURCE_DIR}/data")
# WP-12a: quad build / tree update benchmark (not a test): wp12_bench [repeats]
add_executable(wp12_bench ${PROJECT_SOURCE_DIR}/tools/wp12/bench.cpp)
target_link_libraries(wp12_bench PRIVATE kspcore)
ksp_set_build_flags(wp12_bench)
target_compile_definitions(wp12_bench PRIVATE KSPCORE_DATA_DIR="${PROJECT_SOURCE_DIR}/data")
endif()
# Test hygiene: the cases must not depend on the order they run in (tests/test_hygiene.cpp resets the shared state between cases).
# A full run takes ~2 min, so each of three fixed seeds shuffles the whole suite and runs its first 190 cases (a different quarter of
# the suite per seed, ~100 s in all). The complete sweep, any seed:  kspcore_tests --order-by=rand -rs=<seed>
foreach(seed 11 27 42)
    add_test(NAME unit.random_order.${seed} COMMAND kspcore_tests --order-by=rand -rs=${seed} -f=1 -l=190)
    set_tests_properties(unit.random_order.${seed} PROPERTIES LABELS unit TIMEOUT 600)
endforeach()
# WP-31 data gate: ROSTER of every save in testdata / harness/inputs, experience recomputed from the raw flight logs (also part of `unit`)
add_test(NAME data.roster_experience COMMAND kspcore_tests "-tc=WP-31 data gate*")
# WP-29a: the VPP wheel core and KSPWheelController against the independent Python reference (tools/wp29a/vpp_reference.py): 0 ULP
add_test(NAME wheels.vpp COMMAND kspcore_tests "-tc=WP-29a*")
set_tests_properties(wheels.vpp PROPERTIES LABELS unit TIMEOUT 600)
# WP-29b: the wheel part modules against the independent Python reference (tools/wp29b/wheel_reference.py): 0 ULP
add_test(NAME wheels.modules COMMAND kspcore_tests "-tc=WP-29b*")
set_tests_properties(wheels.modules PROPERTIES LABELS unit TIMEOUT 900)
# WP-29c: the native WheelCollider against the independent Python reference (tools/wp29c/suspension_reference.py, 0 ULP), the vessel
# integration, the physics-warp substeps and the rover scenarios
add_test(NAME wheels.native COMMAND kspcore_tests "-tc=WP-29c*")
set_tests_properties(wheels.native PROPERTIES LABELS unit TIMEOUT 900)
add_test(NAME wheels.geometry COMMAND kspcore_tests "-tc=WP-29d*")
set_tests_properties(wheels.geometry PROPERTIES LABELS unit TIMEOUT 1800)
# WP-29e: the wheel package leftovers: the retracted gear's stand-in sphere on the runway, the colliders under the suspension following it (the
# Transform writes of UpdateVisualWheel against tools/wp29e/visual_reference.py), getLowestPoint's wheel corrections, the brake freeze
# WP-29f: the wheel damage routes, the persisted suspension positions, the part types no stock craft carries
add_test(NAME wheels.damage COMMAND kspcore_tests "-tc=WP-29f*")
set_tests_properties(wheels.damage PROPERTIES LABELS unit TIMEOUT 1800)
add_test(NAME wheels.leftovers COMMAND kspcore_tests "-tc=WP-29e*")
set_tests_properties(wheels.leftovers PROPERTIES LABELS unit TIMEOUT 1800)
# WP-52: Breaking Ground robotics (servos, controller) against the independent Python reference (tools/wp52/servo_reference.py): 0 ULP
add_test(NAME robotics COMMAND kspcore_tests "-tc=WP-52*")
set_tests_properties(robotics PROPERTIES LABELS unit TIMEOUT 900)
set_tests_properties(data.roster_experience PROPERTIES LABELS data TIMEOUT 600)

# ---- portable libm vs the real VS2013 / UCRT DLLs (Windows only; skips elsewhere): 300k inputs per function
add_test(NAME libm.portable_vs_dll COMMAND libm_check 300000)
set_tests_properties(libm.portable_vs_dll PROPERTIES LABELS libm TIMEOUT 300)

# ---- C ABI consumers: a pure C program, and a C++ program built with Unreal's flags (/GR-, _HAS_EXCEPTIONS=0,
# /fp:fast) against include/kspcore/kspcore_c.h only. They prove the header is C, the lib links under UE's settings and
# the consumer's flags do not change kspcore's results.
add_executable(capi_c capi/capi_c_test.c)
target_include_directories(capi_c PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_c PRIVATE kspcore)
add_executable(capi_ue_like capi/capi_ue_like.cpp)
target_include_directories(capi_ue_like PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_ue_like PRIVATE kspcore)
if(MSVC)
    target_compile_options(capi_ue_like PRIVATE /GR- /EHs-c- /fp:fast /W4)
    target_compile_definitions(capi_ue_like PRIVATE _HAS_EXCEPTIONS=0)
endif()
add_test(NAME capi.c COMMAND capi_c ${KSP_HARNESS_DIR}/inputs/Physics.cfg ${PROJECT_SOURCE_DIR}/data/terrain)
add_test(NAME capi.ue_like COMMAND capi_ue_like ${KSP_HARNESS_DIR}/inputs/Physics.cfg ${PROJECT_SOURCE_DIR}/data/terrain)
# WP-UE-01: the ctest twin of the Unreal automation test KspUe5.Bridge.JoltStep. The same test-ABI entry (kspcore_test.h) steps a
# Jolt scenario; the hash goes to <build>/kspcore_jolt_step.txt, which the Unreal test reads and compares with its own.
add_executable(capi_jolt_step capi/capi_jolt_step.c)
target_include_directories(capi_jolt_step PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_jolt_step PRIVATE kspcore)
add_test(NAME capi.jolt_step COMMAND capi_jolt_step ${CMAKE_BINARY_DIR}/kspcore_jolt_step.txt 200)

# WP-UE-10: the "part models" calls of kspcore_game.h from a pure C program: every part's rig (PartLoader.CompileModel's hierarchy) against
# the .mu files it names, loaded through kspcore_model.h (name, parent and local transform of every node). On the mirror the parts with a
# reduced model (tests/data/mucollider) have a rig.
add_executable(capi_part_rig capi/capi_part_rig.c)
target_include_directories(capi_part_rig PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_part_rig PRIVATE kspcore)
add_test(NAME capi.part_rig
         COMMAND capi_part_rig ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${CMAKE_CURRENT_BINARY_DIR}/capi_part_rig_work/ksp/saves)
set_tests_properties(capi.part_rig PROPERTIES LABELS capi TIMEOUT 600)

# WP-UE-05: kspcore_model.h compiled as C (plain C program over the model ABI), and the local stock sweep tool (tools/wpue05/sweep_stock.py runs it)
add_executable(capi_model_c capi/model_c_test.c)
target_include_directories(capi_model_c PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_model_c PRIVATE kspcore)
add_test(NAME capi.model_c COMMAND capi_model_c ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue05/syn_v5_full.mu 8)
add_executable(mu_sweep capi/mu_sweep.cpp)
target_include_directories(mu_sweep PRIVATE ${PROJECT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mu_sweep PRIVATE kspcore)
# WP-UE-05: the .mu render reader, the C ABI of kspcore_model.h and the texture headers against the independent Python reference
add_test(NAME model.reader COMMAND kspcore_tests "-tc=WP-UE-05*")
set_tests_properties(model.reader PROPERTIES LABELS unit TIMEOUT 600)

# WP-UE-02: the game host through the C ABI v2, pure C: PhysProf-M2 launched from the KSC LaunchPad as capture C10 flew it (keys Z, T, Space in
# the input frame), its ascent compared with KSP's own C10 states (tests/data/c10_states.csv, extracted bit for bit from
# harness/captures/out2/aero_forces_vessel.json by tools/wpue02/extract_c10_states.py) at WP-20f's tolerances; writes the final snapshot hash.
add_executable(capi_flight_slice capi/capi_flight_slice.c capi/hud_probe.cpp)
target_include_directories(capi_flight_slice PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_flight_slice PRIVATE kspcore)
set(_slice_work ${CMAKE_CURRENT_BINARY_DIR}/capi_flight_slice_work)
add_test(NAME capi.flight_slice
         COMMAND capi_flight_slice ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_slice_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft ${CMAKE_CURRENT_SOURCE_DIR}/data/c10_states.csv ${_slice_work}/final.hash)
set_tests_properties(capi.flight_slice PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP slice_hash
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-16b: the effects view (kspcore_fx.h) through a scripted Ariane 5 flight, pure C; its dump replayed against the independent Python
# model of KSP's effect classes (tools/wpue16b/fx_reference.py, on tools/wpue16's): 0 ULP.
add_executable(capi_fx capi/capi_fx.c)
target_include_directories(capi_fx PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_fx PRIVATE kspcore)
set(_fx_work ${CMAKE_CURRENT_BINARY_DIR}/capi_fx_work)
file(MAKE_DIRECTORY ${_fx_work})
add_test(NAME capi.fx
         COMMAND capi_fx ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_fx_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Ariane 5.craft" ${_fx_work}/fx_dump.tsv)
set_tests_properties(capi.fx PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP fx_dump ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME capi.fx_reference COMMAND ${Python3_EXECUTABLE} -I
         ${PROJECT_SOURCE_DIR}/tools/wpue16b/fx_reference.py --mirror ${KSP_GAMEDATA_ROOT} --dump ${_fx_work}/fx_dump.tsv)
set_tests_properties(capi.fx_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED fx_dump)
# WP-UE-16c: the legacy fx_* objects, on the stock Kerbal X with the SYNTHETIC prefab data of tests/data/wpue16c (written by
# ue5/Tools/test_extract_fx_particles.py); the reference is tools/wpue16c/legacy_fx.py
# (its own game folder: the two flights run at the same time, and both write saves/fx/persistent.sfs under the parent of the saves folder)
add_test(NAME capi.fx_legacy
         COMMAND capi_fx ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_fx_work}/legacy/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" ${_fx_work}/fx_legacy_dump.tsv ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue16c)
set_tests_properties(capi.fx_legacy PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP fx_legacy_dump ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.fx_legacy_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpue16b/fx_reference.py
         --mirror ${KSP_GAMEDATA_ROOT} --dump ${_fx_work}/fx_legacy_dump.tsv --fx-data ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue16c --legacy-only)
set_tests_properties(capi.fx_legacy_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED fx_legacy_dump)
# WP-UE-16c: the extraction tool's logic on synthetic type trees (no game data)
add_test(NAME tools.ue5_fx_extract COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/../ue5/Tools/test_extract_fx_particles.py
         --mirror ${KSP_GAMEDATA_ROOT} --fixture ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue16c)

# WP-UE-03: the camera domain through the pure-C ABI (kspcore_camera.h, the snapshot's camera block): pose present and KSP's camera rules
# (orbit, zoom, the V mode cycle, commands, the map camera) on PhysProf-M2 on the pad
add_executable(capi_camera capi/capi_camera.c)
target_include_directories(capi_camera PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_camera PRIVATE kspcore)
set(_camera_work ${CMAKE_CURRENT_BINARY_DIR}/capi_camera_work)
add_test(NAME capi.camera
         COMMAND capi_camera ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_camera_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
set_tests_properties(capi.camera PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-47b: the editor and space center cameras through the pure-C ABI
add_executable(capi_scene_cameras capi/capi_scene_cameras.c)
target_include_directories(capi_scene_cameras PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_scene_cameras PRIVATE kspcore)
if(NOT MSVC)
  target_link_libraries(capi_scene_cameras PRIVATE m)
endif()
set(_scene_cameras_work ${CMAKE_CURRENT_BINARY_DIR}/capi_scene_cameras_work)
add_test(NAME capi.scene_cameras
         COMMAND capi_scene_cameras ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_scene_cameras_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
set_tests_properties(capi.scene_cameras PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-34a: the cockpit interiors through the pure-C ABI (kspcore_interior.h) on Kerbal X
add_executable(capi_interior capi/capi_interior.c)
target_include_directories(capi_interior PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_interior PRIVATE kspcore)
set(_interior_work ${CMAKE_CURRENT_BINARY_DIR}/capi_interior_work)
add_test(NAME capi.interior
         COMMAND capi_interior ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_interior_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft")
set_tests_properties(capi.interior PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-02: staging, UI hover, gauges, map key, delta-v, maneuver nodes and conic patches of the game host through the pure-C ABI
add_executable(capi_host capi/capi_host.c)
target_include_directories(capi_host PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_host PRIVATE kspcore)
set(_host_work ${CMAKE_CURRENT_BINARY_DIR}/capi_host_work)
add_test(NAME capi.host
         COMMAND capi_host ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_host_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue02_kerbal_x_stages.csv)
set_tests_properties(capi.host PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-50b: the settings screen through the pure-C ABI; a key rebound in it drives a hosted flight
add_executable(capi_settings_screen capi/capi_settings_screen.c)
target_include_directories(capi_settings_screen PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_settings_screen PRIVATE kspcore)
set(_settings_work ${CMAKE_CURRENT_BINARY_DIR}/capi_settings_work)
add_test(NAME capi.settings_screen
         COMMAND capi_settings_screen ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data
                 ${_settings_work}/ksp/saves "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft")
set_tests_properties(capi.settings_screen PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-17: the scene flow of the shell (menu, flight, quicksave / quickload, pause, revert, main menu, resume) through the C ABI
# WP-FIX-11: ids unique over play sessions, three processes on one save
add_executable(capi_unique_ids capi/capi_unique_ids.c)
target_include_directories(capi_unique_ids PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_unique_ids PRIVATE kspcore)
set(_ids_work ${CMAKE_CURRENT_BINARY_DIR}/capi_unique_ids_work)
foreach(_phase new first second)
  add_test(NAME capi.unique_ids_${_phase}
           COMMAND capi_unique_ids ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_ids_work}/ksp/saves
                   ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft ${_phase})
  set_tests_properties(capi.unique_ids_${_phase} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()
set_tests_properties(capi.unique_ids_new PROPERTIES FIXTURES_SETUP unique_ids_new)
set_tests_properties(capi.unique_ids_first PROPERTIES FIXTURES_REQUIRED unique_ids_new FIXTURES_SETUP unique_ids)
set_tests_properties(capi.unique_ids_second PROPERTIES FIXTURES_REQUIRED unique_ids)
add_executable(capi_scene_flow capi/capi_scene_flow.c)
target_include_directories(capi_scene_flow PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_scene_flow PRIVATE kspcore)
set(_flow_work ${CMAKE_CURRENT_BINARY_DIR}/capi_scene_flow_work)
add_test(NAME capi.scene_flow
         COMMAND capi_scene_flow ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_flow_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft")
set_tests_properties(capi.scene_flow PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-46a: the space center's building screens through the C ABI (kspcore_space_center.h) on a career game
add_executable(capi_space_center capi/capi_space_center.c)
target_include_directories(capi_space_center PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_space_center PRIVATE kspcore)
set(_sc_work ${CMAKE_CURRENT_BINARY_DIR}/capi_space_center_work)
add_test(NAME capi.space_center
         COMMAND capi_space_center ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_sc_work}/ksp/saves
                 ${CMAKE_CURRENT_SOURCE_DIR}/data/wp46a_expected.csv)
set_tests_properties(capi.space_center PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-FIX-12: the game's vessels at the space center (contracts that read them, orbits running on, saves, the ways in and out)
add_executable(capi_space_center_vessels capi/capi_space_center_vessels.c)
target_include_directories(capi_space_center_vessels PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_space_center_vessels PRIVATE kspcore)
set(_scv_work ${CMAKE_CURRENT_BINARY_DIR}/capi_space_center_vessels_work)
file(MAKE_DIRECTORY ${_scv_work})
add_test(NAME capi.space_center_vessels
         COMMAND capi_space_center_vessels ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_scv_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${PROJECT_SOURCE_DIR}/testdata/saves/physprofile/persistent.sfs ${_scv_work})
set_tests_properties(capi.space_center_vessels PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}"
                     FIXTURES_SETUP space_center_vessels_files)
add_test(NAME capi.space_center_vessels_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix12/check_vessels.py
         ${_scv_work}/leaver.tsv ${KSP_HARNESS_DIR}/golden/body_catalog/body_catalog.json ${KSP_HARNESS_DIR}/captures/out2/terrain_height.json)
set_tests_properties(capi.space_center_vessels_reference PROPERTIES LABELS capi FIXTURES_REQUIRED space_center_vessels_files)
# WP-46b: the career keeps its SCENARIO nodes over a flight's saves (career, science, sandbox), with and without a space center visit
add_executable(capi_career_flight capi/capi_career_flight.c)
target_include_directories(capi_career_flight PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_career_flight PRIVATE kspcore)
set(_career_flight_work ${CMAKE_CURRENT_BINARY_DIR}/capi_career_flight_work)
foreach(_phase setup cold)
    add_test(NAME capi.career_flight_${_phase}
             COMMAND capi_career_flight ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data
                     ${_career_flight_work}/ksp/saves "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${_phase})
    set_tests_properties(capi.career_flight_${_phase} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()
set_tests_properties(capi.career_flight_setup PROPERTIES FIXTURES_SETUP career_flight_saves)
set_tests_properties(capi.career_flight_cold PROPERTIES FIXTURES_REQUIRED career_flight_saves)
# WP-46b: what a flight earns (rollout, recovery, science, milestones, exit and VAB); the numbers against an independent Python reference
add_executable(capi_career_earn capi/capi_career_earn.c)
target_include_directories(capi_career_earn PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_career_earn PRIVATE kspcore)
set(_career_earn_work ${CMAKE_CURRENT_BINARY_DIR}/capi_career_earn_work)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME capi.career_earn
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp46b/career_flight_reference.py ${KSP_GAMEDATA_ROOT}/GameData
                 $<TARGET_FILE:capi_career_earn> ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_career_earn_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Science Jr.craft")
set_tests_properties(capi.career_earn PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-46c: the experiment result dialog, the recovery summary, the flight autosave and the editor's part purchase; the numbers against an
# independent Python reference
add_executable(capi_career_dialogs capi/capi_career_dialogs.c)
target_include_directories(capi_career_dialogs PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_career_dialogs PRIVATE kspcore)
set(_career_dialogs_work ${CMAKE_CURRENT_BINARY_DIR}/capi_career_dialogs_work)
add_test(NAME capi.career_dialogs
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp46c/career_dialogs_reference.py ${KSP_GAMEDATA_ROOT}/GameData
                 $<TARGET_FILE:capi_career_dialogs> ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_career_dialogs_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Science Jr.craft")
set_tests_properties(capi.career_dialogs PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-46: the calls of the Unreal shell's career flow (main menu, space center, launch, recovery, tracking station), in its order
add_executable(capi_career_shell capi/capi_career_shell.c)
target_include_directories(capi_career_shell PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_career_shell PRIVATE kspcore)
set(_career_shell_work ${CMAKE_CURRENT_BINARY_DIR}/capi_career_shell_work)
add_test(NAME capi.career_shell
         COMMAND capi_career_shell ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_career_shell_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Jumping Flea.craft" "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft"
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Orbiter One.craft")
set_tests_properties(capi.career_shell PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-46c: the command numbers of the public headers are unique
add_test(NAME capi.command_numbers COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/ci/check_command_numbers.py ${PROJECT_SOURCE_DIR}/include/kspcore)
# WP-UE-02d: a second loaded vessel through the C ABI: decouple by the part action window, momentum and mass over the split against an
# undivided control flight, KSP's two ways of switching, the structure and sound events, the terrain of another body
add_executable(capi_vessel_switch capi/capi_vessel_switch.c)
target_include_directories(capi_vessel_switch PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_vessel_switch PRIVATE kspcore)
set(_switch_work ${CMAKE_CURRENT_BINARY_DIR}/capi_vessel_switch_work)
add_test(NAME capi.vessel_switch
         COMMAND capi_vessel_switch ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_switch_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft")
set_tests_properties(capi.vessel_switch PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-02e: saving in flight, flying a saved vessel again, the switch to an unloaded vessel, the part window's resources
add_executable(capi_flight_followups capi/capi_flight_followups.c)
target_include_directories(capi_flight_followups PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_flight_followups PRIVATE kspcore)
set(_followups_work ${CMAKE_CURRENT_BINARY_DIR}/capi_flight_followups_work)
add_test(NAME capi.flight_followups
         COMMAND capi_flight_followups ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_followups_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft")
set_tests_properties(capi.flight_followups PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-54e: a synthetic mission in the game host: start, craft on the pad, objectives by flying, save, resume, end, score
add_executable(capi_mission capi/capi_mission.c)
target_include_directories(capi_mission PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_mission PRIVATE kspcore)
set(_mission_work ${CMAKE_CURRENT_BINARY_DIR}/capi_mission_work)
add_test(NAME capi.mission
         COMMAND capi_mission ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_mission_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-S.craft ${CMAKE_CURRENT_SOURCE_DIR}/data/wp39c_stations.cfg
                 ${CMAKE_CURRENT_SOURCE_DIR}/../testdata/crew-names/crew_names.cfg)
set_tests_properties(capi.mission PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-02e: two stock docking ports (Aeris 4A's): decouple, dock by their own pull, undock
add_executable(capi_docking capi/capi_docking.c)
target_include_directories(capi_docking PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_docking PRIVATE kspcore)
set(_docking_work ${CMAKE_CURRENT_BINARY_DIR}/capi_docking_work)
add_test(NAME capi.docking
         COMMAND capi_docking ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_docking_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/SPH/Aeris 4A.craft"
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/ComSat Lx.craft")
set_tests_properties(capi.docking PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-FIX-17: a bay's shelf that an animation moves holds a free probe, lets it fall and holds it again, over saves, loads and warps. SYNTHETIC model (written
# by the test, which is its own reduced model folder)
add_executable(capi_moving_colliders capi/capi_moving_colliders.c)
target_include_directories(capi_moving_colliders PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_moving_colliders PRIVATE kspcore)
set(_moving_work ${CMAKE_CURRENT_BINARY_DIR}/capi_moving_colliders_work)
add_test(NAME capi.moving_colliders
         COMMAND capi_moving_colliders ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_moving_work} ${_moving_work}/ksp/saves -)
set_tests_properties(capi.moving_colliders PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-FIX-19: of an engine's variants and a flag's sizes only the chosen one collides: chosen in the editor, launched, saved, loaded. SYNTHETIC models
add_executable(capi_switched_colliders capi/capi_switched_colliders.c)
target_include_directories(capi_switched_colliders PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_switched_colliders PRIVATE kspcore)
set(_switched_work ${CMAKE_CURRENT_BINARY_DIR}/capi_switched_colliders_work)
add_test(NAME capi.switched_colliders
         COMMAND capi_switched_colliders ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_switched_work} ${_switched_work}/ksp/saves -)
set_tests_properties(capi.switched_colliders PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-62: the variants of every part type through kspcore_variants.h, against tools/wpue62/variants_reference.py's own reading of the cfgs
add_executable(capi_variants capi/capi_variants.c)
target_include_directories(capi_variants PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_variants PRIVATE kspcore)
set(_variants_dump ${CMAKE_CURRENT_BINARY_DIR}/capi_variants_dump.tsv)
add_test(NAME capi.variants COMMAND capi_variants ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_variants_dump} ${CMAKE_CURRENT_BINARY_DIR}/capi_variants_work/saves)
set_tests_properties(capi.variants PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP variants_dump ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.variants_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpue62/variants_reference.py
         --mirror ${KSP_GAMEDATA_ROOT} --dump ${_variants_dump})
set_tests_properties(capi.variants_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED variants_dump)
foreach(_case contact_cases fairing)
    add_executable(capi_${_case} capi/capi_${_case}.c)
    target_include_directories(capi_${_case} PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(capi_${_case} PRIVATE kspcore)
    set(_case_work ${CMAKE_CURRENT_BINARY_DIR}/capi_${_case}_work)
    add_test(NAME capi.${_case} COMMAND capi_${_case} ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_case_work} ${_case_work}/ksp/saves -)
    set_tests_properties(capi.${_case} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()
# WP-FIX-26: how fast and where the panels of two stock craft's fairings leave, on the pad, in orbit and in the air
add_executable(capi_fairing_deploy capi/capi_fairing_deploy.c)
target_include_directories(capi_fairing_deploy PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_fairing_deploy PRIVATE kspcore)
set(_deploy_work ${CMAKE_CURRENT_BINARY_DIR}/capi_fairing_deploy_work)
add_test(NAME capi.fairing_deploy
         COMMAND capi_fairing_deploy ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_deploy_work} ${_deploy_work}/ksp/saves ${KSP_HARNESS_DIR}/inputs)
set_tests_properties(capi.fairing_deploy PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-FIX-25: a claw's free pivot, a ship docked to itself, a landed ship that turns with its reaction wheels. SYNTHETIC models
add_executable(capi_free_joints capi/capi_free_joints.c)
target_include_directories(capi_free_joints PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_free_joints PRIVATE kspcore)
set(_joints_work ${CMAKE_CURRENT_BINARY_DIR}/capi_free_joints_work)
add_test(NAME capi.free_joints COMMAND capi_free_joints ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_joints_work} ${_joints_work}/ksp/saves -)
set_tests_properties(capi.free_joints PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_executable(capi_retracted_ladder capi/capi_retracted_ladder.c)
target_include_directories(capi_retracted_ladder PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_retracted_ladder PRIVATE kspcore)
set(_ladder_work ${CMAKE_CURRENT_BINARY_DIR}/capi_retracted_ladder_work)
add_test(NAME capi.retracted_ladder
         COMMAND capi_retracted_ladder ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_ladder_work} ${_ladder_work}/ksp/saves - ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b)
set_tests_properties(capi.retracted_ladder PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-32b: a kerbal leaves the ship, climbs, walks, flies its jetpack and boards again. SYNTHETIC prefab data (tests/data/wp32b, made by
# tools/wp32b/make_test_data.py); the expected numbers are tools/wp32b/reference.py's
add_executable(capi_eva capi/capi_eva.c)
target_include_directories(capi_eva PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_eva PRIVATE kspcore)
set(_eva_work ${CMAKE_CURRENT_BINARY_DIR}/capi_eva_work)
add_test(NAME capi.eva
         COMMAND capi_eva ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b ${_eva_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft")
set_tests_properties(capi.eva PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-32c: a hatch with another part in its way (the pods of data/wp32b/hatch and capped)
foreach(_h hatch capped)
    add_test(NAME capi.eva_${_h}
             COMMAND capi_eva ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b/${_h} ${CMAKE_CURRENT_BINARY_DIR}/capi_eva_${_h}_work/ksp/saves
                     "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b - ${_h})
    set_tests_properties(capi.eva_${_h} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()
# WP-32b: the expected numbers follow from the part configs, Physics.cfg and the C# formulas; the extraction tool on synthetic type trees
# the same on any kerbals and any pod (tools/wp32b/eva_real.py): stand-ins whose ladder is only at the hatch; and the kerbals extracted from the
# user's game copy (tools/wp32b/extract_eva_kerbals.py), skipped where they are not (CI). KSP_GAMEDATA_ROOT = a real game: with its own pod
set(KSP_EXTRACTION_ROOT "${PROJECT_SOURCE_DIR}/../ue5/GameAssets" CACHE PATH "data extracted from the game copy, never committed: eva/kerbals.json")
add_test(NAME capi.eva_pod
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp32b/eva_real.py --exe $<TARGET_FILE:capi_eva> --work ${CMAKE_CURRENT_BINARY_DIR}/capi_eva_pod_work
                 --extraction-root ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b)
add_test(NAME capi.eva_real
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp32b/eva_real.py --exe $<TARGET_FILE:capi_eva> --work ${CMAKE_CURRENT_BINARY_DIR}/capi_eva_real_work
                 --game ${KSP_GAMEDATA_ROOT} --extraction-root ${KSP_EXTRACTION_ROOT})
set_tests_properties(capi.eva_pod capi.eva_real PROPERTIES LABELS capi TIMEOUT 1800 SKIP_RETURN_CODE 77)
add_test(NAME tools.eva_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp32b/reference.py --check)
add_test(NAME tools.eva_extract COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp32b/test_extract_eva_kerbals.py)
# WP-FIX-16: the sim destroyed in every scene, the game shut down and started again in one process, twice; each start reaches the same states
add_executable(capi_lifetime capi/capi_lifetime.c)
target_include_directories(capi_lifetime PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_lifetime PRIVATE kspcore)
# what the process-wide statics of the headers still hold once the sim is gone. Not on MSVC: its symbol names carry the access, so the
# generated file, which opens the private members, would look at other variables there
if(NOT MSVC)
    set(_probe ${CMAKE_CURRENT_BINARY_DIR}/lifetime_probe.cpp)
    file(GLOB_RECURSE _probe_headers CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/include/ksp/*.hpp)
    add_custom_command(OUTPUT ${_probe} COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix16/static_probe.py ${PROJECT_SOURCE_DIR}/include ${_probe}
                       DEPENDS ${PROJECT_SOURCE_DIR}/tools/wpfix16/static_probe.py ${_probe_headers} VERBATIM)
    target_sources(capi_lifetime PRIVATE ${_probe})
    target_include_directories(capi_lifetime PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
    target_compile_definitions(capi_lifetime PRIVATE KSP_LIFETIME_PROBE)
    set_source_files_properties(${_probe} PROPERTIES COMPILE_OPTIONS "-w")
endif()
add_test(NAME capi.lifetime
         COMMAND capi_lifetime ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b ${CMAKE_CURRENT_BINARY_DIR}/capi_lifetime_work/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft")
set_tests_properties(capi.lifetime PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# the process ends with the sim alive, in flight with a kerbal outside and in the editor: exit() must not destroy what the statics still own
foreach(_c 4 6)
    add_test(NAME capi.lifetime_exit_${_c}
             COMMAND capi_lifetime ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b ${CMAKE_CURRENT_BINARY_DIR}/capi_lifetime_exit_${_c}_work/ksp/saves
                     "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" 0 ${_c})
    set_tests_properties(capi.lifetime_exit_${_c} PROPERTIES LABELS capi TIMEOUT 600 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()
# WP-FIX-16: a launch and a load with a persistent.sfs that is empty, cut off or full of zeros
add_executable(capi_damaged_save capi/capi_damaged_save.c)
target_include_directories(capi_damaged_save PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_damaged_save PRIVATE kspcore)
add_test(NAME capi.damaged_save
         COMMAND capi_damaged_save ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${CMAKE_CURRENT_BINARY_DIR}/capi_damaged_save_work/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft")
set_tests_properties(capi.damaged_save PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-33b: inventories, ground parts and the construction panel in the hosted game; the answers against tools/wp33b/check_inventory.py
add_executable(capi_inventory capi/capi_inventory.c)
target_include_directories(capi_inventory PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_inventory PRIVATE kspcore)
set(_inventory_work ${CMAKE_CURRENT_BINARY_DIR}/capi_inventory_work)
add_test(NAME capi.inventory
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp33b/check_inventory.py --exe $<TARGET_FILE:capi_inventory>
                 --root ${KSP_GAMEDATA_ROOT} --data ${PROJECT_SOURCE_DIR}/data --models ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b
                 --craft "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" --work ${_inventory_work})
set_tests_properties(capi.inventory PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-33c: the held part with no free slot, the repair buttons, the overlap of a ground part; against tools/wp33c/check_full.py
add_executable(capi_inventory_full capi/capi_inventory_full.c)
target_include_directories(capi_inventory_full PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_inventory_full PRIVATE kspcore)
set(_inventory_full_work ${CMAKE_CURRENT_BINARY_DIR}/capi_inventory_full_work)
add_test(NAME capi.inventory_full
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp33c/check_full.py --exe $<TARGET_FILE:capi_inventory_full>
                 --root ${KSP_GAMEDATA_ROOT} --data ${PROJECT_SOURCE_DIR}/data --models ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b
                 --craft "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" --work ${_inventory_full_work})
set_tests_properties(capi.inventory_full PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-33d: building with the mouse in EVA construction
add_executable(capi_construction_mouse capi/capi_construction_mouse.c)
target_include_directories(capi_construction_mouse PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_construction_mouse PRIVATE kspcore)
set(_construction_work ${CMAKE_CURRENT_BINARY_DIR}/capi_construction_mouse_work)
file(MAKE_DIRECTORY ${_construction_work}/saves)
add_test(NAME capi.construction_mouse
         COMMAND capi_construction_mouse ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b ${_construction_work}/saves ${_construction_work})
set_tests_properties(capi.construction_mouse PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-11d: the terrain scatter: the game's setting, the ground below every instance, ids over scene, setting and body changes
add_executable(capi_scatter capi/capi_scatter.c)
target_include_directories(capi_scatter PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_scatter PRIVATE kspcore)
set(_scatter_work ${CMAKE_CURRENT_BINARY_DIR}/capi_scatter_work)
add_test(NAME capi.scatter
         COMMAND capi_scatter ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_scatter_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft")
set_tests_properties(capi.scatter PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-FIX-10: flights that start away from Kerbin (landed, in orbit, across the Mun's sphere of influence), each saved in the middle and flown
# again; the situations come from and the dump is judged by tools/wpfix10/moon_flight_reference.py: an independent two-body and rotation
# calculation on KSP's own body data
add_executable(capi_moon_flight capi/capi_moon_flight.c)
target_include_directories(capi_moon_flight PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_moon_flight PRIVATE kspcore)
set(_moon_work ${CMAKE_CURRENT_BINARY_DIR}/capi_moon_flight_work)
file(MAKE_DIRECTORY ${_moon_work})
set(_moon_reference ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix10/moon_flight_reference.py
                    --catalog ${KSP_HARNESS_DIR}/golden/body_catalog/body_catalog.json)
add_test(NAME capi.moon_flight_cases COMMAND ${_moon_reference} --cases ${_moon_work}/cases.tsv)
set_tests_properties(capi.moon_flight_cases PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP moon_cases)
# ksp_moon_flight(<test name> <craft> <case name prefix> ...): the flights, then <test name>_reference
function(ksp_moon_flight name craft)
    add_test(NAME ${name}
             COMMAND capi_moon_flight ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_moon_work}/${name}/ksp/saves
                     "${KSP_HARNESS_DIR}/inputs/Ships/VAB/${craft}.craft" ${_moon_work}/cases.tsv ${_moon_work}/${name}.tsv ${ARGN})
    set_tests_properties(${name} PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED moon_cases FIXTURES_SETUP ${name}_dump
                         ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
    add_test(NAME ${name}_reference COMMAND ${_moon_reference} --judge ${_moon_work}/cases.tsv --dump ${_moon_work}/${name}.tsv --only ${ARGN})
    set_tests_properties(${name}_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED "moon_cases;${name}_dump")
endfunction()
ksp_moon_flight(capi.moon_flight "Kerbal 1" orbit_ soi_)
ksp_moon_flight(capi.moon_flight_landed "Kerbal 1" land_)
ksp_moon_flight(capi.moon_flight_descent "Two-Stage Lander" descent_)
# WP-UE-14c: "warp to" the maneuver node: speeds up, slows down by itself before the burn, ends on the player's keys
add_executable(capi_warp_to capi/capi_warp_to.c)
target_include_directories(capi_warp_to PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_warp_to PRIVATE kspcore)
set(_warp_to_work ${CMAKE_CURRENT_BINARY_DIR}/capi_warp_to_work)
add_test(NAME capi.warp_to
         COMMAND capi_warp_to ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_warp_to_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft")
set_tests_properties(capi.warp_to PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-07b: the maneuver tool through the C ABI: target list, sliced search, cancel, Create, warp to the departure
add_executable(capi_transfer capi/capi_transfer.c)
target_include_directories(capi_transfer PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_transfer PRIVATE kspcore)
set(_transfer_work ${CMAKE_CURRENT_BINARY_DIR}/capi_transfer_work)
add_test(NAME capi.transfer
         COMMAND capi_transfer ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_transfer_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft")
set_tests_properties(capi.transfer PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-04d: the flight screen data: delta-v follows a burn, part window changes, vessel types, debris orbits
add_executable(capi_flight_data capi/capi_flight_data.c)
target_include_directories(capi_flight_data PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_flight_data PRIVATE kspcore)
set(_flight_data_work ${CMAKE_CURRENT_BINARY_DIR}/capi_flight_data_work)
add_test(NAME capi.flight_data
         COMMAND capi_flight_data ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_flight_data_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Jumping Flea.craft"
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1-5.craft"
                 "${KSP_HARNESS_DIR}/inputs/Ships/SPH/Rocket-power VTOL.craft")
set_tests_properties(capi.flight_data PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-44c: our tracking station in the game host; orbits and recovery funds against tools/wp44c/check_tracking.py
add_executable(capi_tracking_station capi/capi_tracking_station.c)
target_include_directories(capi_tracking_station PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_tracking_station PRIVATE kspcore)
set(_ts_work ${CMAKE_CURRENT_BINARY_DIR}/capi_tracking_station_work)
file(MAKE_DIRECTORY ${_ts_work})
add_test(NAME capi.tracking_station
         COMMAND capi_tracking_station ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_ts_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wp44c/fleet.tsv
                 ${PROJECT_SOURCE_DIR}/testdata/saves/physprofile/persistent.sfs ${_ts_work})
set_tests_properties(capi.tracking_station PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP tracking_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME capi.tracking_station_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp44c/check_tracking.py
         ${CMAKE_CURRENT_SOURCE_DIR}/data/wp44c/fleet.tsv ${_ts_work} ${KSP_GAMEDATA_ROOT})
set_tests_properties(capi.tracking_station_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED tracking_dump)
# WP-UE-04: the view domain (kspcore_view.h) through the pure-C ABI; hud_probe.cpp is its oracle: every value of every view, every frame,
# against the C++ view-models bit for bit
add_executable(capi_view capi/capi_view.c capi/hud_probe.cpp)
target_include_directories(capi_view PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_view PRIVATE kspcore)
set(_view_work ${CMAKE_CURRENT_BINARY_DIR}/capi_view_work)
add_test(NAME capi.view
         COMMAND capi_view ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_view_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
set_tests_properties(capi.view PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-10: the snapshot's node list from a pure C program, applied to the parts' rigs the way the shell does it: Kerbal X on the pad, against
# the expectations of tools/wpue10/model_state_reference.py --craft
add_executable(capi_model_state capi/capi_model_state.c)
target_include_directories(capi_model_state PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_model_state PRIVATE kspcore)
add_test(NAME capi.model_state
         COMMAND capi_model_state ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data
                 ${CMAKE_CURRENT_BINARY_DIR}/capi_model_state_work/ksp/saves "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft"
                 ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue10_kerbal_x_model_state.txt)
set_tests_properties(capi.model_state PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# the C++ twin: the host class driven directly and through the C entry points from C++, same scripted run: the same snapshot hash, and the
# hash file the pure-C test wrote; kspcore_sim_destroy leaves 0 hygiene leaks
add_test(NAME capi.flight_slice_twin COMMAND kspcore_tests "-tc=WP-UE-02 flight slice twin*")
set_tests_properties(capi.flight_slice_twin PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED slice_hash
                     ENVIRONMENT "KSPCORE_SLICE_TWIN=1;KSPCORE_SLICE_HASH_FILE=${_slice_work}/final.hash")

# ---- golden gates: golden_runner writes candidates, harness/compare/compare.py judges them -----------------------------
# ksp_golden_gate(<test name> <runner dataset> [GOLDEN <file>] [TOL <file>] [TABLES <t1,t2>] [KEYS <t:c1,c2/...>]
#                 [KEEP_ROWS <rowspec>] [DROP_ROWS <rowspec>] [KEEP_ROWS_FILE <json>] [DROP_KEYS_FILE <json>]
#                 [RENUMBER <t:col:groupcol/...>] [DROP_HEX] [COLUMNS <t:c1,c2/...>] [DROP_COLUMNS <t:c1,c2/...>])
#   GOLDEN defaults to harness/golden/<dataset>/<dataset>.json and TOL to harness/compare/tolerances.json.
#   In-game capture files (harness/captures/out, out2) carry `<col>_hex` columns: use DROP_HEX.
#   The filter options (one coherent set, applied by tools/filter_golden.py in a fixed order; grammar, order and the
#   gates using each option: README.md "Golden gate options") restrict the golden copy to the package's scope. Every
#   use must say why next to the gate and in STATUS.md (another package's code, objects that are not the experiment's
#   inputs); never to hide a mismatch. rowspec = t:col=v1|v2+col2^prefix/t2:... (conditions OR'd per table).
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

# WP-21b: stock aircraft: the SPH crafts load, control surfaces / intakes in the module slot, the Aeris 3A on the real KSC runway. The roll test
# dumps the kinematics the lifting surfaces read and their outputs (KSPCORE_AIRCRAFT_DUMP); aircraft.reference recomputes them with the
# independent float64 reference (tools/wp21b/lift_reference.py) and gates the lift-off speed and the climb rate against the law.
add_test(NAME aircraft COMMAND kspcore_tests "-tc=WP-21b*")
set_tests_properties(aircraft PROPERTIES LABELS unit TIMEOUT 1800 FIXTURES_SETUP aircraft_states
                     ENVIRONMENT "KSPCORE_AIRCRAFT_DUMP=${CMAKE_CURRENT_BINARY_DIR}/aircraft_states.json")
add_test(NAME aircraft.reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp21b/lift_reference.py
         --states ${CMAKE_CURRENT_BINARY_DIR}/aircraft_states.json)
set_tests_properties(aircraft.reference PROPERTIES LABELS unit TIMEOUT 300 FIXTURES_REQUIRED aircraft_states)
# WP-07b: the maneuver tool's numbers against an independent reference written from the C# (tools/wp07b/transfer_reference.py)
add_test(NAME transfer COMMAND kspcore_tests "-tc=WP-07b*")
set_tests_properties(transfer PROPERTIES LABELS unit TIMEOUT 900 FIXTURES_SETUP transfer_dump
                     ENVIRONMENT "KSPCORE_TRANSFER_DUMP=${CMAKE_CURRENT_BINARY_DIR}/transfer_dump.json")
add_test(NAME transfer.reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp07b/transfer_reference.py
         --bodies ${KSP_HARNESS_DIR}/golden/serialized/celestial_bodies.serialized.json
         --dump ${CMAKE_CURRENT_BINARY_DIR}/transfer_dump.json)
set_tests_properties(transfer.reference PROPERTIES LABELS unit TIMEOUT 900 FIXTURES_REQUIRED transfer_dump)
# wpfix9: harness/compare/compare.py fails on candidate rows the golden lacks unless the table is in its ALLOWED_EXTRA_ROWS allow-list
# with exactly that count (synthetic files: a bogus extra row must fail, the listed counts must pass).
add_test(NAME compare.extra_rows COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/ci/test_compare_extra_rows.py)
set_tests_properties(compare.extra_rows PROPERTIES LABELS golden TIMEOUT 120)
set(KSP_CANDIDATE_DIR "${CMAKE_BINARY_DIR}/candidate")
set(KSP_CAPTURES_DIR "${KSP_HARNESS_DIR}/captures/out")
set(KSP_CAPTURES2_DIR "${KSP_HARNESS_DIR}/captures/out2")  # batch 2 (C4, C5, C6, C8, C9, C10, terrain)
set(KSP_CAPTURE_TOL "${CMAKE_CURRENT_SOURCE_DIR}/tolerances_capture.json")

function(ksp_golden_gate name dataset)
    cmake_parse_arguments(G "DROP_HEX"
        "GOLDEN;TOL;TABLES;KEYS;KEEP_ROWS;DROP_ROWS;KEEP_ROWS_FILE;DROP_KEYS_FILE;RENUMBER;COLUMNS;DROP_COLUMNS" "" ${ARGN})
    if(G_DROP_HEX)
        set(drop ON)
    else()
        set(drop OFF)
    endif()
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:golden_runner>
            -DDATASET=${dataset}
            -DNAME=${name}
            -DHARNESS=${KSP_HARNESS_DIR}
            -DOUT=${KSP_CANDIDATE_DIR}
            -DPYTHON=${Python3_EXECUTABLE}
            -DGOLDEN=${G_GOLDEN}
            -DTOL=${G_TOL}
            -DTABLES=${G_TABLES}
            "-DCOLUMNS=${G_COLUMNS}"
            -DDROP_HEX=${drop}
            "-DKEYS=${G_KEYS}"
            "-DKEEP_ROWS=${G_KEEP_ROWS}"
            "-DDROP_ROWS=${G_DROP_ROWS}"
            "-DKEEP_ROWS_FILE=${G_KEEP_ROWS_FILE}"
            "-DDROP_KEYS_FILE=${G_DROP_KEYS_FILE}"
            "-DRENUMBER=${G_RENUMBER}"
            "-DDROP_COLUMNS=${G_DROP_COLUMNS}"
            -DFILTER=${PROJECT_SOURCE_DIR}/tools/filter_golden.py
            -P ${PROJECT_SOURCE_DIR}/cmake/RunGolden.cmake)
    set_tests_properties(${name} PROPERTIES LABELS golden TIMEOUT 900 RUN_SERIAL TRUE)
endfunction()

# WP-01 maths: double maths vs the harness golden (runtime-independent, CAPTURE-SPEC C7); Unity float32 maths vs the
# in-game capture (Mono float semantics; the harness's .NET float32 rows are not in-game truth).
ksp_golden_gate(golden.math_shim.f64 math_shim TABLES f64)
ksp_golden_gate(capture.math_shim.f32 math_shim GOLDEN ${KSP_CAPTURES_DIR}/math_shim_mono.json TABLES f32 DROP_HEX
                TOL ${KSP_CAPTURE_TOL})
# WP-01 runtime layer: System.Math, float32 evaluation, conversions, formatting, parsing, System.Random under Mono
ksp_golden_gate(capture.libm_mono libm_mono GOLDEN ${KSP_CAPTURES_DIR}/libm_mono.json DROP_HEX TOL ${KSP_CAPTURE_TOL})
# WP-01 UnityEngine.Random + KSPRandom vs the in-game capture (C2)
ksp_golden_gate(capture.unity_random unity_random GOLDEN ${KSP_CAPTURES_DIR}/unity_random.json DROP_HEX TOL ${KSP_CAPTURE_TOL}
                TABLES seeds,states,value,range_f,range_i,vec,edge,trace,trace_int,trace_vec,ksp_random)
# WP-02 ConfigNode
ksp_golden_gate(golden.confignode_roundtrip confignode_roundtrip)
# WP-01 FloatCurve / AnimationCurve (harness golden == native Unity, CAPTURE-SPEC C1: 0 ULP)
ksp_golden_gate(golden.curves_eval curves_eval)
# WP-07 Orbit: every table of the orbit_propagation golden (cases, state_at_ut, from_state_vectors, state_vector_cases,
# kepler); harness tolerances unchanged. patched_conics (same generator, separate file) is the WP-08 gate.
ksp_golden_gate(golden.orbit_propagation orbit_propagation)

# WP-09 PhysicsGlobals: every field after level0 prefab + Physics.cfg (harness golden, exact text and values)
ksp_golden_gate(golden.physics_constants physics_constants)
# WP-09 PhysicsGlobals.DragCurveValue (managed float code) vs the in-game Mono capture of the aero_forces table
ksp_golden_gate(capture.physics_drag_curve physics_drag_curve GOLDEN ${KSP_CAPTURES_DIR}/aero_forces_mono.json
                TABLES drag_curve_value DROP_HEX TOL ${KSP_CAPTURE_TOL})
# WP-09 celestial bodies with WP-07's run-time Orbit: every table and column (bodies, orbits incl. the propagated
# meanMotion ... vel_z, atmosphere_profile_1km, body_curves).
ksp_golden_gate(golden.body_catalog body_catalog)
# WP-09 atmosphere: CelestialBody pressure/temperature/density/speed of sound + FlightIntegrator atmosphere helpers
ksp_golden_gate(golden.atmosphere_curves atmosphere_curves)
# WP-08 patched conics: PatchedConics.CalculatePatch chains (encounter, escape, SOI transitions) on the harness's static
# bodies (the runner freezes every body position at the origin, as the harness never moved them); harness tolerances
# unchanged.
ksp_golden_gate(golden.patched_conics patched_conics)
# WP-08 on-rails propagation vs the in-game capture C8 (moving bodies, rotating Planetarium frame, warp 1x-100,000x,
# on-rails SOI transitions). Exclusions (STATUS.md WP-08): samples world_rel_* (floating-origin world positions and the
# vessel transform / localCoM: WP-14/WP-20) and packed/loaded (Vessel state: WP-14/WP-19); initial.note (free text) and
# the inputs the runner reads (initial.req_*; segments.requested_rate is gated since WP-10: it is TimeWarp.warpRates[rate_index]); soi_events rows of the two asteroids (spawned
# by the game's discovery scenario, not capture inputs): only the "HC8 " probes, keyed by (vessel, UT).
ksp_golden_gate(capture.orbit_rails orbit_rails GOLDEN ${KSP_CAPTURES2_DIR}/orbit_rails_ingame.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} KEEP_ROWS "soi_events:vessel^HC8" KEYS "soi_events:vessel,UT"
                COLUMNS "initial:id,body,inclination,eccentricity,semiMajorAxis,LAN,argumentOfPeriapsis,meanAnomalyAtEpoch,epoch,meanMotion,period,ObTAtEpoch,mu,spawned/samples:id,frame,segment,UT,warp_rate,ref_body,updateUT,pos_x,pos_y,pos_z,vel_x,vel_y,vel_z,relpos_at_UT_x,relpos_at_UT_y,relpos_at_UT_z,semiMajorAxis,eccentricity,inclination,LAN,argumentOfPeriapsis,meanAnomalyAtEpoch,epoch,ObT,meanAnomaly,trueAnomaly,update_mode/segments:segment,rate_index,requested_rate,achieved_rate,frames,UT_start,UT_end,Time_fixedDeltaTime,TimeWarp_fixedDeltaTime,timeScale")

# WP-19a on-rails propagation through REAL vessels vs the same in-game capture C8: probes are unloaded, packed Vessels in the FlightGlobals
# registry; every frame runs Planetarium.FixedUpdate, VesselPrecalculate.MainPhysics (OrbitDriver.UpdateOrbit, CalculatePhysicsStats, UpdatePosVel,
# UpdateAcceleration, Vessel.CheckKill) and OrbitDriver.FixedUpdate in the order measured in game; SOI changes come from GameEvents.onVesselSOIChanged.
# Adds to capture.orbit_rails: samples.packed and samples.loaded (Vessel state) for the vessel rows (the two body rows "body:Mun" / "body:Minmus"
# are gated by capture.orbit_rails and dropped here because a body has no Vessel state). Exclusions as in capture.orbit_rails: initial.note, initial.req_*.
ksp_golden_gate(capture.vessel_rails vessel_rails GOLDEN ${KSP_CAPTURES2_DIR}/orbit_rails_ingame.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} KEEP_ROWS "soi_events:vessel^HC8" DROP_ROWS "samples:id^body:" KEYS "soi_events:vessel,UT"
                COLUMNS "initial:id,body,inclination,eccentricity,semiMajorAxis,LAN,argumentOfPeriapsis,meanAnomalyAtEpoch,epoch,meanMotion,period,ObTAtEpoch,mu,spawned/samples:id,frame,segment,UT,warp_rate,ref_body,updateUT,pos_x,pos_y,pos_z,vel_x,vel_y,vel_z,relpos_at_UT_x,relpos_at_UT_y,relpos_at_UT_z,semiMajorAxis,eccentricity,inclination,LAN,argumentOfPeriapsis,meanAnomalyAtEpoch,epoch,ObT,meanAnomaly,trueAnomaly,packed,loaded,update_mode/frames:frame,UT,Zup_X_x,Zup_X_y,Zup_X_z,Zup_Y_x,Zup_Y_y,Zup_Y_z,Zup_Z_x,Zup_Z_y,Zup_Z_z,inverseRotAngle,frame_is_rotating/segments:segment,rate_index,requested_rate,achieved_rate,frames,UT_start,UT_end,Time_fixedDeltaTime,TimeWarp_fixedDeltaTime,timeScale")

# WP-11 terrain: PQS.GetSurfaceHeight for Kerbin and Mun (140,522 samples: 1-degree grids, the 0.01-degree KSC patch,
# the pad) vs the in-game batch-2 capture, plus the per-scene probe heights and the PQS radii. Kept columns: the
# capture's bodies.mod_count/isStarted/isActive and scene_probe.has_pqs/isStarted/isActive/mod_count/ut/go_active are
# scene state of the running game (Kerbin's runtime stack also holds 9 PQSCity2 set-dressing objects spawned by the
# space-centre scene code, not by the PQS prefab), and the mods/mod_params/map_assets tables are checked by
# tests/test_terrain.cpp (stack order, prefab fields) instead.
ksp_golden_gate(capture.terrain_height terrain_height GOLDEN ${KSP_CAPTURES2_DIR}/terrain_height.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} TABLES bodies,scene_probe,samples
                COLUMNS "bodies:body,Radius,pqs_radius,radiusMin,radiusMax,ocean,pqs_name/scene_probe:scene,body,h_ksc,h_override_ksc,h_override_0_0")

# GameData corpus: parse + round-trip every cfg/craft in harness/inputs (no golden; self-consistency + no errors)
add_test(NAME corpus.gamedata
    COMMAND golden_runner gamedata --harness ${KSP_HARNESS_DIR} --out ${KSP_CANDIDATE_DIR})
set_tests_properties(corpus.gamedata PROPERTIES LABELS corpus TIMEOUT 900)

# WP-05 part database + WP-06 module host: GameDatabase + PartLoader on the GameData mirror (testdata/GameData-mirror, or the
# real GameData via KSP_GAMEDATA_ROOT / golden_runner --gamedata) vs the in-game capture C9 (captures/out2/part_database.json).
# Bit-exact. Every module of every compiled part is instantiated through the WP-06 module host (AddComponent -> Awake -> Load),
# so module_fields covers EVERY KSPField (cfg-set values, C# initialisers, ported OnAwake/OnLoad results) and the parts table
# gates module_mass / module_cost (IPartMassModifier / IPartCostModifier). Documented scope limits (STATUS.md WP-05, WP-06):
#   DROP_ROWS  the 5 parts PartLoader builds in code from Unity prefabs (EVA kerbals, flag): their base values and modules are
#              Unity-serialized prefab data, not GameData (the 4 DLC-suit error rows ARE gated); assets rows of kind
#              `texture` (renderer/material texture slots: they need the .mu model contents)
#   DROP_KEYS_FILE  individually excluded rows with reasons (tests/data/part_database_exclusions.json): the 18 module_fields
#              rows holding a solar panel pivot's localRotation (a transform inside the .mu model)
#   RENUMBER   assets.idx renumbered per part after dropping the texture rows
#   DROP_COLUMNS  parts.partSize (renderer bounds of the model), variants.materials (model materials)
set(KSP_PREFAB_PARTS "kerbalEVA|kerbalEVAfemale|flag|kerbalEVASlimSuit|kerbalEVASlimSuitFemale")
ksp_golden_gate(capture.part_database part_database GOLDEN ${KSP_CAPTURES2_DIR}/part_database.json DROP_HEX
    TOL ${KSP_CAPTURE_TOL}
    DROP_ROWS "parts:name=${KSP_PREFAB_PARTS}/part_cfg_values:part=${KSP_PREFAB_PARTS}/modules:part=${KSP_PREFAB_PARTS}/module_fields:part=${KSP_PREFAB_PARTS}/module_propellants:part=${KSP_PREFAB_PARTS}/resources:part=${KSP_PREFAB_PARTS}/attach_nodes:part=${KSP_PREFAB_PARTS}/drag_cubes:part=${KSP_PREFAB_PARTS}/variants:part=${KSP_PREFAB_PARTS}/assets:part=${KSP_PREFAB_PARTS}+kind=texture"
    DROP_KEYS_FILE ${CMAKE_CURRENT_SOURCE_DIR}/data/part_database_exclusions.json
    RENUMBER "assets:idx:part"
    DROP_COLUMNS "parts:partSize/variants:materials")
set_tests_properties(capture.part_database PROPERTIES FIXTURES_SETUP partdb)
# WP-15 resource flow: Part.GetResourceMass() (PartResourceList amounts x PartResourceDefinition.density) of every part of the
# 17 crafts of the C5 delta-v capture (table `parts`). The craft files are harness/inputs/Ships (+ analysis/physics/craft for
# PhysProf-M2 / -L2-AS), the capture's own inputs; only the resource_mass column is WP-15's (mass / module_mass belong to WP-13).
# The flow solver itself has no capture yet (STATUS.md WP-15: harness dataset `resource_flow`).
ksp_golden_gate(capture.resource_mass resource_mass GOLDEN ${KSP_CAPTURES2_DIR}/deltav_readout.json DROP_HEX
    TOL ${KSP_CAPTURE_TOL} TABLES parts COLUMNS parts:craft_id,part_index,part,resource_mass)
# WP-18 ship construction: ShipConstruct.GetShipMass (dryMass / fuelMass out parameters) and the per-part masses (Part.mass after
# UpdateMass, module mass) of the 17 crafts of the C5 delta-v capture, built as ShipConstruction.CreateConstructFromTemplate builds
# them (craft file -> KSPUpgradePipeline -> ShipConstruct.LoadShip). Same craft set and inputs as capture.resource_mass. NOT gated:
# craft.total_mass (it adds the editor crew mass, VesselCrewManifest: tests/test_ship_construct.cpp checks it is the no-crew total plus an
# integral multiple of KerbalCrewMass), craft.stage_count / loaded / error (VesselDeltaV, WP-17), parts.inverseStage / decoupleStage /
# activationStage / isEngine / isDecoupler (staging, WP-16 / WP-23).
ksp_golden_gate(capture.ship_construct ship_construct GOLDEN ${KSP_CAPTURES2_DIR}/deltav_readout.json DROP_HEX
    TOL ${KSP_CAPTURE_TOL} TABLES craft,parts
    COLUMNS "craft:craft_id,parts,dry_mass,fuel_mass/parts:craft_id,part_index,part,mass,module_mass")

# WP-16 staging: StageManager (SortIcons / UpdateStageGroups / SetSeparationIndices) and the decoupler modules over the 17 crafts of
# the C5 delta-v capture. Gated columns: craft.stage_count, parts.inverseStage (Part.inverseStage after the editor rebuilt the
# staging sequence) and parts.isDecoupler. decoupleStage / activationStage and the stages / engines tables are VesselDeltaV's (WP-17).
# The craft files are the capture's own inputs (see capture.resource_mass).
ksp_golden_gate(capture.staging_sequence staging_sequence GOLDEN ${KSP_CAPTURES2_DIR}/deltav_readout.json DROP_HEX
    TOL ${KSP_CAPTURE_TOL} TABLES craft,parts
    COLUMNS "craft:craft_id,stage_count/parts:craft_id,part_index,part,inverseStage,isDecoupler")
# GameDatabase load order vs the game's own log of the capture run (every "Load(Audio|Texture|Model): url" and
# "Config(TYPE) url" line, in order). Skipped (exit 0 with a note) when the log is not present.
add_test(NAME capture.gamedatabase_load_order
    COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp05/check_load_log.py
            ${KSP_CANDIDATE_DIR}/part_database/gamedatabase_load.log
            ${KSP_LOAD_LOG})
set_tests_properties(capture.gamedatabase_load_order PROPERTIES LABELS golden FIXTURES_REQUIRED partdb TIMEOUT 300)
# WP-04 save model: Load -> Save round trip of every original save (decompiled/KSP-dev/saves/**/*.sfs, *.craft) and
# stock craft (decompiled/KSP-dev/Ships/**/*.craft); R2 idempotent, R1 byte-identical or every difference documented
# (tools/save_corpus/save_corpus.cpp). No golden dataset: original game data is the reference.
set(KSP_DEV_DIR "${KSP_PROJECT_ROOT}/decompiled/KSP-dev")
if(EXISTS "${KSP_DEV_DIR}/saves")
    add_test(NAME corpus.saves
        COMMAND save_corpus --saves "${KSP_DEV_DIR}/saves" --ships "${KSP_DEV_DIR}/Ships")
    set_tests_properties(corpus.saves PROPERTIES LABELS corpus TIMEOUT 1800)
endif()

# WP-14 vessel model: the assembled-vessel capture C10 (captures/out2/aero_forces_vessel.json). structure: the part tree of the three
# PhysProf crafts assembled into a Vessel; states: the vessel-level atmosphere values + srfSpeed. The parts and aoa_sweep tables are
# the drag-cube pipeline (WP-21). Dropped columns (each documented in STATUS.md "WP-14"):
#   structure.cube_names        cube weights are set by module OnStart logic / DragCubeList.ForceUpdate (WP-21 and the module packages);
#                               the cube NAMES are checked by tests/test_vessel.cpp
#   structure.node_contact_areas  AttachNode.contactArea is written by DragCubeList.SetPartOcclusion (WP-21): gated by
#                               capture.aero_forces_vessel (below), not here
#   states.spd                  input: Vessel.speed is the FlightIntegrator spd copied through ApplyFlightIntegratorAtmosphere, and the
#                               runner feeds it the captured spd, so the column would only compare the capture with itself
#   states.frame, UT, altitude, aoa_deg, srf_velocity_*, ref_up_*  inputs of the experiment or rigid-body state. srf_velocity_* feed
#                               UpdateSurfaceSpeeds; the captured `altitude` (the root part's, not the CoM altitude FlightIntegrator uses)
#                               is only the FALLBACK altitude when the inversion below fails
# What the remaining states columns are (see ds_vessel_state.cpp):
#   staticPressurekPa, staticPressureAtm, atmosphericTemperature  consistency checks, NOT independent gates: they are reproduced from an
#                               altitude recovered by inverting the captured static pressure and a temperature offset recovered by
#                               inverting the captured temperature. The altitude-to-pressure and altitude-to-temperature models are
#                               therefore not gated here (golden.atmosphere_curves gates them).
#   srfSpeed                    output of UpdateSurfaceSpeeds from the captured srf_velocity
#   density, mach, dynamicPressurekPa, pseudoReynolds, pseudoReDragMult  functions of the captured P, T and spd
#   cacheDragCubeMultiplier, parts  PhysicsGlobals.DragCubeMultiplier and vessel.parts.Count of the assembled vessel
ksp_golden_gate(capture.vessel_state vessel_state GOLDEN ${KSP_CAPTURES2_DIR}/aero_forces_vessel.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} TABLES structure,states
                DROP_COLUMNS "structure:cube_names,node_contact_areas/states:frame,UT,altitude,spd,aoa_deg,srf_velocity_x,srf_velocity_y,srf_velocity_z,ref_up_x,ref_up_y,ref_up_z")

# WP-21 aerodynamics (numeric part). One templated port, two float policies (src/aero, ksp/aero/float_eval.hpp):
#   golden.aero_forces       the .NET harness golden, every table (drag_curve_value, cube_inputs, cube_weighted, cube_drag,
#                            drag_chain_kerbin, lifting_surface), computed with aero::NetFloat (per-operation float32 rounding as
#                            RyuJIT does): it proves the operation order of the port against KSP's IL on the rows that have no
#                            in-game capture (drag_chain_kerbin, lifting_surface). harness/compare/tolerances.json unchanged.
#   capture.aero_forces_mono the in-game Mono capture of the drag-cube tables with aero::MonoFloat (the game's policy, production
#                            code). drag_curve_value of the same file stays WP-09's capture.physics_drag_curve.
ksp_golden_gate(golden.aero_forces aero_forces)
ksp_golden_gate(capture.aero_forces_mono aero_forces_mono GOLDEN ${KSP_CAPTURES_DIR}/aero_forces_mono.json
                TABLES cube_inputs,cube_weighted,cube_drag DROP_HEX TOL ${KSP_CAPTURE_TOL})
# WP-21 drag-cube pipeline on the C10 assembled vessels (captures/out2/aero_forces_vessel.json; see ds_aero_forces_vessel.cpp).
#   structure  only node_contact_areas (AttachNode.contactArea from SetPartOcclusion; the capture writes it with 4 significant digits)
#              and the part name; the tree columns are capture.vessel_state's; cube_names is an INPUT here (ModuleJettison WP-26 + the
#              model's jettison transform, ModulePartVariants WP-13 set the weights at flight start)
#   parts      inputs dropped: dragVectorDirLocal_*, dragVectorMag, dynamicPressurekPa (rigidbody velocity); DragVector_* (negated
#              input: -dragVectorDirLocal while rotateDragVector is false); staticPressureAtm (needs
#              the part's world altitude, WP-19/20); exposedArea (the previous physics frame's ExposedArea: UpdateAerodynamics reads it
#              before this frame's SetDrag). The runner does not write any dropped column. 46 gated columns. No row is filtered.
#   aoa_sweep  input dropped: flow_local_* (R(aoa) * dragVectorDirLocal, rotated in game). No row is filtered.
ksp_golden_gate(capture.aero_forces_vessel aero_forces_vessel GOLDEN ${KSP_CAPTURES2_DIR}/aero_forces_vessel.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} TABLES structure,parts,aoa_sweep
                COLUMNS "structure:craft,part_index,part,node_contact_areas"
                DROP_COLUMNS "parts:dragVectorDirLocal_x,dragVectorDirLocal_y,dragVectorDirLocal_z,dragVectorMag,dynamicPressurekPa,staticPressureAtm,exposedArea,DragVector_x,DragVector_y,DragVector_z/aoa_sweep:flow_local_x,flow_local_y,flow_local_z")

# WP-22 CelestialBody.GetAtmoThermalStats / GetFullTemperature(pos) vs the in-game capture C4 (captures/out2/atmosphere_thermal_offsets.json,
# see tools/golden_runner/ds_atmosphere_thermal_offsets.cpp). Only `samples` is compared: `epochs` and `body_epoch` are the engine inputs
# (scaled-space transforms, run-time orbit values), echoed by the runner from the capture itself.
ksp_golden_gate(capture.atmosphere_thermal_offsets atmosphere_thermal_offsets GOLDEN ${KSP_CAPTURES2_DIR}/atmosphere_thermal_offsets.json
                DROP_HEX TOL ${KSP_CAPTURE_TOL} TABLES samples)

# WP-22 FlightIntegrator thermal model vs the in-game capture C6 (captures/out2/thermal_step.json; see tools/golden_runner/ds_thermal_step.cpp,
# its header lists every input taken from the capture). Scope filters, each one for data this package cannot reproduce from the file:
#   vessel  only the atmosphere / thermal scalars recomputed from the frame inputs; the inputs (UT, altitude, srfSpeed, spd, sunDot,
#           atmosphereTemperatureOffset, bodyEmissive/AlbedoFlux, ...) and `solarFlux` (sun-ray distance) are not written
#   part_constants  resource_mass (propellant left after the C10 ascent, not an input of the craft file) is dropped
#   parts   frame 0 of each case (no previous row for the pre-state); columns that are inputs of the step (radiativeArea, exposedArea,
#           thermalMass, ptd_intConductionFlux, ptd_skinConductionFlux: conduction to the 16 unlogged parts) or that need
#           the engine (skinExposedAreaFrac stays: computed); skinThermalMass etc. are computed
ksp_golden_gate(capture.thermal_step thermal_step GOLDEN ${KSP_CAPTURES2_DIR}/thermal_step.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} TABLES vessel,parts,part_constants
                DROP_ROWS "parts:frame=0"
                DROP_KEYS_FILE ${CMAKE_CURRENT_SOURCE_DIR}/data/thermal_step_exclusions.json
                COLUMNS "vessel:case,frame,mach,density,staticPressurekPa,dynamicPressurekPa,atmosphericTemperature,externalTemperature,convectiveCoefficient,convectiveMachLerp,densityThermalLerp,solarFluxMultiplier,backgroundRadiationTemp,backgroundRadiationTempExposed,fi_isAnalytical"
                DROP_COLUMNS "parts:radiativeArea,exposedArea,thermalMass,ptd_intConductionFlux,ptd_skinConductionFlux,ptd_convectionArea,ptd_postShockExtTemp,ptd_brtExposed,ptd_expFlux,ptd_unexpFlux,ptd_sunFlux,ptd_bodyFlux/part_constants:resource_mass")
# WP-23 engines (ModuleEngines / ModuleEnginesFX / MultiModeEngine; see ds_engine_thrust.cpp, ds_engine_deltav.cpp).
#   golden.engine_thrust    the .NET harness golden (harness/golden/engine_thrust): all four tables, every column, computed with
#                           aero::NetFloat (the generator ran KSP's IL on .NET Framework 4.8). harness/compare/tolerances.json unchanged.
#   capture.engine_deltav   the in-game engine rows of the C5 delta-v capture (deltav_readout.json `engines`, Mono float semantics,
#                           aero::MonoFloat = production code). startBurnStage is not gated: it is engine.part.inverseStage
#                           (DeltaVEngineInfo.cs:88), gated by capture.staging_sequence as parts.inverseStage. The other 12 columns
#                           (ispVac, ispASL, ispActual, thrustVac, thrustASL, thrustActual, requiresAir, propellants, part, part_index,
#                           key columns) are ModuleEngines outputs. No row is filtered.
ksp_golden_gate(golden.engine_thrust engine_thrust)

# WP-34a: the cockpit interiors (loading, seats, instruments, nav ball, interior camera) against tools/wp34a/interior_reference.py, the
# cfg files and the decompiled C# computed in Python (tests/data/wp34a_interior.json). Managed float columns 0 ULP; the q* columns
# (Unity's native quaternion functions, computed in double on the Python side) and the camera position: tests/data/wp34a_tolerances.json
ksp_golden_gate(golden.wp34a_interior wp34a_interior GOLDEN ${CMAKE_CURRENT_SOURCE_DIR}/data/wp34a_interior.json
                TOL ${CMAKE_CURRENT_SOURCE_DIR}/data/wp34a_tolerances.json)
# WP-09b: asteroid and comet meshes and colliders of the game's own prefab data (testdata/space_objects/prefabs.cfg) against
# tools/wp09b/reference.py (tests/data/wp09b/space_object_mesh.json): every column 0 ULP, the large arrays as FNV-1a of their bytes
ksp_golden_gate(golden.wp09b_space_object_mesh wp09b_space_object_mesh GOLDEN ${CMAKE_CURRENT_SOURCE_DIR}/data/wp09b/space_object_mesh.json)
add_test(NAME unit.wp09b_reference_files COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp09b/reference.py --check)
set_tests_properties(unit.wp09b_reference_files PROPERTIES TIMEOUT 900)
ksp_golden_gate(capture.engine_deltav engine_deltav GOLDEN ${KSP_CAPTURES2_DIR}/deltav_readout.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} TABLES engines DROP_COLUMNS "engines:startBurnStage")
# WP-17 delta-v calculation (VesselDeltaV / DeltaVStageInfo / DeltaVEngineInfo / DeltaVPartInfo; see ds_deltav_stages.cpp).
#   capture.deltav_stages   the in-game stage readout of the C5 delta-v capture (deltav_readout.json): `stages` (all columns), `totals`
#                           (all columns but calc_events: the number of onDeltaVCalcsCompleted events the capture's own handler saw
#                           after its SetCalcsDirty, not a VesselDeltaV value) and from `parts` the DeltaVPartInfo columns
#                           decoupleStage / activationStage / isEngine (inverseStage, isDecoupler: WP-16, mass columns: WP-18 /
#                           WP-15). Engines are capture.engine_deltav (WP-23). Mono float semantics; no row is filtered.
ksp_golden_gate(capture.deltav_stages deltav_stages GOLDEN ${KSP_CAPTURES2_DIR}/deltav_readout.json DROP_HEX
                TOL ${KSP_CAPTURE_TOL} TABLES stages,totals,parts
                DROP_COLUMNS "totals:calc_events"
                COLUMNS "parts:craft_id,part_index,part,decoupleStage,activationStage,isEngine")

# WP-UE-18: the Kerbal X flown from the pad to orbit by a scripted pilot (capi/kerbalx_pilot.h) that reads only the snapshot and the HUD
# views and acts only through keys; writes the final state hash for the Unreal twin (KspUe5.Slice.KerbalXToOrbit).
add_executable(capi_kerbalx_orbit capi/capi_kerbalx_orbit.c)
target_include_directories(capi_kerbalx_orbit PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_kerbalx_orbit PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_kerbalx_orbit PRIVATE m)
endif()
set(_orbit_work ${CMAKE_CURRENT_BINARY_DIR}/capi_kerbalx_orbit_work)
file(MAKE_DIRECTORY ${_orbit_work})
add_test(NAME capi.kerbalx_orbit
         COMMAND capi_kerbalx_orbit ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_orbit_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft" ${_orbit_work}/final.hash
                 ${CMAKE_CURRENT_SOURCE_DIR}/data/wp49b/audio_map.json)
set_tests_properties(capi.kerbalx_orbit PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-FIX-14: a flight with saves in it against the same flight without one, every frame: the Kerbal X to orbit (engines on, coast, rails) and
# the rover Bug-E Buggy on the runway (landed). `plain` writes the trace the other two compare themselves with; see capi/capi_save_twin.c.
add_executable(capi_save_twin capi/capi_save_twin.c)
target_include_directories(capi_save_twin PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_save_twin PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_save_twin PRIVATE m)
endif()
set(_twin_work ${CMAKE_CURRENT_BINARY_DIR}/capi_save_twin_work)
foreach(mode plain saves autosave)
  file(MAKE_DIRECTORY ${_twin_work}/${mode})
  add_test(NAME capi.save_twin_${mode}
           COMMAND capi_save_twin ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_twin_work}/${mode}/ksp/saves
                   "${KSP_HARNESS_DIR}/inputs/Ships" ${mode} ${_twin_work}/plain.trace)
  set_tests_properties(capi.save_twin_${mode} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()
set_tests_properties(capi.save_twin_plain PROPERTIES FIXTURES_SETUP save_twin)
set_tests_properties(capi.save_twin_saves capi.save_twin_autosave PROPERTIES FIXTURES_REQUIRED save_twin)

# WP-FIX-20: a stock jet from the runway through the C ABI: air by its intakes, five minutes of flight, closed intakes, the engine's ceiling
add_executable(capi_jet_flight capi/capi_jet_flight.c)
target_include_directories(capi_jet_flight PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_jet_flight PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_jet_flight PRIVATE m)
endif()
set(_jet_work ${CMAKE_CURRENT_BINARY_DIR}/capi_jet_flight_work)
add_test(NAME capi.jet_flight
         COMMAND capi_jet_flight ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_jet_work} ${_jet_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/SPH/Aeris 3A.craft")
set_tests_properties(capi.jet_flight PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-FIX-20: an engine outside the host's table and an RCS block push where their models' transforms are. SYNTHETIC models (written by the test)
add_executable(capi_model_thrust capi/capi_model_thrust.c)
target_include_directories(capi_model_thrust PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_model_thrust PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_model_thrust PRIVATE m)
endif()
set(_thrust_work ${CMAKE_CURRENT_BINARY_DIR}/capi_model_thrust_work)
add_test(NAME capi.model_thrust
         COMMAND capi_model_thrust ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_thrust_work} ${_thrust_work}/ksp/saves -)
set_tests_properties(capi.model_thrust PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-FIX-20: a hook of core/include that nothing in core/src fills fails this until it is filled or in the reviewed list (unset_hooks_allowed.txt)
add_test(NAME tools.wpfix20_unset_hooks COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix20/unset_hooks.py)
# WP-FIX-20: control points and the laboratory's transmission, which did nothing in a hosted flight (src/host/scene_hooks.cpp)
add_executable(capi_scene_hooks capi/capi_scene_hooks.c)
target_include_directories(capi_scene_hooks PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_scene_hooks PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_scene_hooks PRIVATE m)
endif()
set(_hooks_work ${CMAKE_CURRENT_BINARY_DIR}/capi_scene_hooks_work)
add_test(NAME capi.scene_hooks
         COMMAND capi_scene_hooks ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_hooks_work}/ksp/saves -)
set_tests_properties(capi.scene_hooks PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-40d: the editor's action groups, resource amounts, variants, part switches and subassemblies through kspcore_editor.h on the stock craft
# Kerbal X; tools/wp40/vehicle_reference.py reads the craft and the .cfg files itself and checks the dump and the saved craft files.
add_executable(capi_editor_vehicle capi/capi_editor_vehicle.c)
target_include_directories(capi_editor_vehicle PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_editor_vehicle PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_editor_vehicle PRIVATE m)
endif()
set(_vehicle_work ${CMAKE_CURRENT_BINARY_DIR}/capi_editor_vehicle_work)
set(_vehicle_stock "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal X.craft")
file(MAKE_DIRECTORY ${_vehicle_work})
add_test(NAME capi.editor_vehicle
         COMMAND capi_editor_vehicle ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_vehicle_work}/ksp/saves
                 ${_vehicle_work}/dump.tsv ${_vehicle_stock})
set_tests_properties(capi.editor_vehicle PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP vehicle_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.editor_vehicle_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp40/vehicle_reference.py
         --mirror ${KSP_GAMEDATA_ROOT} --craft ${_vehicle_stock} --dump ${_vehicle_work}/dump.tsv --saves ${_vehicle_work}/ksp/saves/wp40d)
set_tests_properties(capi.editor_vehicle_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED vehicle_dump)

# WP-41a: the editor scene (VAB / SPH) through the pure-C ABI of kspcore_editor.h: a rocket and the stock craft Jumping Flea built with mouse and
# keys, edited, saved, loaded, launched, staged, reverted. tools/wp41/editor_reference.py (own .cfg parser, nothing of kspcore) writes where the mouse
# goes (steps) and afterwards checks what the program saw and the files it saved (reference).
add_executable(capi_editor capi/capi_editor.c)
target_include_directories(capi_editor PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_editor PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_editor PRIVATE m)
endif()
set(_editor_work ${CMAKE_CURRENT_BINARY_DIR}/capi_editor_work)
set(_editor_stock "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Jumping Flea.craft")
file(MAKE_DIRECTORY ${_editor_work})
add_test(NAME capi.editor_steps COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp41/editor_reference.py steps
         --mirror ${KSP_GAMEDATA_ROOT} --craft ${_editor_stock} --out ${_editor_work}/steps.tsv)
set_tests_properties(capi.editor_steps PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP editor_steps)
add_test(NAME capi.editor
         COMMAND capi_editor ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_editor_work}/ksp/saves
                 ${_editor_work}/steps.tsv ${_editor_work}/dump.tsv ${_editor_stock})
set_tests_properties(capi.editor PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED editor_steps FIXTURES_SETUP editor_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.editor_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp41/editor_reference.py check
         --mirror ${KSP_GAMEDATA_ROOT} --craft ${_editor_stock} --dump ${_editor_work}/dump.tsv --saves ${_editor_work}/ksp/saves/wp41a)
set_tests_properties(capi.editor_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED editor_dump)
# WP-49b: the clip map reader of ue5/Tools/extract_audio_map.py on synthetic type trees
add_test(NAME tools.ue5_audio_extract COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/../ue5/Tools/test_extract_audio_map.py)
# WP-UE-32: the kerbals' extraction on synthetic type trees; Unreal's animation code, which is plain C++, against poses computed from the same
# made-up kerbals by ue5/Tools/eva_pose_reference.py. With the game's kerbals: eva_pose_check ue5/GameAssets/eva
add_test(NAME tools.ue5_eva_extract COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/../ue5/Tools/test_extract_eva_models.py)
add_executable(eva_pose_check ue5/eva_pose_check.cpp ${PROJECT_SOURCE_DIR}/../ue5/Source/KspShell/KspEvaPose.cpp)
target_include_directories(eva_pose_check PRIVATE ${PROJECT_SOURCE_DIR}/../ue5/Source/KspShell)
target_include_directories(eva_pose_check SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
add_test(NAME ue5.eva_pose_data COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/../ue5/Tools/eva_pose_reference.py --synthetic ${CMAKE_CURRENT_BINARY_DIR}/ue5_eva_pose)
set_tests_properties(ue5.eva_pose_data PROPERTIES FIXTURES_SETUP ue5_eva_pose)
add_test(NAME ue5.eva_pose COMMAND eva_pose_check ${CMAKE_CURRENT_BINARY_DIR}/ue5_eva_pose/eva)
set_tests_properties(ue5.eva_pose PROPERTIES FIXTURES_REQUIRED ue5_eva_pose)
# WP-49b: the sound components against tools/wp49b/audio_reference.py (written from the C#) over one script; synthetic map
add_executable(audio_trace audio/audio_trace.cpp)
target_link_libraries(audio_trace PRIVATE kspcore)
add_test(NAME audio.reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp49b/audio_reference.py
         $<TARGET_FILE:audio_trace> ${CMAKE_CURRENT_SOURCE_DIR}/data/wp49b/audio_map.json
         ${CMAKE_CURRENT_SOURCE_DIR}/data/wp49b/script.txt)
# WP-49b: the same through the C ABI in the game host: a launch, the pad's ambience, staging's sound, pause, the space center
add_executable(capi_audio capi/capi_audio.c)
target_include_directories(capi_audio PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_audio PRIVATE kspcore)
set(_audio_work ${CMAKE_CURRENT_BINARY_DIR}/capi_audio_work)
add_test(NAME capi.audio
         COMMAND capi_audio ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_audio_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wp49b/audio_map.json)
set_tests_properties(capi.audio PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-58: the console and the sounds in the Unreal shell's call order (a sim without a game, then flight and space center)
add_executable(capi_ue_shell capi/capi_ue_shell.c)
target_include_directories(capi_ue_shell PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_ue_shell PRIVATE kspcore)
set(_ue_shell_work ${CMAKE_CURRENT_BINARY_DIR}/capi_ue_shell_work)
add_test(NAME capi.ue_shell
         COMMAND capi_ue_shell ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_ue_shell_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wp49b/audio_map.json)
set_tests_properties(capi.ue_shell PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-46c: the space center with the prefab values extracted from the user's game copy (ue5/Tools/extract_career.py, never committed),
# skipped where they are not (CI); the numbers from that file at run time
add_executable(capi_career_real capi/capi_career_real.c)
target_include_directories(capi_career_real PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_career_real PRIVATE kspcore)
add_test(NAME capi.career_real
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp46c/career_real.py --exe $<TARGET_FILE:capi_career_real>
                 --work ${CMAKE_CURRENT_BINARY_DIR}/capi_career_real_work --game ${KSP_GAMEDATA_ROOT} --data ${PROJECT_SOURCE_DIR}/data
                 --reduced ${CMAKE_CURRENT_SOURCE_DIR}/data "--craft=${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft"
                 --extraction-root ${KSP_EXTRACTION_ROOT})
set_tests_properties(capi.career_real PROPERTIES LABELS capi TIMEOUT 1800 SKIP_RETURN_CODE 77)

# WP-58a: the debug console and the Alt+F12 cheats (kspcore_debug.h); the figures against tools/wp58a/check_debug.py
add_executable(capi_debug capi/capi_debug.c)
target_include_directories(capi_debug PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_debug PRIVATE kspcore)
set(_debug_work ${CMAKE_CURRENT_BINARY_DIR}/capi_debug_work)
file(MAKE_DIRECTORY ${_debug_work})
add_test(NAME capi.debug
         COMMAND capi_debug ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_debug_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft ${_debug_work})
set_tests_properties(capi.debug PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP debug_facts ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.debug_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp58a/check_debug.py
         ${_debug_work} ${KSP_GAMEDATA_ROOT} ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
set_tests_properties(capi.debug_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED debug_facts)

# WP-58b: the contract / kerbal / physics / database screens and the career commands in flight; figures against tools/wp58b/check_screens.py
add_executable(capi_screens capi/capi_screens.c)
target_include_directories(capi_screens PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_screens PRIVATE kspcore)
set(_screens_work ${CMAKE_CURRENT_BINARY_DIR}/capi_screens_work)
file(MAKE_DIRECTORY ${_screens_work})
add_test(NAME capi.screens
         COMMAND capi_screens ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_screens_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${_screens_work})
set_tests_properties(capi.screens PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_SETUP screens_facts ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.screens_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp58b/check_screens.py
         ${_screens_work} ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${KSP_HARNESS_DIR})
set_tests_properties(capi.screens_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED screens_facts)
# WP-FIX-13: a craft on the pad for 10 s, quicksaved, loaded, 10 s more: no part lost, upright, at rest
add_executable(capi_pad_reload capi/capi_pad_reload.c)
target_include_directories(capi_pad_reload PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_pad_reload PRIVATE kspcore)
# ksp_pad_reload(<test name> <craft>)
function(ksp_pad_reload name craft)
    set(_work ${CMAKE_CURRENT_BINARY_DIR}/${name}_work)
    add_test(NAME ${name}
             COMMAND capi_pad_reload ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_work}/ksp/saves
                     "${KSP_HARNESS_DIR}/inputs/Ships/VAB/${craft}.craft")
    set_tests_properties(${name} PROPERTIES LABELS capi TIMEOUT 600 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endfunction()
ksp_pad_reload(capi.pad_reload_two_stage "Two-Stage Lander")
# WP-FIX-18: planes whose struts lie in loops with the joints they stand beside, at the launch site named (they broke apart there before)
function(ksp_plane_reload name craft site)
    set(_work ${CMAKE_CURRENT_BINARY_DIR}/${name}_work)
    add_test(NAME ${name}
             COMMAND capi_pad_reload ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_work}/ksp/saves
                     "${KSP_HARNESS_DIR}/inputs/Ships/SPH/${craft}.craft" whole ${site})
    set_tests_properties(${name} PROPERTIES LABELS capi TIMEOUT 600 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endfunction()
ksp_plane_reload(capi.plane_reload_albatross_runway "Albatross 3" Runway)
ksp_plane_reload(capi.plane_reload_a300_runway "Stearwing A300" Runway)
ksp_plane_reload(capi.plane_reload_a300_pad "Stearwing A300" LaunchPad)
# WP-FIX-18: a craft step by step after its spawn (not a test, only built by name): joint loads and breaks, wheels, ground contacts
add_executable(wpfix18_spawn_probe EXCLUDE_FROM_ALL ${PROJECT_SOURCE_DIR}/tools/wpfix18/spawn_probe.cpp)
target_include_directories(wpfix18_spawn_probe PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(wpfix18_spawn_probe PRIVATE kspcore)
ksp_set_build_flags(wpfix18_spawn_probe)
# WP-FIX-13: the Two-Stage Lander keeps sliding on a slope on Tylo at the speed its legs' tyre curve gives for that slope; the situation and
# the verdict come from tools/wpfix13/tylo_creep_reference.py
set(_tylo_work ${CMAKE_CURRENT_BINARY_DIR}/capi_tylo_creep_work)
file(MAKE_DIRECTORY ${_tylo_work})
set(_tylo_reference ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix13/tylo_creep_reference.py
                    --catalog ${KSP_HARNESS_DIR}/golden/body_catalog/body_catalog.json)
add_test(NAME capi.tylo_creep_cases COMMAND ${_tylo_reference} --cases ${_tylo_work}/cases.tsv)
set_tests_properties(capi.tylo_creep_cases PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP tylo_cases)
add_test(NAME capi.tylo_creep
         COMMAND capi_moon_flight ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_tylo_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Two-Stage Lander.craft" ${_tylo_work}/cases.tsv ${_tylo_work}/dump.tsv slope_)
set_tests_properties(capi.tylo_creep PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED tylo_cases FIXTURES_SETUP tylo_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.tylo_creep_reference
         COMMAND ${_tylo_reference} --judge ${_tylo_work}/dump.tsv --leg ${KSP_GAMEDATA_ROOT}/GameData/Squad/Parts/Utility/landingLegLT-2/landingLegLT-2.cfg
                 --craft "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Two-Stage Lander.craft")
set_tests_properties(capi.tylo_creep_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED "tylo_cases;tylo_dump")

# WP-28c: every stock PartModule with a FixedUpdate / Update of its own is called by the hosted flight, or listed with the reason why not
add_test(NAME tools.wp28c_module_ticks COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp28c/module_ticks.py)
# WP-48a: the committed table of the stock lighting modules (test_lighting.cpp) is what the cfgs give
add_test(NAME tools.wp48a_tables COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp48a/tables_reference.py --check)
# WP-48a: lights, colour changers and status lamps in the hosted game: scripted flights (written by the reference script, with synthetic part
# models) through the C ABI and kspcore_lamps.h, judged by tools/wp48a/lights_reference.py
add_executable(capi_lights capi/capi_lights.c capi/processing_probe.cpp)
target_include_directories(capi_lights PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_lights PRIVATE kspcore)
set(_lights_work ${CMAKE_CURRENT_BINARY_DIR}/capi_lights_work)
file(MAKE_DIRECTORY ${_lights_work})
set(_lights_reference ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp48a/lights_reference.py)
add_test(NAME capi.lights_cases COMMAND ${_lights_reference} --cases ${_lights_work})
set_tests_properties(capi.lights_cases PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP lights_cases)
add_test(NAME capi.lights
         COMMAND capi_lights ${KSP_GAMEDATA_ROOT} ${_lights_work}/data ${_lights_work} ${_lights_work}/ksp/saves ${_lights_work}
                 ${_lights_work}/cases.txt ${_lights_work}/dump.tsv)
set_tests_properties(capi.lights PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED lights_cases FIXTURES_SETUP lights_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.lights_reference COMMAND ${_lights_reference} --judge ${_lights_work}/dump.tsv)
set_tests_properties(capi.lights_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED "lights_cases;lights_dump")
# WP-28c: generators, alternators, converters, drills, radiators, ablators and the science lab in the hosted flight: scripted flights of small
# craft (written by the reference script) through the C ABI, every step recomputed by tools/wp28c/processing_flight_reference.py
add_executable(capi_processing capi/capi_processing.c capi/processing_probe.cpp)
target_include_directories(capi_processing PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_processing PRIVATE kspcore)
set(_processing_work ${CMAKE_CURRENT_BINARY_DIR}/capi_processing_work)
file(MAKE_DIRECTORY ${_processing_work})
set(_processing_reference ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp28c/processing_flight_reference.py)
add_test(NAME capi.processing_cases COMMAND ${_processing_reference} --cases ${_processing_work})
set_tests_properties(capi.processing_cases PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP processing_cases)
add_test(NAME capi.processing
         COMMAND capi_processing ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${_processing_work} ${_processing_work}/ksp/saves ${_processing_work}
                 ${_processing_work}/cases.txt ${_processing_work}/dump.tsv)
set_tests_properties(capi.processing PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED processing_cases FIXTURES_SETUP processing_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.processing_reference COMMAND ${_processing_reference} --judge ${_processing_work}/dump.tsv)
set_tests_properties(capi.processing_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED "processing_cases;processing_dump")

# WP-FIX-21: every stock engine and RCS thruster ignited on a small ship in the hosted flight; force, direction and point of every nozzle recomputed from the cfg
# files by tools/wpfix21/push_reference.py. And a craft with an LV-T45 and one with LV-T30 engines leave the pad.
add_executable(capi_push capi/capi_push.c capi/push_probe.cpp)
target_include_directories(capi_push PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_push PRIVATE kspcore)
set(_push_work ${CMAKE_CURRENT_BINARY_DIR}/capi_push_work)
set(_push_reference ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix21/push_reference.py)
add_test(NAME capi.push_cases COMMAND ${_push_reference} --cases ${_push_work})
set_tests_properties(capi.push_cases PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP push_cases)
add_test(NAME capi.push COMMAND capi_push ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_push_work}/ksp/saves ${_push_work} ${_push_work}/dump.jsonl)
set_tests_properties(capi.push PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED push_cases FIXTURES_SETUP push_dump ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
add_test(NAME capi.push_reference COMMAND ${_push_reference} --judge ${_push_work}/dump.jsonl)
set_tests_properties(capi.push_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED "push_cases;push_dump")
set(_lift_work ${CMAKE_CURRENT_BINARY_DIR}/capi_lift_work)
file(MAKE_DIRECTORY ${_lift_work})
add_test(NAME capi.lift_off
         COMMAND capi_push ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_lift_work}/ksp/saves lift
                 "${_push_work}/ComSat Lx LV-T45.craft" 10 100 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/PT Series Munsplorer.craft" 10 100)
set_tests_properties(capi.lift_off PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED push_cases ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-39c: the communication network in the hosted game (kspcore_commnet.h): a probe behind the Mun, a relay, what is refused without
# contact, science with and without a link, save and load, the network off. The link states are checked against tools/wp39c/check_links.py.
add_executable(capi_commnet capi/capi_commnet.c)
target_include_directories(capi_commnet PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_commnet PRIVATE kspcore)
set(_commnet_work ${CMAKE_CURRENT_BINARY_DIR}/capi_commnet_work)
file(MAKE_DIRECTORY ${_commnet_work})
add_test(NAME capi.commnet
         COMMAND capi_commnet ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_commnet_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Ion-Powered Space Probe.craft"
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Viewmatic Survey Satellite.craft"
                 ${CMAKE_CURRENT_SOURCE_DIR}/data/wp39c_stations.cfg ${_commnet_work}/samples.tsv)
set_tests_properties(capi.commnet PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}"
                     FIXTURES_SETUP commnet_samples)
add_test(NAME capi.commnet_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp39c/check_links.py
         ${_commnet_work}/samples.tsv ${KSP_GAMEDATA_ROOT}/GameData/Squad/Parts/Utility/commDish88-88/commDish88-88.cfg)
set_tests_properties(capi.commnet_reference PROPERTIES LABELS capi FIXTURES_REQUIRED commnet_samples)

# WP-39d: a crewed control point beside the probe (capi_commnet "crew"); the hatch and the kerbals are WP-32b's synthetic stand-ins
set(_commnet_crew_work ${CMAKE_CURRENT_BINARY_DIR}/capi_commnet_crew_work)
file(MAKE_DIRECTORY ${_commnet_crew_work})
add_test(NAME capi.commnet_crew
         COMMAND capi_commnet ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b ${_commnet_crew_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Ion-Powered Space Probe.craft"
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Viewmatic Survey Satellite.craft"
                 ${CMAKE_CURRENT_SOURCE_DIR}/data/wp39c_stations.cfg ${_commnet_crew_work}/samples.tsv crew
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Orbiter 1A.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wp32b)
set_tests_properties(capi.commnet_crew PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-39d: the hosted network with the game's ground stations (tools/wp39c/extract_commnet_homes.py, never committed), skipped without them
add_executable(capi_commnet_real capi/capi_commnet_real.c)
target_include_directories(capi_commnet_real PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_commnet_real PRIVATE kspcore)
add_test(NAME capi.commnet_real
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp39d/commnet_real.py --exe $<TARGET_FILE:capi_commnet_real>
                 --work ${CMAKE_CURRENT_BINARY_DIR}/capi_commnet_real_work --game ${KSP_GAMEDATA_ROOT} --data ${PROJECT_SOURCE_DIR}/data
                 --reduced ${CMAKE_CURRENT_SOURCE_DIR}/data "--craft=${KSP_HARNESS_DIR}/inputs/Ships/VAB/Ion-Powered Space Probe.craft"
                 --extraction-root ${KSP_EXTRACTION_ROOT})
set_tests_properties(capi.commnet_real PROPERTIES LABELS capi TIMEOUT 1800 SKIP_RETURN_CODE 77)

# WP-FIX-23: a program that saves again and again is ended at random moments, 250 times: the save is always whole. See safe_save_kill.cpp.
add_executable(safe_save_kill safe_save_kill.cpp)
target_link_libraries(safe_save_kill PRIVATE kspcore)
ksp_set_build_flags(safe_save_kill)
add_test(NAME safe_save.kill
         COMMAND safe_save_kill ${PROJECT_SOURCE_DIR}/testdata/saves/physprofile/persistent.sfs ${CMAKE_CURRENT_BINARY_DIR}/safe_save_kill_work 250)
set_tests_properties(safe_save.kill PROPERTIES TIMEOUT 600)

# WP-FIX-22: the craft lists and every preset ship of KSP through the C ABI; tools/wpfix22/craft_list_reference.py (own .cfg parser, nothing of
# kspcore) names the ships and checks what the program saw. Data: harness/inputs/Ships and the GameData mirror.
add_executable(capi_craft_list capi/capi_craft_list.c)
target_include_directories(capi_craft_list PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_craft_list PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_craft_list PRIVATE m)
endif()
set(_craft_work ${CMAKE_CURRENT_BINARY_DIR}/capi_craft_list_work)
set(_craft_args ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_craft_work}/ksp/saves ${_craft_work}/plan.tsv)
file(MAKE_DIRECTORY ${_craft_work})
add_test(NAME capi.craft_list_plan COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix22/craft_list_reference.py plan
         --mirror ${KSP_GAMEDATA_ROOT} --ships ${KSP_HARNESS_DIR}/inputs/Ships --out ${_craft_work})
add_test(NAME capi.craft_list COMMAND capi_craft_list ${_craft_args} ${_craft_work}/dump.tsv)
add_test(NAME capi.craft_list_locked COMMAND capi_craft_list ${_craft_args} ${_craft_work}/locked.tsv locked)
add_test(NAME capi.craft_list_reference COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix22/craft_list_reference.py check
         --mirror ${KSP_GAMEDATA_ROOT} --ships ${KSP_HARNESS_DIR}/inputs/Ships --dump ${_craft_work}/dump.tsv --locked ${_craft_work}/locked.tsv)
set_tests_properties(capi.craft_list_plan PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP craft_plan)
set_tests_properties(capi.craft_list capi.craft_list_locked PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED craft_plan FIXTURES_SETUP craft_dump
                     ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
set_tests_properties(capi.craft_list_reference PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_REQUIRED craft_dump)

# WP-38e: the committed synthetic prefabs and volumes of tests/test_space_objects_host.cpp are what tools/wp38e/reference.py makes
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME unit.wp38e_reference_files COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp38e/reference.py --check)
set_tests_properties(unit.wp38e_reference_files PROPERTIES TIMEOUT 600)
# WP-FIX-24: the docking mode of the flight screen
add_executable(capi_flight_mode capi/capi_flight_mode.c)
target_include_directories(capi_flight_mode PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_flight_mode PRIVATE kspcore)
set(_mode_work ${CMAKE_CURRENT_BINARY_DIR}/capi_flight_mode_work)
file(MAKE_DIRECTORY ${_mode_work})
add_test(NAME capi.flight_mode
         COMMAND capi_flight_mode ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_mode_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
set_tests_properties(capi.flight_mode PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-43b: resources and crew moved between the parts of a hosted ship
add_executable(capi_part_transfer capi/capi_part_transfer.c)
target_include_directories(capi_part_transfer PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_part_transfer PRIVATE kspcore)
set(_part_transfer_work ${CMAKE_CURRENT_BINARY_DIR}/capi_part_transfer_work)
file(MAKE_DIRECTORY ${_part_transfer_work})
add_test(NAME capi.part_transfer
         COMMAND capi_part_transfer ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_part_transfer_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Slim Shuttle.craft")
set_tests_properties(capi.part_transfer PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-43d: the flight information panels of a hosted flight (knowledge base, action groups, temperature gauges, portraits, clocks)
add_executable(capi_panels capi/capi_panels.c)
target_include_directories(capi_panels PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_panels PRIVATE kspcore)
set(_panels_work ${CMAKE_CURRENT_BINARY_DIR}/capi_panels_work)
file(MAKE_DIRECTORY ${_panels_work})
add_test(NAME capi.panels
         COMMAND capi_panels ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_panels_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Slim Shuttle.craft" ${PROJECT_SOURCE_DIR}/testdata/saves/physprofile/persistent.sfs
                 ${CMAKE_CURRENT_SOURCE_DIR}/data/wp39c_stations.cfg
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-S.craft)
set_tests_properties(capi.panels PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME capi.panels_prefabs COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp43d/check_prefabs.py ${PROJECT_SOURCE_DIR})
set_tests_properties(capi.panels_prefabs PROPERTIES LABELS capi TIMEOUT 120)

# WP-FIX-24: the three construction contracts in a hosted career
add_executable(capi_construction capi/capi_construction.c)
target_include_directories(capi_construction PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_construction PRIVATE kspcore)
set(_constr_work ${CMAKE_CURRENT_BINARY_DIR}/capi_construction_work)
file(MAKE_DIRECTORY ${_constr_work})
# Only where an unmodded install is named: the mirror's contract craft files are empty (tools/wpfix24/craft_root.py).
if(DEFINED ENV{KSP_VANILLA_ROOT})
  add_test(NAME capi.construction
           COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix24/craft_root.py ${KSP_GAMEDATA_ROOT} $ENV{KSP_VANILLA_ROOT} ${_constr_work}/root
                   $<TARGET_FILE:capi_construction> {root} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_constr_work}/ksp/saves
                   ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
  set_tests_properties(capi.construction PROPERTIES LABELS capi TIMEOUT 1800)
endif()

# WP-FIX-24: the firework launcher's choices in the hosted editor
add_executable(capi_firework capi/capi_firework.c)
target_include_directories(capi_firework PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_firework PRIVATE kspcore)
set(_firework_work ${CMAKE_CURRENT_BINARY_DIR}/capi_firework_work)
file(MAKE_DIRECTORY ${_firework_work})
add_test(NAME capi.firework
         COMMAND capi_firework ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_firework_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-M2.craft)
set_tests_properties(capi.firework PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-47b: the camera gate's reference is reproducible from the C#-written Python
add_test(NAME unit.wp47b_reference_files COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wp47b/camera_reference.py --check)

# WP-UE-65: the air / ground effect gate's reference is reproducible from the C#-written Python
add_test(NAME unit.wpue65_reference_files COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpue65/air_fx_reference.py --check)

# WP-57a: the trainings played by a scripted player (capi/capi_tutorial.c); each mode on a saves folder of its own
add_executable(capi_tutorial capi/capi_tutorial.c)
target_include_directories(capi_tutorial PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_tutorial PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_tutorial PRIVATE m)
endif()
set(_tutorial_work ${CMAKE_CURRENT_BINARY_DIR}/capi_tutorial_work)
foreach(mode list basics suborbital ascent orbit101 science munflight mundescent frommun docking asteroid1 asteroid2)
  file(MAKE_DIRECTORY ${_tutorial_work}/${mode})
  add_test(NAME capi.tutorial_${mode}
           COMMAND ${CMAKE_COMMAND} -DWORK=${_tutorial_work}/${mode} -DEXE=$<TARGET_FILE:capi_tutorial> -DGAME=${KSP_GAMEDATA_ROOT}
                   -DDATA=${PROJECT_SOURCE_DIR}/data -DMODELS=${CMAKE_CURRENT_SOURCE_DIR}/data/wp57 -DMODE=${mode}
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/capi/run_tutorial.cmake)
  set_tests_properties(capi.tutorial_${mode} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()

# WP-57b: the first construction lesson, built by mouse in the VAB
add_executable(capi_tutorial_editor capi/capi_tutorial_editor.c)
target_include_directories(capi_tutorial_editor PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_tutorial_editor PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_tutorial_editor PRIVATE m)
endif()
file(MAKE_DIRECTORY ${_tutorial_work}/editor)
add_test(NAME capi.tutorial_editor
         COMMAND ${CMAKE_COMMAND} -DWORK=${_tutorial_work}/editor -DEXE=$<TARGET_FILE:capi_tutorial_editor> -DGAME=${KSP_GAMEDATA_ROOT}
                 -DDATA=${PROJECT_SOURCE_DIR}/data -DMODELS=${CMAKE_CURRENT_SOURCE_DIR}/data/wp57 -DMODE=
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/capi/run_tutorial.cmake)
set_tests_properties(capi.tutorial_editor PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-57c: the intermediate and advanced construction lessons, played by the same program
foreach(_mode mid advanced)
  file(MAKE_DIRECTORY ${_tutorial_work}/editor_${_mode})
  add_test(NAME capi.tutorial_editor_${_mode}
           COMMAND ${CMAKE_COMMAND} -DWORK=${_tutorial_work}/editor_${_mode} -DEXE=$<TARGET_FILE:capi_tutorial_editor> -DGAME=${KSP_GAMEDATA_ROOT}
                   -DDATA=${PROJECT_SOURCE_DIR}/data -DMODELS=${CMAKE_CURRENT_SOURCE_DIR}/data/wp57 -DMODE=${_mode}
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/capi/run_tutorial.cmake)
  set_tests_properties(capi.tutorial_editor_${_mode} PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
endforeach()

# WP-FIX-28: the light upper stage of the stock training "Go For Orbit" under SAS and thrust in vacuum, the attitude loop noted link by link
add_executable(capi_sas_hold capi/capi_sas_hold.c capi/sas_probe.cpp)
target_include_directories(capi_sas_hold PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_sas_hold PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_sas_hold PRIVATE m)
endif()
set(_sas_work ${CMAKE_CURRENT_BINARY_DIR}/capi_sas_hold_work)
file(MAKE_DIRECTORY ${_sas_work})
add_test(NAME capi.sas_hold_cases COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/wpfix28/stage_save.py
                                          ${PROJECT_SOURCE_DIR}/testdata/GameData-mirror/saves/training/B_goForOrbit.sfs ${_sas_work})
set_tests_properties(capi.sas_hold_cases PROPERTIES LABELS capi TIMEOUT 600 FIXTURES_SETUP sas_hold_cases)
add_test(NAME capi.sas_hold COMMAND capi_sas_hold ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data/wp57 ${_sas_work}/ksp/saves
                                    ${_sas_work}/stage_stock.sfs liquidEngine3.v2 -)
set_tests_properties(capi.sas_hold PROPERTIES LABELS capi TIMEOUT 1800 FIXTURES_REQUIRED sas_hold_cases ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
# WP-UE-64: the ground, the sea and the scatter of the space center scene
add_executable(capi_home_ground capi/capi_home_ground.c)
target_include_directories(capi_home_ground PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_home_ground PRIVATE kspcore)
if(UNIX)
  target_link_libraries(capi_home_ground PRIVATE m)
endif()
set(_home_ground_work ${CMAKE_CURRENT_BINARY_DIR}/capi_home_ground_work)
add_test(NAME capi.home_ground
         COMMAND capi_home_ground ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_home_ground_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Kerbal 1.craft" ${CMAKE_CURRENT_SOURCE_DIR}/data/wpue11c)
set_tests_properties(capi.home_ground PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-UE-71: the map view's extras (kspcore_map.h): site nodes, navigation, custom waypoints, click menus, the resource overlay
add_executable(capi_map capi/capi_map.c)
target_include_directories(capi_map PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_map PRIVATE kspcore)
if(UNIX)
    target_link_libraries(capi_map PRIVATE m)
endif()
set(_map_work ${CMAKE_CURRENT_BINARY_DIR}/capi_map_work)
file(MAKE_DIRECTORY ${_map_work})
add_test(NAME capi.map
         COMMAND capi_map ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_map_work}/ksp/saves
                 ${KSP_PROJECT_ROOT}/analysis/physics/craft/PhysProf-S.craft)
set_tests_properties(capi.map PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")

# WP-FIX-30: the biome maps in the hosted game: crew reports in five places, five science subjects (testdata/biomes beside the GameData mirror)
add_executable(capi_biomes capi/capi_biomes.c)
target_include_directories(capi_biomes PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(capi_biomes PRIVATE kspcore)
set(_biomes_work ${CMAKE_CURRENT_BINARY_DIR}/capi_biomes_work)
add_test(NAME capi.biomes
         COMMAND capi_biomes ${KSP_GAMEDATA_ROOT} ${PROJECT_SOURCE_DIR}/data ${CMAKE_CURRENT_SOURCE_DIR}/data ${_biomes_work}/ksp/saves
                 "${KSP_HARNESS_DIR}/inputs/Ships/VAB/Science Jr.craft")
set_tests_properties(capi.biomes PROPERTIES LABELS capi TIMEOUT 1800 ENVIRONMENT "KSP_GAMEDATA_ROOT=${KSP_GAMEDATA_ROOT}")
