# Motion samples are optional and are kept outside the checkout. This setting affects tests only.
set(DS2VR_REPLAY_DIR "" CACHE PATH "External, trusted C++ test inputs organized by layer")
if(DS2VR_REPLAY_DIR)
    cmake_path(IS_PREFIX PROJECT_SOURCE_DIR "${DS2VR_REPLAY_DIR}" NORMALIZE replays_in_source)
    if(replays_in_source OR NOT IS_DIRECTORY "${DS2VR_REPLAY_DIR}")
        message(FATAL_ERROR "DS2VR_REPLAY_DIR must be an existing directory outside the source tree")
    endif()
    message(STATUS "Tests include local replay data")
else()
    message(STATUS "Tests use synthetic input. The optional recorded_punches suite requires local replays.")
endif()

# Keep the definition and include path off all shipped targets.
function(ds2vr_replays name layer suite)
    if(NOT DS2VR_REPLAY_DIR)
        return()
    endif()
    set(replay_suites
        arm_jump arm_retarget arm_run arm_sample_trial bar_hold barrel_support body_crate body_moves body_run
        canteen_drink card_room cargo_both cargo_place cargo_strike even_turn far_view fist_strike floor_reach gear_pages
        forearm_guard gloves_only grenade_controls hand_lead hand_reach head_lead head_moves hip_place ledge_hold ledge_pull
        machine_punch mouth_breath own_border own_motion own_turn pair_playout picture_form plant_strike punch_grid
        punch_motion punch_row recorded_punches revolver rope_climb running_punch shake_free still_punch
        strap_glove support_grip texture_reserve throw_feed throw_motion)
    if(suite IN_LIST replay_suites)
        target_include_directories(${name} PRIVATE "${DS2VR_REPLAY_DIR}/${layer}")
        target_compile_definitions(${name} PRIVATE DS2VR_WITH_REPLAYS)
        set_property(TEST ${suite} APPEND PROPERTY LABELS replay)
    endif()
endfunction()
