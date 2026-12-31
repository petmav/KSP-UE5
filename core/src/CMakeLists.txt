# kspcore: engine-agnostic static library (no Unity / Unreal dependencies).
add_library(kspcore STATIC
    core/log.cpp
    core/delegate.cpp
    core/coroutine.cpp
    core/timing_manager.cpp
    dotnet/math.cpp
    dotnet/vs2013_libm_gen.cpp
    dotnet/ucrt_libm_gen.cpp
    dotnet/number.cpp
    dotnet/random.cpp
    dotnet/safe_file.cpp
    dotnet/text.cpp
    dotnet/version.cpp
    unity/vector.cpp
    unity/animation_curve.cpp
    unity/animation.cpp
    unity/random.cpp
    unity/quaternion_native.cpp
    unity/matrix_native.cpp
    unity/perlin.cpp
    cameras/camera_fx.cpp
    cameras/editor_camera.cpp
    cameras/space_center_camera.cpp
    math/vector3d.cpp
    math/quaterniond.cpp
    math/util_math.cpp
    math/matrix4x4d.cpp
    math/mathfx.cpp
    curves/float_curve.cpp
    fx/fx_curve.cpp
    fx/effect_list.cpp
    cameras/camera_natives.cpp
    cameras/flight_camera.cpp
    cameras/planetarium_camera.cpp
    fx/effect_audio.cpp
    fx/air_fx.cpp
    fx/effect_particle.cpp
    fx/effect_anim.cpp
    fx/fx_group.cpp
    fx/fx_prefab_data.cpp
    fx/part_fx.cpp
    fx/fx_modules.cpp
    ui/navball.cpp
    ui/flight_readouts.cpp
    ui/orbit_renderer_view.cpp
    ui/hud_gather.cpp
    ui/hud_host.cpp
    ui/settings_screen.cpp
    ui/settings_screen_binding.cpp
    ui/mini_settings.cpp
    ui/tracking_station.cpp
    ui/maneuver_tool.cpp
    ui/resource_display.cpp
    ui/screen_messages.cpp
    curves/double_curve.cpp
    curves/serialized_float_curve.cpp
    config/config_node.cpp
    config/parse_extensions.cpp
    config/kspparseable.cpp
    physics/physics_globals.cpp
    physics/vessel_ranges.cpp
    physics/orbit_physics_manager.cpp
    physics/physics_world_loop.cpp
    physics/krakensbane.cpp
    physics/floating_origin.cpp
    physics/reference_frame.cpp
    physics/active_joint.cpp
    physics/vessel_physics.cpp
    physics/mu_part_colliders.cpp
    physics/wheel_models.cpp
    physics/vessel_physics_forces.cpp
    physics/vessel_physics_substeps.cpp
    physics/vessel_physics_host.cpp
    physics/vessel_physics_joints.cpp
    physics/vessel_physics_loads.cpp
    physics/structure_graph.cpp
    physics/physical_object.cpp
    physics/physics_bubble.cpp
    physics/flight_integrator.cpp
    physics/aero_soa.cpp
    physics/part_forces.cpp
    physics/part_processing.cpp  # WP-28c
    physics/exhaust_damage.cpp  # WP-28c
    physics/part_buoyancy.cpp
    physics/collision_enhancer.cpp
    physics/contact_host.cpp
    physics/vessel_wheels.cpp
    physics/wheel_visual.cpp
    celestial/celestial_body.cpp
    celestial/planetarium.cpp
    celestial/celestial_system.cpp
    celestial/kerbol_system_data.cpp
    celestial/flight_atmosphere.cpp
    thermal/flight_integrator_thermal.cpp
    thermal/thermal_modules.cpp
    celestial/celestial_body_orbit.cpp
    celestial/flight_globals.cpp
    orbit/orbit.cpp
    orbit/targeting.cpp
    orbit/orbit_snapshot.cpp
    orbit/orbit_util.cpp
    orbit/orbit_driver.cpp
    orbit/time_warp.cpp
    orbit/warp_transition.cpp
    orbit/position_target.cpp
    orbit/patched_conics.cpp
    orbit/patched_conic_solver.cpp
    orbit/maneuver_node.cpp
    orbit/transfer_math.cpp
    orbit/transfer_search.cpp
    orbit/trajectory.cpp
    events/base_game_event.cpp
    events/game_events.cpp
    fsm/kerbal_fsm.cpp
    localization/localizer.cpp
    localization/grammar.cpp
    util/hierarchy_util.cpp
    util/ksp_util.cpp
    util/misc_util.cpp
    util/simplex.cpp
    terrain/libnoise.cpp
    terrain/biome_map.cpp
    terrain/map_so.cpp
    terrain/pqs.cpp
    terrain/pqs_mods.cpp
    terrain/pqs_mods_color.cpp
    terrain/pqs_mods_land.cpp
    terrain/pqs_land_scatter.cpp
    terrain/pqs_ocean.cpp
    terrain/pqs_prefab.cpp
    terrain/pqs_prefab_data.cpp
    terrain/pq.cpp
    terrain/pqs_build.cpp
    terrain/pqs_cache.cpp
    terrain/pqs_mods_quad.cpp
    terrain/pqs_quadtree.cpp
    terrain/pqs_parallel.cpp
    terrain/terrain_colliders.cpp
    terrain/pqs_surface_colliders.cpp
    terrain/pqs_ksp_binder.cpp
    terrain/surface_object.cpp
    io/url_dir.cpp
    database/game_database.cpp
    resources/part_resource_library.cpp
    resources/physic_material_library.cpp
    resources/part_resource_list.cpp
    resources/flow_graph.cpp
    resources/part_set.cpp
    resources/resource_flow_host.cpp
    resources/vessel_resource_host.cpp
    resources/resource_broker.cpp
    resources/planetary_resources.cpp
    career/currency.cpp
    career/funding.cpp
    career/game_variables.cpp
    career/upgradeables.cpp
    career/progress.cpp
    career/achievements.cpp
    career/strategies.cpp
    career/scenario_misc.cpp
    career/career_register.cpp
    contracts/contract_environment.cpp
    contracts/contract.cpp
    contracts/contract_parameter.cpp
    contracts/contract_system.cpp
    contracts/agents.cpp
    contracts/text_gen.cpp
    contracts/fineprint_lite.cpp
    contracts/fineprint_utilities.cpp
    fineprint/orbit_utilities.cpp
    fineprint/waypoint.cpp
    fineprint/exploration_contract.cpp
    fineprint/utilities.cpp
    fineprint/utilities_vessel.cpp
    fineprint/parameters_vessel.cpp
    fineprint/parameters_log.cpp
    fineprint/parameters_space.cpp
    fineprint/parameters_waypoint.cpp
    fineprint/contracts_basic.cpp
    fineprint/install.cpp
    fineprint/contracts_survey.cpp
    fineprint/contracts_other.cpp
    fineprint/scenario_contract_events.cpp
    fineprint/contract_defs.cpp
    fineprint/contract_defs_gen.cpp
    fineprint/sentinel_utilities.cpp
    fineprint/sentinel_contracts.cpp
    fineprint/sentinel_scenario.cpp
    fineprint/compatibility.cpp
    fineprint/prebuilt.cpp
    fineprint/construction_templates.cpp
    fineprint/space_objects.cpp
    fineprint/discoverable_objects.cpp
    fineprint/prebuilt_spawn.cpp
    contracts/parameters.cpp
    contracts/predicates.cpp
    contracts/module_test_subject.cpp
    contracts/templates.cpp
    contracts/templates_recover.cpp
    contracts/templates_parttest.cpp
    contracts/templates_grandtour.cpp
    contracts/waypoints.cpp
    contracts/contract_register.cpp
    missions/mission_env.cpp
    missions/dynamic_module.cpp
    missions/mission_node.cpp
    missions/mission_flow.cpp
    missions/mission_score.cpp
    missions/mission_awards.cpp
    missions/mission_validator.cpp
    missions/mission.cpp
    missions/mission_system.cpp
    missions/mission_system_settings.cpp
    missions/mission_data.cpp
    missions/vessel_restrictions.cpp
    missions/vessel_situation.cpp
    missions/node_library.cpp
    missions/mission_tests.cpp
    missions/mission_tests2.cpp
    missions/mission_tests3.cpp
    missions/mission_actions.cpp
    missions/mission_actions2.cpp
    missions/mission_actions3.cpp
    missions/mission_tests4.cpp
    missions/mission_craft.cpp
    missions/mission_extras.cpp
    missions/mission_hash.cpp
    missions/mission_apfield.cpp
    missions/mission_adjusters.cpp
    space_center/pqs_city.cpp
    space_center/city_colliders.cpp
    space_center/scenery_colliders.cpp
    physics/scenery_host.cpp
    physics/ksc_facilities.cpp
    space_center/pqs_city_data.cpp
    space_center/space_center.cpp
    space_center/launch_site.cpp
    space_center/psystem_setup.cpp
    space_center/high_logic.cpp
    space_center/destructible_building.cpp
    space_center/space_center_building.cpp
    space_center/scene_drivers.cpp
    input/input_lock_manager.cpp
    input/input_binding.cpp
    input/flight_ui_mode_controller.cpp
    input/key_binding.cpp
    input/axis_binding.cpp
    input/extended_input.cpp
    input/game_settings.cpp
    input/game_settings_defaults.cpp
    input/space_navigator.cpp
    input/flight_input_handler.cpp
    input/mouse.cpp
    input/input_settings.cpp
    input/ui_input_locks.cpp
    parts/ksp_enums.cpp
    parts/part_data.cpp
    parts/part_module_data.cpp
    parts/part_loader.cpp
    parts/mu_model.cpp
    parts/texture_header.cpp
    parts/part_colliders.cpp
    parts/part_model.cpp
    modules/lighting_modules.cpp
    parts/part_model_rig.cpp
    parts/part.cpp
    parts/part_modules.cpp
    parts/part_fixed_update.cpp
    parts/part_resource_flow.cpp
    parts/part_shading.cpp
    parts/part_variant.cpp
    parts/part_geometry_util.cpp
    parts/part_misc.cpp
    modules/cs_expr.cpp
    modules/module_resource.cpp
    modules/resource_modules.cpp
    modules/resource_converters.cpp
    modules/resource_generators.cpp
    modules/overheat_display.cpp  # WP-28c
    modules/resource_scanners.cpp
    modules/science_modules.cpp
    science/science.cpp
    science/research_and_development.cpp
    modules/deployables.cpp
    modules/parachutes.cpp
    modules/animation_modules.cpp
    modules/module_members.cpp
    modules/base_field.cpp
    modules/flight_role.cpp
    modules/base_event.cpp
    modules/part_module.cpp
    modules/axis_groups_manager.cpp
    modules/module_behaviours.cpp
    modules/flag_decal_background.cpp  # WP-FIX-27
    modules/module_part_variants.cpp
    modules/part_structural_modules.cpp
    modules/vessel_module.cpp
    modules/scenario_runner.cpp
    database/game_data.cpp
    save/save_environment.cpp
    save/game_parameters.cpp
    save/crew.cpp
    kerbals/experience.cpp
    kerbals/crew_generator.cpp
    kerbals/crew_manifest.cpp
    kerbals/proto_crew_member_ext.cpp
    kerbals/kerbal_roster_ext.cpp
    kerbals/kerbal_misc.cpp
    save/proto_vessel.cpp
    save/proto_part_live.cpp
    save/game.cpp
    vessel/action_group_list.cpp
    vessel/axis_groups_module.cpp
    vessel/discovery_info.cpp
    vessel/flight_com_tracker.cpp
    vessel/flight_ctrl_state.cpp
    vessel/vessel_autopilot.cpp
    vessel/flight_logger.cpp
    vessel/module_trip_logger.cpp
    vessel/vessel.cpp
    vessel/vessel_assembly.cpp
    vessel/vessel_motion.cpp
    vessel/vessel_flight.cpp
    vessel/vessel_ground.cpp
    vessel/flight_scene.cpp
    vessel/vessel_switching.cpp
    vessel/vessel_precalculate.cpp
    vessel/flight_globals_vessels.cpp
    vessel/flight_globals_debug.cpp
    vessel/flight_state_live.cpp
    vessel/vessel_retrieval.cpp
    vessel/proto_vessel_clean.cpp
    vessel/vessel_transitions.cpp
    vessel/vessel_values.cpp
    save/upgrade_pipeline.cpp
    save/ship_construct.cpp
    save/ship_construct_live.cpp
    ship/ship_construction.cpp
    ship/ship_template.cpp
    # WP-40 editor core: EditorLogic data side, geometry / re-root / enum helpers, pre-flight tests, markers, gizmos
    editor/editor_logic.cpp
    editor/editor_fsm.cpp
    editor/editor_action_groups.cpp
    editor/editor_colliders.cpp
    editor/editor_geometry.cpp
    editor/preflight_tests.cpp
    editor/editor_markers.cpp
    editor/editor_gizmos.cpp
    editor/part_catalog.cpp
    save/game_persistence.cpp
    save/game_live.cpp
    save/quick_save_load.cpp
    aero/drag_cube_list.cpp
    aero/flight_integrator_aero.cpp
    aero/lifting_surface.cpp
    aero/occlusion.cpp
    # WP-16 staging, action groups, decouplers, decouple / couple tree operations
    staging/stage_manager.cpp
    modules/module_staging.cpp
    modules/base_action_lists.cpp
    modules/module_decouplers.cpp
    modules/module_docking_node.cpp
    modules/module_grapple_node.cpp
    eva/kerbal_eva_core.cpp
    eva/kerbal_eva_fsm.cpp
    eva/kerbal_eva_states.cpp
    eva/kerbal_eva_motion.cpp
    eva/kerbal_eva_interact.cpp
    eva/retractable_ladder.cpp
    eva/flight_eva.cpp
    eva/kerbal.cpp
    modules/module_strut.cpp
    modules/module_linked_mesh.cpp
    modules/module_engines.cpp
    modules/module_gimbal.cpp
    modules/module_rcs.cpp
    modules/control_types.cpp
    modules/module_command.cpp
    modules/module_commnet_parts.cpp
    modules/module_data_transmitter.cpp
    modules/module_kerbnet_access.cpp
    commnet/network.cpp
    commnet/comm_network.cpp
    commnet/commnet_scene.cpp
    commnet/comm_net_vessel.cpp
    modules/comet_vessel.cpp
    modules/module_reaction_wheel.cpp
    wheels/wheel_native.cpp
    wheels/native_wheel_collider.cpp
    wheels/tire_friction.cpp
    wheels/wheel_blocks.cpp
    wheels/vp_wheel_collider.cpp
    wheels/vehicle_base.cpp
    wheels/ksp_wheel_controller.cpp
    wheels/wheel_modules.cpp
    wheels/wheel_base.cpp
    wheels/wheel_submodules.cpp
    modules/module_resource_intake.cpp
    # WP-26 fairings, cargo bays, jettison, shielding, launch clamps
    modules/fairing_panel.cpp
    modules/module_procedural_fairing.cpp
    modules/module_structural.cpp
    modules/misc_modules.cpp
    # WP-33 inventory and EVA construction
    inventory/inventory.cpp
    inventory/module_inventory_part.cpp
    inventory/construction.cpp
    inventory/inventory_ui.cpp
    # WP-53 Breaking Ground: deployed science, ROCs, contracts
    modules/module_cargo_part.cpp
    serenity/serenity_env.cpp
    serenity/ground_modules.cpp
    serenity/deployed_science.cpp
    serenity/roc.cpp
    serenity/serenity_misc.cpp
    serenity/servo_joint.cpp
    serenity/base_servo.cpp
    serenity/servo_hinge.cpp
    serenity/servo_piston.cpp
    serenity/servo_rotor.cpp
    serenity/servo_rotation.cpp
    serenity/servo_plant.cpp
    serenity/servo_backend.cpp
    serenity/controlled_axis.cpp
    serenity/robotic_controller.cpp
    serenity/servo_register.cpp
    contracts/serenity_contracts.cpp
    parts/part_construction.cpp
    parts/part_decouple.cpp
    parts/part_contact.cpp
    parts/part_shield.cpp
    parts/part_pack.cpp
    parts/part_actions.cpp
    parts/compound_part.cpp
    vessel/vessel_staging.cpp
    vessel/delta_v_part_info.cpp
    vessel/delta_v_engine_info.cpp
    vessel/delta_v_stage_info.cpp
    vessel/vessel_delta_v.cpp
    vessel/vessel_delta_v_flight.cpp
    ui/flight_panels.cpp
    ui/burn_vector.cpp
    ui/orbit_targeter.cpp
    ui/orbit_targeter_host.cpp
    ui/map_view_filter.cpp
    ui/body_target.cpp
    ui/space_center_screens.cpp
    host/career_host.cpp
    host/commnet_host.cpp
    host/science_dialog.cpp
    host/space_center_host.cpp
    interior/internal_model.cpp
    interior/internal_modules.cpp
    interior/interior_system.cpp
    host/interior_host.cpp
    capi/kspcore_interior.cpp
    audio/audio_map.cpp
    audio/audio_system.cpp
    audio/music_logic.cpp
    audio/ambience_control.cpp
    host/audio_host.cpp
    capi/kspcore_audio.cpp
    capi/kspcore_space_center.cpp
    capi/kspcore_career.cpp
    capi/kspcore_commnet.cpp
    capi/kspcore_space.cpp
    capi/kspcore_c.cpp
    capi/kspcore_game.cpp
    capi/kspcore_settings_screen.cpp
    capi/kspcore_frame.cpp
    capi/kspcore_fx.cpp
    capi/kspcore_fx_air.cpp
    capi/kspcore_eva.cpp
    capi/kspcore_construction.cpp
    capi/kspcore_inventory.cpp
    capi/kspcore_camera.cpp
    capi/kspcore_light.cpp
    capi/kspcore_variants.cpp  # WP-UE-62
    capi/kspcore_debris.cpp    # WP-UE-62
    capi/kspcore_view.cpp
    capi/kspcore_tracking.cpp
    capi/kspcore_transfer.cpp
    capi/kspcore_part_transfer.cpp
    capi/kspcore_panels.cpp  # WP-43d
    capi/kspcore_map.cpp  # WP-UE-71
    capi/kspcore_tutorial.cpp  # WP-57a
    host/game_process.cpp
    host/game_host.cpp
    host/mission_host.cpp
    host/tutorial_host.cpp  # WP-57a
    tutorial/tutorial_scenario.cpp  # WP-57a
    tutorial/tutorial_register.cpp  # WP-57a
    tutorial/tutorial_lessons.cpp  # WP-57a
    tutorial/tutorial_flight_basics.cpp  # WP-57a
    tutorial/tutorial_suborbital.cpp  # WP-57a
    tutorial/tutorial_ascent.cpp  # WP-57a
    tutorial/tutorial_orbit101.cpp  # WP-57a
    tutorial/tutorial_mun.cpp  # WP-57b
    tutorial/tutorial_science.cpp  # WP-57b
    tutorial/tutorial_rendezvous.cpp  # WP-57b
    tutorial/tutorial_editor.cpp  # WP-57b
    tutorial/tutorial_editor_build.cpp  # WP-57c
    host/unique_ids_host.cpp
    host/eva_host.cpp
    host/construction_host.cpp
    host/inventory_host.cpp
    host/part_shading_host.cpp
    host/debug_host.cpp
    host/debug_screens.cpp
    capi/kspcore_debug.cpp
    host/rails_vessels.cpp  # WP-FIX-12
    host/tracking_station_host.cpp
    host/transfer_host.cpp
    host/part_transfer_host.cpp
    host/action_panel.cpp  # WP-43d
    host/panels_host.cpp  # WP-43d
    host/map_host.cpp  # WP-UE-71
    resources/resource_overlay.cpp  # WP-UE-71
    ui/kb_panels.cpp  # WP-43d
    host/part_window.cpp
    host/editor_pick.cpp
    host/editor_host.cpp
    host/editor_host_ui.cpp
    host/editor_vehicle_host.cpp
    host/editor_library.cpp
    host/part_model_host.cpp
    host/part_transforms.cpp
    host/scene_hooks.cpp
    host/processing_host.cpp  # WP-28c
    host/space_objects_host.cpp  # WP-38e
    host/space_object_colliders.cpp  # WP-09b
    modules/space_object_prefabs.cpp  # WP-38e
    modules/space_object_mesh.cpp  # WP-09b
    host/moving_colliders.cpp
    host/model_rules.cpp
    host/fairing_colliders.cpp
    host/debris_pieces.cpp  # WP-UE-62
    host/fairing_panels.cpp
    host/fireworks.cpp  # WP-FIX-27
    host/claw_ray.cpp
    host/flight_frame.cpp
    host/fx_host.cpp
    host/air_fx_host.cpp
    host/lamps_host.cpp
    host/scene_camera_host.cpp
    host/scene_light.cpp
    host/scatter_stream.cpp
    host/settings.cpp
    capi/kspcore_model.cpp
    capi/kspcore_editor.cpp
    capi/kspcore_test.cpp  # test C ABI (include/kspcore/kspcore_test.h): Jolt scenario hash, MXCSR probe
)
add_library(ksp::core ALIAS kspcore)
target_include_directories(kspcore PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_include_directories(kspcore PRIVATE ${PROJECT_SOURCE_DIR}/third_party ${PROJECT_SOURCE_DIR}/tools/support ${PROJECT_SOURCE_DIR}/src/host ${PROJECT_SOURCE_DIR}/src/capi)  # nlohmann/json for the scenery collider loader (WP-mucol)
target_compile_features(kspcore PUBLIC cxx_std_20)
ksp_set_build_flags(kspcore)
if(KSPCORE_PCH)
    target_precompile_headers(kspcore PRIVATE pch.hpp)
endif()
# WP-12a: PQSHeightWorkers (std::thread)
find_package(Threads REQUIRED)
target_link_libraries(kspcore PUBLIC Threads::Threads)

# WP-20a physics glue: the only translation unit that includes Jolt headers. It is compiled as an OBJECT library so that Jolt's
# PUBLIC usage requirements (JPH_* definitions, /arch:AVX2 or -mavx2, include path) apply to it and NOT to the rest of kspcore,
# whose float code must stay SSE2-scalar and uncontracted. The objects are folded into kspcore.lib; Jolt itself (Jolt.lib, the
# vendored third_party/jolt build from cmake/ksp_jolt.cmake) is linked in as a plain static dependency.
add_library(kspcore_physics_glue OBJECT physics/physics_world.cpp)
target_include_directories(kspcore_physics_glue PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_compile_features(kspcore_physics_glue PRIVATE cxx_std_20)
target_link_libraries(kspcore_physics_glue PRIVATE Jolt)
ksp_set_build_flags(kspcore_physics_glue)
if(MSVC)
    target_compile_options(kspcore_physics_glue PRIVATE /GR-)  # like Jolt (see the header of physics_world.cpp)
    # Jolt headers: unreferenced parameters, padding, constant conditionals under /W4 are not ours to fix; /external:W0 for the
    # include path as well.
    target_compile_options(kspcore_physics_glue PRIVATE /wd4100 /wd4324 /wd4127 /external:W0)
else()
    # -fno-rtti like Jolt: its polymorphic classes have no typeinfo, a derived class compiled with RTTI fails to link.
    # -Wno-*: Jolt headers under -Wall -Wextra.
    target_compile_options(kspcore_physics_glue PRIVATE -fno-rtti -Wno-unused-parameter)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(kspcore_physics_glue PRIVATE -Wno-class-memaccess -Wno-psabi)
    endif()
endif()
target_include_directories(kspcore_physics_glue SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/jolt)
target_sources(kspcore PRIVATE $<TARGET_OBJECTS:kspcore_physics_glue>)
target_link_libraries(kspcore PRIVATE $<LINK_ONLY:Jolt>)  # link only: Jolt's /arch:AVX2 etc. must not reach kspcore's own sources
if(KSP_LIBM_PORTABLE)
    target_compile_definitions(kspcore PRIVATE KSP_LIBM_PORTABLE=1)
endif()
# The Unreal bridge links <core>/build/RelWithDebInfo/kspcore.lib: put the archive at the top of the build tree.
set_target_properties(kspcore PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# WP-UE-01: link manifest for the Unreal bridge (ue5/Plugins/KspCoreBridge/.../KspCoreBridge.Build.cs reads it), so a new
# dependency of kspcore never needs a Build.cs edit. Written next to kspcore.lib at generate time: <build>/kspcore_link.txt.
# Line format (UTF-8, '#' comment lines and empty lines ignored): key=value, keys may repeat:
#   manifest_version=1            format version; the reader refuses a higher one
#   config=<CMAKE config>         e.g. RelWithDebInfo
#   include=<dir>                 header search path for the C ABI headers (kspcore/*.h)
#   lib=<file>                    static libraries IN LINK ORDER (kspcore.lib first, then what it depends on, Jolt.lib)
#   define=<NAME[=VALUE]>         preprocessor definitions the consumer must match (Jolt's public configuration, JPH_*)
# Absolute paths with forward slashes.
set(_ksp_nl "\n")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/kspcore_link.txt" CONTENT
"# kspcore link manifest, generated by core/src/CMakeLists.txt (do not edit)${_ksp_nl}\
manifest_version=1${_ksp_nl}\
config=$<CONFIG>${_ksp_nl}\
include=${PROJECT_SOURCE_DIR}/include${_ksp_nl}\
lib=$<TARGET_FILE:kspcore>${_ksp_nl}\
lib=$<TARGET_FILE:Jolt>${_ksp_nl}\
$<JOIN:$<LIST:TRANSFORM,$<TARGET_PROPERTY:Jolt,INTERFACE_COMPILE_DEFINITIONS>,PREPEND,define=>,${_ksp_nl}>${_ksp_nl}")

# WP-PERF-1: the per-frame stage timers of the flight host (ksp/core/frame_profile.h). Off: the laps are empty statements.
option(KSPCORE_FRAME_PROFILE "Compile the frame stage timers into kspcore (tools/perf/frame_bench.py)" OFF)
if(KSPCORE_FRAME_PROFILE)
    target_sources(kspcore PRIVATE core/frame_profile.cpp)
    # only the files that hold laps, so that switching it does not rebuild the library
    set_property(SOURCE host/game_host.cpp ui/hud_host.cpp core/frame_profile.cpp APPEND PROPERTY COMPILE_DEFINITIONS KSPCORE_FRAME_PROFILE)
    target_compile_definitions(kspcore INTERFACE KSPCORE_FRAME_PROFILE)
endif()
