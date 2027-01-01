add_library(mtbx45 STATIC core45/mtbx45.cpp solver60/solver.cpp solver60/geometry.cpp collision80/index.cpp collision80/patch.cpp collision80/cast.cpp rigid90/mass.cpp rigid90/links.cpp)
target_include_directories(mtbx45 PUBLIC core45 solver60 rigid90 collision80 maths sdk ${CORE})
target_compile_features(mtbx45 PRIVATE cxx_std_20 PUBLIC cxx_std_17)
target_link_libraries(mtbx45 PUBLIC Threads::Threads mtb_save_codec)
option(MTBX_HIP "Require a working AMD HIP compiler and hardware test" OFF)
if(MTBX_HIP)
  enable_language(HIP)
  set(MTBX_WAVE 32 CACHE STRING "AMD wave width, 32 or 64")
  if(NOT MTBX_WAVE MATCHES "^(32|64)$")
    message(FATAL_ERROR "Unsupported wave width")
  endif()
  target_sources(mtbx45 PRIVATE core45/hip_ranges.hip)
  if(MTBX_WAVE STREQUAL "64")
    target_compile_options(mtbx45 PRIVATE $<$<COMPILE_LANGUAGE:HIP>:-mwavefrontsize64>)
  endif()
  target_compile_definitions(mtbx45 PUBLIC MTBX_HIP MTBX_WAVE=${MTBX_WAVE})
endif()
add_executable(mtbx45_check core45/check.cpp)
target_link_libraries(mtbx45_check PRIVATE mtbx45)
set(names
 V01_project_header V02_solver_parity V03_duplicate_ids V04_invalid_bodies V05_single_world
 V06_stage_readback V07_stage_lifecycle V08_duplicate_frame V09_static_body V10_forces
 V11_stable_linear V12_pro_friction V13_evolution_ccd V14_provider_switch V15_restart
 V16_120Hz V17_fractional_clock V18_frame_cap V19_cadence_parity V20_atomic_failure
 V21_budget V22_body_limit V23_thread_pool V24_concurrent_submission V25_worker_limits
 V26_cpu_fallback V27_wave32_contract V28_wave64_contract V29_incomplete_ranges V30_fault_fallback
 V31_studio_context V32_profile_roundtrip V33_player_limits V34_assistance V35_stale_advice
 V36_checkpoint V37_replay_contacts V38_corruption V39_invalid_state V40_project_export
 V41_order V42_pair_oracle V43_restart_stress V44_soak V45_route_matrix)
set(i 0)
foreach(name IN LISTS names)
  math(EXPR i "${i}+1")
  add_test(NAME ${name} COMMAND mtbx45_check ${i})
endforeach()
if(MTBX_HIP)
  add_test(NAME physical_wave${MTBX_WAVE} COMMAND mtbx45_check 46)
endif()
add_executable(advanced_check solver60/check.cpp)
target_link_libraries(advanced_check PRIVATE mtbx45)
target_compile_features(advanced_check PRIVATE cxx_std_20)
option(MTBX_SCALAR "Force portable overlapping-bounds code" OFF)
if(MTBX_SCALAR)
 target_compile_definitions(mtbx45 PRIVATE MTBX_SCALAR)
endif()
set(advanced_names
 S01_legacy S02_selection S03_unknown_id S04_topology S05_tick
 S06_gravity S07_static S08_momentum S09_force S10_transaction
 S11_spin S12_tensor S13_torque S14_energy S15_invalid_inertia
 S16_sphere_ccd S17_mixed_ccd S18_substeps S19_budget S20_rotation
 S21_distance S22_compliance S23_slack S24_anchor S25_damping
 S26_sat S27_gjk S28_epa S29_hull_validation S30_capsule_obb
 S31_box_sweep S32_patch S33_capsules S34_tilted_box S35_event_limit
 S36_friction S37_bounce S38_warm_cache S39_wake S40_islands
 S41_ball_socket S42_torque_limit S43_rope S44_chain S45_invalid_link
 S46_workers S47_overlap S48_wave32_contract S49_wave64_contract S50_fallback
 S51_native S52_local_ai S53_hybrid S54_invalid_advice S55_reentrant_advice
 S56_replay S57_corruption S58_concurrent S59_soak S60_routes)
set(i 0)
foreach(name IN LISTS advanced_names)
 math(EXPR i "${i}+1")
 add_test(NAME ${name} COMMAND advanced_check ${i})
endforeach()
if(MTBX_HIP)
 add_test(NAME advanced_physical_wave${MTBX_WAVE} COMMAND advanced_check 61)
endif()
add_executable(advanced_oracle solver60/oracle.cpp)
target_link_libraries(advanced_oracle PRIVATE mtbx45)
add_test(NAME convex_reference COMMAND advanced_oracle)
add_executable(advanced_bench solver60/bench.cpp)
target_link_libraries(advanced_bench PRIVATE mtbx45)
add_executable(math_check maths/check70.cpp)
target_link_libraries(math_check PRIVATE mtbx45)
target_compile_features(math_check PRIVATE cxx_std_20)
set(math_names
 M01_shared_types M02_core_codec M03_solver_codec M04_single_world M05_providers
 M06_cancellation M07_fma_tail M08_sinc M09_minor M10_dot
 M11_subnormal_unit M12_orthogonality M13_spd_inverse M14_dynamic_range M15_singular
 M16_scaled_quaternion M17_small_rotation M18_rotation_inverse M19_rotation_norm M20_atomic_gyro
 M21_linear_energy M22_rotary_energy M23_orbital M24_torque M25_invalid_mass
 M26_kick_drift M27_discrete_gravity M28_adaptive M29_substep_rollback M30_tick_boundary
 M31_tensor_impulse M32_elastic M33_inelastic M34_fixed_anchor M35_slack
 M36_coupled M37_chain M38_mixed_links M39_damper M40_sparse_fallback
 M41_far_miss M42_tangent M43_large_scene M44_small_scene M45_ulp_gap
 M46_cg_solution M47_orthogonal_rows M48_iteration_cap M49_bad_rows M50_scaled_rhs
 M51_overlap M52_workers M53_memory_limit M54_row_limit M55_parallel_reads
 M56_wave32_contract M57_wave64_contract M58_refinement M59_narrowing M60_cpu_recovery
 M61_native M62_local M63_hybrid M64_budget_feedback M65_tuner_replay
 M66_toi_reference M67_spd_reference M68_sparse_reference M69_energy_drift M70_replay)
set(i 0)
foreach(name IN LISTS math_names)
 math(EXPR i "${i}+1")
 add_test(NAME ${name} COMMAND math_check ${i})
endforeach()
if(MTBX_HIP)
 add_test(NAME math_physical_wave${MTBX_WAVE} COMMAND math_check 71)
endif()
add_executable(toi_probe maths/toi_probe.cpp)
target_link_libraries(toi_probe PRIVATE mtbx45)
add_executable(springs_bench maths/springs_bench.cpp)
target_link_libraries(springs_bench PRIVATE mtbx45)
add_executable(contact_check collision80/check80.cpp)
target_link_libraries(contact_check PRIVATE mtbx45)
target_compile_features(contact_check PRIVATE cxx_std_20)
set(contact_names
 C01_stable C02_pro C03_evolution C04_legacy C05_checkpoint
 C06_bvh C07_refit C08_spatial_hash C09_grid_limit C10_cell_ties
 C11_face C12_edge C13_vertex C14_reversed C15_touch
 C16_epa C17_gjk C18_sat_reference C19_flat_hull C20_scale
 C21_fast_sphere C22_thin_box C23_box_rebound C24_fast_mesh C25_event_rollback
 C26_tilted_impact C27_capsule_spin C28_compound_spin C29_spin_limit C30_fast_capsule
 C31_heightfield C32_capsule_terrain C33_box_terrain C34_slope C35_invalid_triangle
 C36_compound_bounds C37_child_contact C38_child_transform C39_geometry_save C40_recursion
 C41_quad C42_clip C43_persistence C44_cache_replay C45_cache_distance
 C46_mix_friction C47_mix_bounce C48_coulomb C49_impact_friction C50_bad_material
 C51_slop C52_projection C53_stack C54_no_bias C55_pass_limit
 C56_character C57_wheel C58_chassis C59_joint_pair C60_filter_links
 C61_ray C62_obb_ray C63_mask C64_trigger C65_trigger_sweep
 C66_tree_scene C67_grid_scene C68_workers C69_budget C70_concurrent
 C71_wave32_contract C72_wave64_contract C73_bad_ranges C74_dispatch_failure C75_missing_device
 C76_sweep_reference C77_sensor_replay C78_exhaustive C79_mode_matrix C80_soak)
set(i 0)
foreach(name IN LISTS contact_names)
 math(EXPR i "${i}+1")
 add_test(NAME ${name} COMMAND contact_check ${i})
endforeach()
if(MTBX_HIP)
 add_test(NAME contact_physical_wave${MTBX_WAVE} COMMAND contact_check 81)
endif()
add_executable(rotation_probe collision80/rotation_probe.cpp)
target_link_libraries(rotation_probe PRIVATE mtbx45)
target_compile_features(rotation_probe PRIVATE cxx_std_20)
add_executable(rigid_check rigid90/check90.cpp)
target_link_libraries(rigid_check PRIVATE mtbx45)
target_compile_features(rigid_check PRIVATE cxx_std_20)
set(rigid_names
 R01_stable R02_pro R03_evolution R04_legacy R05_checkpoint
 R06_density R07_box R08_capsule R09_compound R10_recentre
 R11_parallel_axis R12_products R13_rotated R14_invalid R15_angular_momentum
 R16_translation R17_spin R18_axis_lock R19_static R20_dynamic_pair
 R21_offset R22_torque R23_lever R24_reject R25_conservation
 R26_midpoint R27_energy R28_gravity R29_drag R30_drift
 R31_fixed R32_hinge R33_slider R34_socket R35_angular_lock
 R36_six_linear R37_six_angular R38_upper R39_lower R40_rotated_frame
 R41_support R42_suspension R43_damper R44_travel R45_xpbd
 R46_gear R47_ratio R48_pulley R49_hinge_drive R50_slider_drive
 R51_chain R52_off_axis R53_disjoint R54_reference R55_substeps
 R56_cone R57_twist R58_free_swing R59_knee R60_grapple
 R61_force_break R62_torque_break R63_fatigue R64_break_replay R65_no_break
 R66_sleep R67_wake R68_stack R69_disconnection R70_budget
 R71_buoyancy R72_flow R73_float_torque R74_character R75_wheel
 R76_parallel R77_tree R78_grid R79_concurrent R80_capacity
 R81_wave32_contract R82_wave64_contract R83_native R84_local R85_hybrid
 R86_reference R87_rollback R88_replay R89_stress R90_routes)
set(i 0)
foreach(name IN LISTS rigid_names)
 math(EXPR i "${i}+1")
 add_test(NAME ${name} COMMAND rigid_check ${i})
endforeach()
if(MTBX_HIP)
 add_test(NAME rigid_physical_wave${MTBX_WAVE} COMMAND rigid_check 91)
endif()
add_executable(rigid_bench rigid90/bench90.cpp)
target_link_libraries(rigid_bench PRIVATE mtbx45)
target_compile_features(rigid_bench PRIVATE cxx_std_20)
