if(TARGET hbn_asset_import)
    set(hbn_cli_asset_import_available TRUE)
else()
    set(hbn_cli_asset_import_available FALSE)
endif()
if(TARGET insys)
    set(hbn_cli_input_available TRUE)
else()
    set(hbn_cli_input_available FALSE)
endif()

if(TARGET hbn_asset AND TARGET parcel_pack AND TARGET parcel_serialize AND
   (TARGET ecs_core OR TARGET hbg_app))
    find_package(doctest CONFIG REQUIRED)
    include("${doctest_DIR}/doctest.cmake")
    add_executable(hbn_asset_variant_runtime asset_variant_runtime.cpp)
    target_link_libraries(hbn_asset_variant_runtime PRIVATE
        hbn_asset parcel_pack parcel_serialize parcel_assets doctest::doctest)
    target_compile_definitions(hbn_asset_variant_runtime PRIVATE HBN_HAS_PARCEL=1)
    if(TARGET ecs_core)
        target_compile_definitions(hbn_asset_variant_runtime PRIVATE HBN_HAS_HBG=1)
    elseif(TARGET hbg_app)
        target_compile_definitions(hbn_asset_variant_runtime PRIVATE HBN_HAS_HDRP=1)
    endif()
    hbn_set_engine_warnings(hbn_asset_variant_runtime)
    hbn_set_runtime_library(hbn_asset_variant_runtime)
    set_target_properties(hbn_asset_variant_runtime PROPERTIES FOLDER "tests")
    doctest_discover_tests(hbn_asset_variant_runtime TEST_PREFIX "hbn.asset.")
endif()

if(TARGET hbn_editor_material_extract_tests)
    add_test(NAME hbn.integration.material_extract_replace
        COMMAND hbn_editor_material_extract_tests)
    set_tests_properties(hbn.integration.material_extract_replace PROPERTIES
        LABELS "integration;editor"
        TIMEOUT 30)
endif()

if(TARGET hbn_editor)
    add_executable(hbn_cli_scale_tests cli_scale.cpp)
    target_link_libraries(hbn_cli_scale_tests PRIVATE hbn_editor)
    hbn_set_engine_warnings(hbn_cli_scale_tests)
    hbn_set_runtime_library(hbn_cli_scale_tests)
    set_target_properties(hbn_cli_scale_tests PROPERTIES FOLDER "tests")

    add_test(NAME hbn.cli.scale COMMAND hbn_cli_scale_tests)
    set_tests_properties(hbn.cli.scale PROPERTIES
        LABELS "integration;cli;scale"
        TIMEOUT 30)
endif()

add_executable(hbn_min_smoke min_smoke.cpp)
target_link_libraries(hbn_min_smoke PRIVATE hbn_min)
hbn_set_engine_warnings(hbn_min_smoke)
hbn_set_runtime_library(hbn_min_smoke)
set_target_properties(hbn_min_smoke PROPERTIES
    OUTPUT_NAME "hbn_min"
    FOLDER "tests")

add_test(NAME hbn.integration.min_smoke COMMAND hbn_min_smoke --smoke)
set_tests_properties(hbn.integration.min_smoke PROPERTIES
    LABELS integration
    TIMEOUT 10)

add_executable(hbn_frame_loop_smoke frame_loop_smoke.cpp)
target_link_libraries(hbn_frame_loop_smoke PRIVATE hbn_app)
hbn_set_engine_warnings(hbn_frame_loop_smoke)
hbn_set_runtime_library(hbn_frame_loop_smoke)
set_target_properties(hbn_frame_loop_smoke PROPERTIES FOLDER "tests")

add_test(NAME hbn.integration.frame_loop COMMAND hbn_frame_loop_smoke)
set_tests_properties(hbn.integration.frame_loop PROPERTIES
    LABELS integration
    TIMEOUT 10)

add_executable(hbn_input_smoke input_smoke.cpp)
target_link_libraries(hbn_input_smoke PRIVATE hbn_input hbn_platform)
hbn_set_engine_warnings(hbn_input_smoke)
hbn_set_runtime_library(hbn_input_smoke)
set_target_properties(hbn_input_smoke PROPERTIES FOLDER "tests")

add_test(NAME hbn.input.smoke COMMAND hbn_input_smoke)
set_tests_properties(hbn.input.smoke PROPERTIES
    LABELS integration
    SKIP_RETURN_CODE 77
    TIMEOUT 15)

if(TARGET insys AND TARGET insys_backend_glfw)
    add_executable(hbn_input_gamepad_smoke input_gamepad_smoke.cpp)
    target_link_libraries(hbn_input_gamepad_smoke PRIVATE hbn_input)
    hbn_set_engine_warnings(hbn_input_gamepad_smoke)
    hbn_set_runtime_library(hbn_input_gamepad_smoke)
    set_target_properties(hbn_input_gamepad_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.input.gamepad COMMAND hbn_input_gamepad_smoke)
    set_tests_properties(hbn.input.gamepad PROPERTIES
        LABELS integration
        TIMEOUT 15)
endif()

add_executable(hbn_input_stub_smoke input_stub_smoke.cpp
    "${PROJECT_SOURCE_DIR}/src/input/input.cpp"
    "${PROJECT_SOURCE_DIR}/src/input/input_actions.cpp"
    "${PROJECT_SOURCE_DIR}/src/input/input_default_asset.cpp")
target_include_directories(hbn_input_stub_smoke PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(hbn_input_stub_smoke PRIVATE HBN_HAS_INSYS=0)
target_link_libraries(hbn_input_stub_smoke PRIVATE hbn_core)
hbn_set_engine_warnings(hbn_input_stub_smoke)
hbn_set_runtime_library(hbn_input_stub_smoke)
set_target_properties(hbn_input_stub_smoke PROPERTIES FOLDER "tests")

add_test(NAME hbn.input.stub COMMAND hbn_input_stub_smoke)
set_tests_properties(hbn.input.stub PROPERTIES
    LABELS integration
    TIMEOUT 15)

if(TARGET hbn_editor AND TARGET hbn_scene)
    add_executable(hbn_cli_animator_commands_tests
        cli_animator_commands.cpp
        "${PROJECT_SOURCE_DIR}/tools/hobi_cli/commands_animator.cpp"
        "${PROJECT_SOURCE_DIR}/tools/hobi_cli/commands_common.cpp"
        "${PROJECT_SOURCE_DIR}/tools/hobi_cli/cli.cpp")
    target_include_directories(hbn_cli_animator_commands_tests
        PRIVATE "${PROJECT_SOURCE_DIR}/tools/hobi_cli" "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(hbn_cli_animator_commands_tests PRIVATE
        "HBN_ANIMATOR_CLI_PROJECT=\"${PROJECT_SOURCE_DIR}/tests/fixtures/editor/project\"")
    target_link_libraries(hbn_cli_animator_commands_tests PRIVATE
        hbn_editor hbn_asset hbn_scene hbn_platform parcel_assets)
    hbn_set_engine_warnings(hbn_cli_animator_commands_tests)
    hbn_set_runtime_library(hbn_cli_animator_commands_tests)
    set_target_properties(hbn_cli_animator_commands_tests PROPERTIES FOLDER "tests")

    add_test(NAME hbn.cli.animator COMMAND hbn_cli_animator_commands_tests)
    set_tests_properties(hbn.cli.animator PROPERTIES
        LABELS "integration;cli;anim"
        TIMEOUT 30)
endif()

add_executable(hbn_cli_input_commands_tests
    cli_input_commands.cpp
    "${PROJECT_SOURCE_DIR}/tools/hobi_cli/commands_input.cpp"
    "${PROJECT_SOURCE_DIR}/tools/hobi_cli/input_plan.cpp"
    "${PROJECT_SOURCE_DIR}/tools/hobi_cli/cli.cpp")
target_include_directories(hbn_cli_input_commands_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/tools/hobi_cli" "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(hbn_cli_input_commands_tests PRIVATE
    HBN_INPUT_TEST_FIXTURE="${PROJECT_SOURCE_DIR}/tests/fixtures/input/player.insys.json")
if(TARGET insys AND TARGET insys_backend_glfw)
    target_compile_definitions(hbn_cli_input_commands_tests PRIVATE HBN_CLI_HAS_INSYS=1)
endif()
target_link_libraries(hbn_cli_input_commands_tests PRIVATE hbn_input parcel_assets)
hbn_set_engine_warnings(hbn_cli_input_commands_tests)
hbn_set_runtime_library(hbn_cli_input_commands_tests)
set_target_properties(hbn_cli_input_commands_tests PROPERTIES FOLDER "tests")

add_test(NAME hbn.cli.input.commands COMMAND hbn_cli_input_commands_tests)
set_tests_properties(hbn.cli.input.commands PROPERTIES
    LABELS "integration;cli;input"
    TIMEOUT 15)

add_executable(hbn_cli_input_doctor_stub_tests
    cli_input_doctor_stub.cpp
    "${PROJECT_SOURCE_DIR}/tools/hobi_cli/commands_input.cpp"
    "${PROJECT_SOURCE_DIR}/tools/hobi_cli/cli.cpp")
target_include_directories(hbn_cli_input_doctor_stub_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/tools/hobi_cli" "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_cli_input_doctor_stub_tests PRIVATE hbn_input parcel_assets)
hbn_set_engine_warnings(hbn_cli_input_doctor_stub_tests)
hbn_set_runtime_library(hbn_cli_input_doctor_stub_tests)
set_target_properties(hbn_cli_input_doctor_stub_tests PROPERTIES FOLDER "tests")

add_test(NAME hbn.cli.input.doctor_stub COMMAND hbn_cli_input_doctor_stub_tests)
set_tests_properties(hbn.cli.input.doctor_stub PROPERTIES
    LABELS "integration;cli;input"
    TIMEOUT 15)

if(TARGET hobi_cli AND TARGET insys AND TARGET insys_backend_glfw)
    add_test(NAME hbn.cli.input
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_input"
            "-DFIXTURES=${PROJECT_SOURCE_DIR}/tests/fixtures/input"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_input_smoke.cmake")
    set_tests_properties(hbn.cli.input PROPERTIES
        LABELS "integration;cli;input"
        TIMEOUT 120)

    add_test(NAME hbn.cli.input.replay
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_input_replay"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_input_replay.cmake")
    set_tests_properties(hbn.cli.input.replay PROPERTIES
        LABELS "integration;cli;input"
        TIMEOUT 120)
endif()

add_executable(hbn_app_window_smoke app_window_smoke.cpp)
target_link_libraries(hbn_app_window_smoke PRIVATE hbn_app)
hbn_set_engine_warnings(hbn_app_window_smoke)
hbn_set_runtime_library(hbn_app_window_smoke)
set_target_properties(hbn_app_window_smoke PROPERTIES FOLDER "tests")

add_test(NAME hbn.integration.app_window COMMAND hbn_app_window_smoke)
set_tests_properties(hbn.integration.app_window PROPERTIES
    LABELS integration
    SKIP_RETURN_CODE 77
    TIMEOUT 15)

if(WIN32 AND TARGET hbn_sample_pack AND TARGET hobi_new_game AND TARGET hbg_asset)
    set(hbn_sample_fixture_root "${CMAKE_CURRENT_BINARY_DIR}/sample_assets")
    set(hbn_sample_pack_command hbn_sample_pack "${hbn_sample_fixture_root}")
    set(hbn_game_gpu_effect "")
    set(hbn_game_gpu_label "hdrp")
    if(HBN_HAS_HDRP)
        set(hbn_game_gpu_effect "${HBN_HDRP_ROOT}/vfx/tests/assets/minimal_unlit.vfxb")
    elseif(HBN_ECS_VFX_ROOT)
        set(hbn_game_gpu_effect "${HBN_ECS_VFX_ROOT}/tests/assets/minimal_unlit.vfxb")
        set(hbn_game_gpu_label "ecs")
    endif()
    if(hbn_game_gpu_effect AND EXISTS "${hbn_game_gpu_effect}")
        list(APPEND hbn_sample_pack_command "--gpu-effect=${hbn_game_gpu_effect}")
    else()
        set(hbn_game_gpu_effect "")
    endif()
    add_test(NAME hbn.asset.sample_pack_create
        COMMAND ${hbn_sample_pack_command})
    set_tests_properties(hbn.asset.sample_pack_create PROPERTIES
        LABELS "asset;fixture"
        FIXTURES_SETUP hbn_sample_assets
        TIMEOUT 30)

    if(TARGET hbn_packager AND HBN_SCRIPTING_DOTNET_AVAILABLE AND HBN_SCRIPTING_NETHOST_DLL)
        set(hbn_packager_fixture_root "${CMAKE_CURRENT_BINARY_DIR}/packaged_game")
        add_test(NAME hbn.packager.package_game
            COMMAND $<TARGET_FILE:hbn_packager>
                "--game=$<TARGET_FILE:hobi_new_game>"
                "--assets=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
                "--output=${hbn_packager_fixture_root}/output"
                --package=hbn_sample --package-version=1.0.0 --force
                "--script-assembly=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.TestScripts.dll"
                "--script-runtime-config=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json"
                "--script-bootstrap=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll"
                --script-class=CounterScript)
        set_tests_properties(hbn.packager.package_game PROPERTIES
            LABELS "integration;packager"
            FIXTURES_REQUIRED hbn_sample_assets
            FIXTURES_SETUP hbn_packaged_game
            TIMEOUT 60)

        add_test(NAME hbn.packager.run_packaged_game
            COMMAND "${CMAKE_COMMAND}" -E chdir "${hbn_packager_fixture_root}/output"
                cmd /c run.bat --headless --frames=6 --no-audio --expect-scene
                --script-expect-instances=1
                --vfx-effect=effects/minimal.vfx.json --vfx-expect-particles=1)
        set_tests_properties(hbn.packager.run_packaged_game PROPERTIES
            LABELS "integration;packager"
            FIXTURES_REQUIRED hbn_packaged_game
            TIMEOUT 30)
    endif()
    add_test(NAME hbn.integration.game_assets
        COMMAND hobi_new_game --headless --frames=3
            "--assets-root=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
            --package=hbn_sample --expect-scene --expect-scene-objects=1
            --vfx-effect=effects/minimal.vfx.json --vfx-expect-particles=1
            --asset-budget-ms=2.0 --max-scene-update-ms=8.0)
set_tests_properties(hbn.integration.game_assets PROPERTIES
        LABELS integration
        FIXTURES_REQUIRED hbn_sample_assets
        TIMEOUT 30)

    set(hbn_humanoid_fixture_root "${CMAKE_CURRENT_BINARY_DIR}/humanoid_assets")
    add_test(NAME hbn.asset.humanoid_pack_create
        COMMAND hbn_sample_pack "${hbn_humanoid_fixture_root}" --humanoid)
    set_tests_properties(hbn.asset.humanoid_pack_create PROPERTIES
        LABELS "asset;fixture;animation"
        FIXTURES_SETUP hbn_humanoid_assets
        TIMEOUT 30)

    add_test(NAME hbn.integration.game_humanoid_assets
        COMMAND hobi_new_game --headless --realtime --frames=30 --no-audio
            --expect-scene --expect-scene-objects=1 --expect-animation-samples=1
            "--assets-root=${hbn_humanoid_fixture_root}/package/windows/hbn_sample/1.0.0"
            --package=hbn_sample --scene=scenes/humanoid.hbnscene)
    set_tests_properties(hbn.integration.game_humanoid_assets PROPERTIES
        LABELS "integration;animation"
        FIXTURES_REQUIRED hbn_humanoid_assets
        TIMEOUT 60)

    add_test(NAME hbn.integration.game_humanoid_parcel_animation
        COMMAND hobi_new_game --headless --realtime --frames=30 --no-audio
            --expect-scene --expect-scene-objects=1 --expect-animation-samples=1
            "--assets-root=${hbn_humanoid_fixture_root}/package/windows/hbn_sample/1.0.0"
            --package=hbn_sample --scene=scenes/humanoid_parcel.hbnscene
            --expect-animation-motion=0.001)
    set_tests_properties(hbn.integration.game_humanoid_parcel_animation PROPERTIES
        LABELS "integration;animation"
        FIXTURES_REQUIRED hbn_humanoid_assets
        TIMEOUT 60)

    if(TARGET hbn_scene AND TARGET hbn_asset AND TARGET hbn_render AND TARGET hbn_vfx AND
       TARGET Tracy::TracyClient)
        add_executable(hbn_asset_scene_smoke
            asset_scene_smoke.cpp
            "${PROJECT_SOURCE_DIR}/game/asset_scene.cpp")
        target_include_directories(hbn_asset_scene_smoke PRIVATE
            "${PROJECT_SOURCE_DIR}/game"
            "${VCPKG_INSTALLED_DIR}/x64-windows/include/tracy")
        target_link_libraries(hbn_asset_scene_smoke PRIVATE
            hbn_scene hbn_asset hbn_animation hbn_render hbn_vfx hbn_world hbn_platform
            hbn_core hbn_profile Tracy::TracyClient hbg_app)
        hbn_set_engine_warnings(hbn_asset_scene_smoke)
        hbn_set_runtime_library(hbn_asset_scene_smoke)
        set_target_properties(hbn_asset_scene_smoke PROPERTIES FOLDER "tests")

        add_test(NAME hbn.asset.humanoid_scene_animation
            COMMAND hbn_asset_scene_smoke
                "--assets-root=${hbn_humanoid_fixture_root}/package/windows/hbn_sample/1.0.0"
                --package=hbn_sample --scene=scenes/humanoid.hbnscene --frames=60)
        set_tests_properties(hbn.asset.humanoid_scene_animation PROPERTIES
            LABELS "asset;animation"
            FIXTURES_REQUIRED hbn_humanoid_assets
            TIMEOUT 30)
    endif()

    add_test(NAME hbn.integration.game_scene_vfx
        COMMAND hobi_new_game --headless --frames=3 --no-audio --expect-scene
            --expect-scene-objects=1
            "--assets-root=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
            --package=hbn_sample --scene=scenes/minimal.hbnscene
            --vfx-expect-particles=1)
    set_tests_properties(hbn.integration.game_scene_vfx PROPERTIES
        LABELS "integration;vfx"
        FIXTURES_REQUIRED hbn_sample_assets
        TIMEOUT 30)

    add_test(NAME hbn.integration.game_vfx_render
        COMMAND hobi_new_game --window --frames=6 --no-audio --expect-scene
            --expect-scene-objects=1
            "--assets-root=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
            --package=hbn_sample --scene=scenes/minimal.hbnscene
            --vfx-expect-particles=1 --render
            "--screenshot=${hbn_sample_fixture_root}/game_vfx_render.png")
    set_tests_properties(hbn.integration.game_vfx_render PROPERTIES
        LABELS "integration;vfx;render"
        FIXTURES_REQUIRED hbn_sample_assets
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 60)

    if(TARGET bimg_decode)
        add_executable(hbn_game_screenshot_check game_screenshot_check.cpp)
        target_link_libraries(hbn_game_screenshot_check PRIVATE bimg_decode bimg)
        hbn_set_engine_warnings(hbn_game_screenshot_check)
        hbn_set_runtime_library(hbn_game_screenshot_check)
        set_target_properties(hbn_game_screenshot_check PROPERTIES FOLDER tests)

        add_test(NAME hbn.integration.game_render_pixels
            COMMAND hbn_game_screenshot_check
                "--screenshot=${hbn_sample_fixture_root}/game_vfx_render.png")
set_tests_properties(hbn.integration.game_render_pixels PROPERTIES
            LABELS "integration;vfx;render"
            DEPENDS hbn.integration.game_vfx_render
            SKIP_RETURN_CODE 77
            TIMEOUT 20)

        add_test(NAME hbn.integration.game_humanoid_render
            COMMAND hobi_new_game --window --realtime --frames=20 --no-audio
                --expect-scene --expect-scene-objects=1 --expect-animation-samples=1
                "--assets-root=${hbn_humanoid_fixture_root}/package/windows/hbn_sample/1.0.0"
                --package=hbn_sample --scene=scenes/humanoid.hbnscene --render
                "--screenshot=${hbn_humanoid_fixture_root}/game_humanoid.png")
        set_tests_properties(hbn.integration.game_humanoid_render PROPERTIES
            LABELS "integration;animation;render"
            FIXTURES_REQUIRED hbn_humanoid_assets
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 180)

        add_test(NAME hbn.integration.game_humanoid_pixels
            COMMAND hbn_game_screenshot_check --humanoid
                "--screenshot=${hbn_humanoid_fixture_root}/game_humanoid.png")
        set_tests_properties(hbn.integration.game_humanoid_pixels PROPERTIES
            LABELS "integration;animation;render"
            DEPENDS hbn.integration.game_humanoid_render
            SKIP_RETURN_CODE 77
            TIMEOUT 20)
    endif()

    if(WIN32 AND hbn_game_gpu_effect)
        add_test(NAME hbn.integration.game_gpu_vfx
            COMMAND hobi_new_game --window --frames=6 --no-audio --expect-scene
                --expect-scene-objects=1
                "--assets-root=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
                --package=hbn_sample --vfx-effect=effects/minimal_unlit.vfxb
                --vfx-expect-gpu=1 --render
                "--screenshot=${hbn_sample_fixture_root}/game_gpu_vfx.png")
        set_tests_properties(hbn.integration.game_gpu_vfx PROPERTIES
            LABELS "integration;vfx;render;${hbn_game_gpu_label}"
            FIXTURES_REQUIRED hbn_sample_assets
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 60)
        if(TARGET hbn_game_screenshot_check)
            add_test(NAME hbn.integration.game_gpu_pixels
                COMMAND hbn_game_screenshot_check
                    "--screenshot=${hbn_sample_fixture_root}/game_gpu_vfx.png")
            set_tests_properties(hbn.integration.game_gpu_pixels PROPERTIES
                LABELS "integration;vfx;render;${hbn_game_gpu_label}"
                DEPENDS hbn.integration.game_gpu_vfx
                SKIP_RETURN_CODE 77
                TIMEOUT 20)
        endif()
        add_test(NAME hbn.integration.game_gpu_json
            COMMAND hobi_new_game --window --frames=6 --no-audio --expect-scene
                --expect-scene-objects=1
                "--assets-root=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
                --package=hbn_sample --vfx-effect=effects/minimal_gpu.vfx.json
                --vfx-expect-gpu=1 --render
                "--screenshot=${hbn_sample_fixture_root}/game_gpu_json.png")
        set_tests_properties(hbn.integration.game_gpu_json PROPERTIES
            LABELS "integration;vfx;render;${hbn_game_gpu_label}"
            FIXTURES_REQUIRED hbn_sample_assets
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 60)
        if(TARGET hbn_game_screenshot_check)
            add_test(NAME hbn.integration.game_gpu_json_pixels
                COMMAND hbn_game_screenshot_check
                    "--screenshot=${hbn_sample_fixture_root}/game_gpu_json.png")
            set_tests_properties(hbn.integration.game_gpu_json_pixels PROPERTIES
                LABELS "integration;vfx;render;${hbn_game_gpu_label}"
                DEPENDS hbn.integration.game_gpu_json
                SKIP_RETURN_CODE 77
                TIMEOUT 20)
        endif()
    endif()
endif()

add_library(hbn_test_support STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../support/screenshot_compare.cpp")
target_include_directories(hbn_test_support PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../support")
if(TARGET bimg_decode)
    target_link_libraries(hbn_test_support PUBLIC bimg_decode)
    target_compile_definitions(hbn_test_support PUBLIC HBN_TEST_SCREENSHOT_TOLERANCE=1)
endif()
hbn_set_engine_warnings(hbn_test_support)
hbn_set_runtime_library(hbn_test_support)
set_target_properties(hbn_test_support PROPERTIES FOLDER "tests")

if(TARGET hbn_terrain AND TARGET hbn_render AND TARGET hbn_scene AND TARGET hbn_asset AND
   TARGET hbg_app AND TARGET bimg_decode)
    add_executable(hbn_terrain_render_smoke terrain_render_smoke.cpp)
    target_link_libraries(hbn_terrain_render_smoke PRIVATE
        hbn_test_support hbn_terrain hbn_scene hbn_asset hbn_render hbg_app)
    if(TARGET ecs_core)
        target_link_libraries(hbn_terrain_render_smoke PRIVATE ecs_core)
    endif()
    if(TARGET ecs_gpu)
        target_link_libraries(hbn_terrain_render_smoke PRIVATE ecs_gpu)
    endif()
    hbn_set_engine_warnings(hbn_terrain_render_smoke)
    hbn_set_runtime_library(hbn_terrain_render_smoke)
    set_target_properties(hbn_terrain_render_smoke PROPERTIES FOLDER "tests")

    add_executable(hbn_terrain_lod_render_smoke terrain_lod_render_smoke.cpp)
    target_link_libraries(hbn_terrain_lod_render_smoke PRIVATE
        hbn_test_support hbn_terrain hbn_scene hbn_asset hbn_render hbg_app)
    if(TARGET ecs_core)
        target_link_libraries(hbn_terrain_lod_render_smoke PRIVATE ecs_core)
    endif()
    if(TARGET ecs_gpu)
        target_link_libraries(hbn_terrain_lod_render_smoke PRIVATE ecs_gpu)
    endif()
    hbn_set_engine_warnings(hbn_terrain_lod_render_smoke)
    hbn_set_runtime_library(hbn_terrain_lod_render_smoke)
    set_target_properties(hbn_terrain_lod_render_smoke PROPERTIES FOLDER "tests")

    add_executable(hbn_terrain_splat_render_smoke terrain_splat_render_smoke.cpp)
    target_link_libraries(hbn_terrain_splat_render_smoke PRIVATE
        hbn_test_support hbn_render hbn_asset hbg_app)
    if(TARGET ecs_core)
        target_link_libraries(hbn_terrain_splat_render_smoke PRIVATE ecs_core)
    endif()
    if(TARGET ecs_gpu)
        target_link_libraries(hbn_terrain_splat_render_smoke PRIVATE ecs_gpu)
    endif()
    hbn_set_engine_warnings(hbn_terrain_splat_render_smoke)
    hbn_set_runtime_library(hbn_terrain_splat_render_smoke)
    set_target_properties(hbn_terrain_splat_render_smoke PROPERTIES FOLDER "tests")

    set(hbn_terrain_splat_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_terrain_splat_d3d11.png")

    set(hbn_terrain_lod_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_terrain_lod.png")
    if(TARGET ecs_core)
        set(hbn_terrain_character_d3d11_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_terrain_character_d3d11.png")
        set(hbn_terrain_character_vulkan_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_terrain_character_d3d11.png")
    else()
        set(hbn_terrain_character_d3d11_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_terrain_character_hdrp_d3d11.png")
    endif()

    if(TARGET hbn_physics)
        add_executable(hbn_terrain_character_render_smoke terrain_character_render_smoke.cpp)
        target_link_libraries(hbn_terrain_character_render_smoke PRIVATE
            hbn_test_support hbn_terrain hbn_scene hbn_asset hbn_physics hbn_render hbg_app)
        if(TARGET ecs_core)
            target_link_libraries(hbn_terrain_character_render_smoke PRIVATE ecs_core)
        endif()
        if(TARGET ecs_gpu)
            target_link_libraries(hbn_terrain_character_render_smoke PRIVATE ecs_gpu)
        endif()
        hbn_set_engine_warnings(hbn_terrain_character_render_smoke)
        hbn_set_runtime_library(hbn_terrain_character_render_smoke)
        set_target_properties(hbn_terrain_character_render_smoke PROPERTIES FOLDER "tests")
    endif()

    if(WIN32)
        add_test(NAME hbn.render.terrain_d3d11
            COMMAND hbn_terrain_render_smoke --backend=d3d11 --frames=3
                --screenshot=hbn_terrain_render_smoke_d3d11.png)
        set_tests_properties(hbn.render.terrain_d3d11 PROPERTIES
            LABELS "render;terrain"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 60)

        add_test(NAME hbn.render.terrain_lod_d3d11
            COMMAND hbn_terrain_lod_render_smoke --backend=d3d11 --frames=3
                --screenshot=hbn_terrain_lod_render_smoke_d3d11.png
                "--golden=${hbn_terrain_lod_golden}"
                "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
        set_tests_properties(hbn.render.terrain_lod_d3d11 PROPERTIES
            LABELS "render;terrain"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 60)

        add_test(NAME hbn.render.terrain_splat_d3d11
            COMMAND hbn_terrain_splat_render_smoke --backend=d3d11 --frames=3
                --screenshot=hbn_terrain_splat_render_smoke_d3d11.png
                "--golden=${hbn_terrain_splat_golden}"
                "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
        set_tests_properties(hbn.render.terrain_splat_d3d11 PROPERTIES
            LABELS "render;terrain;splat"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 60)

        if(TARGET hbn_physics)
            add_test(NAME hbn.render.terrain_character_d3d11
                COMMAND hbn_terrain_character_render_smoke --backend=d3d11 --frames=3
                    --screenshot=hbn_terrain_character_render_smoke_d3d11.png
                    "--golden=${hbn_terrain_character_d3d11_golden}"
                    "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
            set_tests_properties(hbn.render.terrain_character_d3d11 PROPERTIES
                LABELS "render;terrain;physics"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)
        endif()

        if(TARGET ecs_core)
            add_test(NAME hbn.render.terrain_vulkan
                COMMAND hbn_terrain_render_smoke --backend=vulkan --frames=3
                    --screenshot=hbn_terrain_render_smoke_vulkan.png)
            set_tests_properties(hbn.render.terrain_vulkan PROPERTIES
                LABELS "render;terrain"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)

            add_test(NAME hbn.render.terrain_lod_vulkan
                COMMAND hbn_terrain_lod_render_smoke --backend=vulkan --frames=3
                    --screenshot=hbn_terrain_lod_render_smoke_vulkan.png
                    "--golden=${hbn_terrain_lod_golden}"
                    "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
            set_tests_properties(hbn.render.terrain_lod_vulkan PROPERTIES
                LABELS "render;terrain"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)

            add_test(NAME hbn.render.terrain_splat_vulkan
                COMMAND hbn_terrain_splat_render_smoke --backend=vulkan --frames=3
                    --screenshot=hbn_terrain_splat_render_smoke_vulkan.png
                    "--golden=${hbn_terrain_splat_golden}"
                    "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
            set_tests_properties(hbn.render.terrain_splat_vulkan PROPERTIES
                LABELS "render;terrain;splat"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)

            if(TARGET hbn_physics)
                add_test(NAME hbn.render.terrain_character_vulkan
                    COMMAND hbn_terrain_character_render_smoke --backend=vulkan --frames=3
                        --screenshot=hbn_terrain_character_render_smoke_vulkan.png
                        "--golden=${hbn_terrain_character_vulkan_golden}"
                        "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
                set_tests_properties(hbn.render.terrain_character_vulkan PROPERTIES
                    LABELS "render;terrain;physics"
                    RESOURCE_LOCK hbn_gpu
                    SKIP_RETURN_CODE 77
                    TIMEOUT 60)
            endif()
        endif()
    endif()
endif()

if(TARGET hbn_vegetation AND TARGET hbn_render AND TARGET hbn_scene AND TARGET hbn_asset AND
   TARGET hbg_app AND TARGET bimg_decode)
    add_executable(hbn_vegetation_render_smoke vegetation_render_smoke.cpp)
    target_link_libraries(hbn_vegetation_render_smoke PRIVATE
        hbn_test_support hbn_vegetation hbn_scene hbn_asset hbn_render hbg_app)
    if(TARGET ecs_core)
        target_link_libraries(hbn_vegetation_render_smoke PRIVATE ecs_core)
    endif()
    if(TARGET ecs_gpu)
        target_link_libraries(hbn_vegetation_render_smoke PRIVATE ecs_gpu)
    endif()
    hbn_set_engine_warnings(hbn_vegetation_render_smoke)
    hbn_set_runtime_library(hbn_vegetation_render_smoke)
    set_target_properties(hbn_vegetation_render_smoke PROPERTIES FOLDER "tests")

    if(TARGET ecs_core)
        set(hbn_vegetation_render_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_vegetation_render_d3d11.png")
    else()
        set(hbn_vegetation_render_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_vegetation_render_hdrp_d3d11.png")
    endif()

    if(WIN32)
        add_test(NAME hbn.render.vegetation_d3d11
            COMMAND hbn_vegetation_render_smoke --backend=d3d11 --frames=3
                --screenshot=hbn_vegetation_render_smoke_d3d11.png
                "--golden=${hbn_vegetation_render_golden}"
                "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
        set_tests_properties(hbn.render.vegetation_d3d11 PROPERTIES
            LABELS "render;vegetation"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 60)
        if(TARGET ecs_core)
            add_test(NAME hbn.render.vegetation_vulkan
                COMMAND hbn_vegetation_render_smoke --backend=vulkan --frames=3
                    --screenshot=hbn_vegetation_render_smoke_vulkan.png
                    "--golden=${hbn_vegetation_render_golden}"
                    "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
            set_tests_properties(hbn.render.vegetation_vulkan PROPERTIES
                LABELS "render;vegetation"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)
            add_test(NAME hbn.render.vegetation_instanced_d3d11
                COMMAND hbn_vegetation_render_smoke --backend=d3d11 --frames=3 --instanced
                    --screenshot=hbn_vegetation_render_smoke_instanced_d3d11.png)
            set_tests_properties(hbn.render.vegetation_instanced_d3d11 PROPERTIES
                LABELS "render;vegetation"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)
            add_test(NAME hbn.render.vegetation_instanced_vulkan
                COMMAND hbn_vegetation_render_smoke --backend=vulkan --frames=3 --instanced
                    --screenshot=hbn_vegetation_render_smoke_instanced_vulkan.png)
            set_tests_properties(hbn.render.vegetation_instanced_vulkan PROPERTIES
                LABELS "render;vegetation"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 60)
        endif()
    endif()
endif()
if(WIN32 AND TARGET hbn_session AND TARGET hbn_secondary AND TARGET hbg_app)
    add_executable(hbn_secondary_session_smoke secondary_session_smoke.cpp)
    target_link_libraries(hbn_secondary_session_smoke PRIVATE
        hbn_test_support hbn_session hbn_secondary hbn_physics hbg_app)
    hbn_set_engine_warnings(hbn_secondary_session_smoke)
    hbn_set_runtime_library(hbn_secondary_session_smoke)
    set_target_properties(hbn_secondary_session_smoke PROPERTIES FOLDER "tests")
    if(HBN_SCRIPTING_NETHOST_DLL)
        add_custom_command(TARGET hbn_secondary_session_smoke POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hbn_secondary_session_smoke>"
            VERBATIM)
    endif()

    add_test(NAME hbn.secondary.session_smoke COMMAND hbn_secondary_session_smoke)
    set_tests_properties(hbn.secondary.session_smoke PROPERTIES
        LABELS "render;secondary;session"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 60)

    if(NOT HBN_HAS_HDRP)
        add_test(NAME hbn.secondary.cloth_d3d11
            COMMAND hbn_secondary_session_smoke --cloth
                --screenshot=hbn_secondary_cloth_d3d11.png
                "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_secondary_cloth_ecs_d3d11.png")
        set_tests_properties(hbn.secondary.cloth_d3d11 PROPERTIES
            LABELS "render;secondary;session;cloth;golden"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 90)
    endif()
endif()

if(WIN32 AND TARGET hbg_app AND TARGET hbn_render AND NOT TARGET ecs_core)
    add_executable(hbn_hdrp_render_smoke render_hdrp_smoke.cpp)
    target_link_libraries(hbn_hdrp_render_smoke PRIVATE hbn_test_support hbn_render hbn_scene hbg_app)
    if(TARGET bimg_decode)
        target_link_libraries(hbn_hdrp_render_smoke PRIVATE bimg_decode)
    endif()
    if(TARGET hbn_physics)
        target_link_libraries(hbn_hdrp_render_smoke PRIVATE hbn_physics)
        target_compile_definitions(hbn_hdrp_render_smoke PRIVATE HBN_HDRP_HAS_PHYSICS=1)
        if(TARGET Jolt::Jolt)
            add_custom_command(TARGET hbn_hdrp_render_smoke POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:Jolt::Jolt>" "$<TARGET_FILE_DIR:hbn_hdrp_render_smoke>"
                VERBATIM)
        endif()
    endif()
    hbn_set_engine_warnings(hbn_hdrp_render_smoke)
    hbn_set_runtime_library(hbn_hdrp_render_smoke)
    set_target_properties(hbn_hdrp_render_smoke PROPERTIES FOLDER "tests")

    set(hbn_hdrp_sprite_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_sprite_d3d11.png")
    add_test(NAME hbn.render.hdrp_smoke_d3d11
        COMMAND hbn_hdrp_render_smoke "--golden=${hbn_hdrp_sprite_golden}")
    set_tests_properties(hbn.render.hdrp_smoke_d3d11 PROPERTIES
        LABELS "render;hdrp;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    add_test(NAME hbn.render.hdrp_material_override_d3d11
        COMMAND hbn_hdrp_render_smoke --material-override --backend=d3d11
            "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_material_override_d3d11.png")
    set_tests_properties(hbn.render.hdrp_material_override_d3d11 PROPERTIES
        LABELS "render;hdrp;material"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    add_test(NAME hbn.render.hdrp_dynamic_mesh_d3d11
        COMMAND hbn_hdrp_render_smoke --dynamic-mesh --backend=d3d11)
    set_tests_properties(hbn.render.hdrp_dynamic_mesh_d3d11 PROPERTIES
        LABELS "render;hdrp;dynamic_mesh"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    add_test(NAME hbn.render.hdrp_dynamic_mesh_vulkan
        COMMAND hbn_hdrp_render_smoke --dynamic-mesh --backend=vulkan)
    set_tests_properties(hbn.render.hdrp_dynamic_mesh_vulkan PROPERTIES
        LABELS "render;hdrp;dynamic_mesh"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    foreach(hbn_secondary_scene IN ITEMS flag cape)
        foreach(hbn_secondary_backend IN ITEMS d3d11 vulkan)
            add_test(NAME hbn.secondary.${hbn_secondary_scene}_hdrp_${hbn_secondary_backend}
                COMMAND hbn_hdrp_render_smoke --scene=${hbn_secondary_scene}
                    --backend=${hbn_secondary_backend}
                    --screenshot=hbn_secondary_${hbn_secondary_scene}_hdrp_${hbn_secondary_backend}.png
                    "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_secondary_${hbn_secondary_scene}_hdrp_${hbn_secondary_backend}.png")
            set_tests_properties(
                hbn.secondary.${hbn_secondary_scene}_hdrp_${hbn_secondary_backend} PROPERTIES
                LABELS "render;hdrp;secondary;golden;dynamic_mesh"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
                TIMEOUT 60)
        endforeach()
    endforeach()

    if(TARGET hbn_physics)
        foreach(hbn_secondary_backend IN ITEMS d3d11 vulkan)
            add_test(NAME hbn.secondary.cloth_hdrp_${hbn_secondary_backend}
                COMMAND hbn_hdrp_render_smoke --scene=jolt
                    --backend=${hbn_secondary_backend}
                    --screenshot=hbn_secondary_cloth_hdrp_${hbn_secondary_backend}.png
                    "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_secondary_cloth_hdrp_${hbn_secondary_backend}.png")
            set_tests_properties(hbn.secondary.cloth_hdrp_${hbn_secondary_backend} PROPERTIES
                LABELS "render;hdrp;secondary;golden;dynamic_mesh;cloth"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
                TIMEOUT 90)
        endforeach()
    endif()

    set(hbn_hdrp_sprite_alpha_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_sprite_alpha_d3d11.png")
    add_test(NAME hbn.render.hdrp_sprite_alpha_d3d11
        COMMAND hbn_hdrp_render_smoke --sprite-alpha
            "--golden=${hbn_hdrp_sprite_alpha_golden}")
    set_tests_properties(hbn.render.hdrp_sprite_alpha_d3d11 PROPERTIES
        LABELS "render;hdrp;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    set(hbn_hdrp_sprite_skin_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_sprite_skin_d3d11.png")
    add_test(NAME hbn.render.hdrp_sprite_skin_d3d11
        COMMAND hbn_hdrp_render_smoke --sprite-skin
            "--golden=${hbn_hdrp_sprite_skin_golden}")
    set_tests_properties(hbn.render.hdrp_sprite_skin_d3d11 PROPERTIES
        LABELS "render;hdrp;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    set(hbn_hdrp_sprite_mask_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_sprite_mask_d3d11.png")
    add_test(NAME hbn.render.hdrp_sprite_mask_d3d11
        COMMAND hbn_hdrp_render_smoke --sprite-mask
            "--golden=${hbn_hdrp_sprite_mask_golden}")
    set_tests_properties(hbn.render.hdrp_sprite_mask_d3d11 PROPERTIES
        LABELS "render;hdrp;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    set(hbn_hdrp_debug_draw_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_hdrp_debug_draw_d3d11.png")
    add_test(NAME hbn.render.hdrp_debug_draw_d3d11
        COMMAND hbn_hdrp_render_smoke --scene=debug_draw --backend=d3d11
            --screenshot=hbn_render_hdrp_debug_draw_d3d11.png
            "--golden=${hbn_hdrp_debug_draw_golden}"
            "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
    set_tests_properties(hbn.render.hdrp_debug_draw_d3d11 PROPERTIES
        LABELS "render;hdrp;debug;draw"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

set(hbn_hdrp_planar_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_planar_d3d11.png")
    add_test(NAME hbn.render.hdrp_planar_d3d11
        COMMAND hbn_hdrp_render_smoke --planar
            "--golden=${hbn_hdrp_planar_golden}")
    set_tests_properties(hbn.render.hdrp_planar_d3d11 PROPERTIES
        LABELS "render;hdrp;planar"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
        TIMEOUT 60)

    foreach(hbn_hdrp_planar_mode cookie normal shadow volume)
        set(hbn_hdrp_planar_mode_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_hdrp_planar_${hbn_hdrp_planar_mode}_d3d11.png")
        add_test(NAME hbn.render.hdrp_planar_${hbn_hdrp_planar_mode}_d3d11
            COMMAND hbn_hdrp_render_smoke "--planar-${hbn_hdrp_planar_mode}"
                "--golden=${hbn_hdrp_planar_mode_golden}")
        set_tests_properties(hbn.render.hdrp_planar_${hbn_hdrp_planar_mode}_d3d11 PROPERTIES
            LABELS "render;hdrp;planar"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            ENVIRONMENT "HBN_INPUT_ROOT=${HBN_INPUT_ROOT}"
            TIMEOUT 60)
    endforeach()

    if(TARGET hbn_scene)
        add_executable(hbn_hdrp_scene_sync hdrp_scene_sync.cpp)
        target_link_libraries(hbn_hdrp_scene_sync PRIVATE hbn_scene hbn_asset hbn_render hbg_app)
        hbn_set_engine_warnings(hbn_hdrp_scene_sync)
        hbn_set_runtime_library(hbn_hdrp_scene_sync)
        set_target_properties(hbn_hdrp_scene_sync PROPERTIES FOLDER "tests")

        add_test(NAME hbn.scene.hdrp_sync COMMAND hbn_hdrp_scene_sync)
        set_tests_properties(hbn.scene.hdrp_sync PROPERTIES
            LABELS "scene;hdrp"
            TIMEOUT 30)
    endif()

    add_executable(hbn_ui_hdrp_smoke ui_hdrp_smoke.cpp)
    target_link_libraries(hbn_ui_hdrp_smoke PRIVATE hbn_render hbg_app)
    if(TARGET bimg_decode)
        target_link_libraries(hbn_ui_hdrp_smoke PRIVATE bimg_decode)
    endif()
    hbn_set_engine_warnings(hbn_ui_hdrp_smoke)
    hbn_set_runtime_library(hbn_ui_hdrp_smoke)
    set_target_properties(hbn_ui_hdrp_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.ui.hdrp_d3d11 COMMAND hbn_ui_hdrp_smoke)
    set_tests_properties(hbn.ui.hdrp_d3d11 PROPERTIES
        LABELS "ui;hdrp"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_executable(hbn_hdrp_culling_smoke hdrp_culling_smoke.cpp)
    target_link_libraries(hbn_hdrp_culling_smoke PRIVATE hbn_render hbg_app)
    if(TARGET bimg_decode)
        target_link_libraries(hbn_hdrp_culling_smoke PRIVATE bimg_decode)
    endif()
    hbn_set_engine_warnings(hbn_hdrp_culling_smoke)
    hbn_set_runtime_library(hbn_hdrp_culling_smoke)
    set_target_properties(hbn_hdrp_culling_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.render.hdrp_culling_mask COMMAND hbn_hdrp_culling_smoke)
    set_tests_properties(hbn.render.hdrp_culling_mask PROPERTIES
        LABELS "render;hdrp"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.hdrp_culling_mask_all
        COMMAND hbn_hdrp_culling_smoke --mask-all)
    set_tests_properties(hbn.render.hdrp_culling_mask_all PROPERTIES
        LABELS "render;hdrp"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_executable(hbn_hdrp_fog_smoke hdrp_fog_smoke.cpp)
    target_link_libraries(hbn_hdrp_fog_smoke PRIVATE hbn_render hbg_app)
    if(TARGET bimg_decode)
        target_link_libraries(hbn_hdrp_fog_smoke PRIVATE bimg_decode)
    endif()
    hbn_set_engine_warnings(hbn_hdrp_fog_smoke)
    hbn_set_runtime_library(hbn_hdrp_fog_smoke)
    set_target_properties(hbn_hdrp_fog_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.render.hdrp_fog_d3d11 COMMAND hbn_hdrp_fog_smoke)
    set_tests_properties(hbn.render.hdrp_fog_d3d11 PROPERTIES
        LABELS "render;hdrp"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_executable(hbn_hdrp_settings_smoke hdrp_settings_smoke.cpp)
    target_link_libraries(hbn_hdrp_settings_smoke PRIVATE hbn_scene hbn_render hbg_app)
    hbn_set_engine_warnings(hbn_hdrp_settings_smoke)
    hbn_set_runtime_library(hbn_hdrp_settings_smoke)
    set_target_properties(hbn_hdrp_settings_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.render.hdrp_scene_settings COMMAND hbn_hdrp_settings_smoke)
    set_tests_properties(hbn.render.hdrp_scene_settings PROPERTIES
        LABELS "render;hdrp"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    if(TARGET hbn_vfx)
        add_executable(hbn_hdrp_vfx_smoke vfx_smoke.cpp)
        target_link_libraries(hbn_hdrp_vfx_smoke PRIVATE
            hbn_vfx hbn_scene hbn_asset hbn_render hbg_app)
        if(TARGET bimg_decode)
            target_link_libraries(hbn_hdrp_vfx_smoke PRIVATE bimg_decode)
        endif()
        hbn_set_engine_warnings(hbn_hdrp_vfx_smoke)
        hbn_set_runtime_library(hbn_hdrp_vfx_smoke)
        set_target_properties(hbn_hdrp_vfx_smoke PROPERTIES FOLDER "tests")

        add_test(NAME hbn.vfx.hdrp_d3d11
            COMMAND hbn_hdrp_vfx_smoke --screenshot=hbn_vfx_hdrp_d3d11.png)
        set_tests_properties(hbn.vfx.hdrp_d3d11 PROPERTIES
            LABELS "vfx;render;hdrp"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
        add_test(NAME hbn.vfx.hdrp_soft_d3d11
            COMMAND hbn_hdrp_vfx_smoke --occluder --screenshot=hbn_vfx_hdrp_soft_d3d11.png)
        set_tests_properties(hbn.vfx.hdrp_soft_d3d11 PROPERTIES
            LABELS "vfx;render;hdrp"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)

        set(hbn_vfx_gpu_asset_dir
            "${HBN_HDRP_ROOT}/vfx/tests/assets")
        set(hbn_vfx_gpu_asset
            "${hbn_vfx_gpu_asset_dir}/minimal_unlit.vfxb")
        if(EXISTS "${hbn_vfx_gpu_asset}")
            add_test(NAME hbn.vfx.hdrp_gpu_d3d11
                COMMAND hbn_hdrp_vfx_smoke
                    --screenshot=hbn_vfx_hdrp_gpu_d3d11.png
                    "--asset-root=${hbn_vfx_gpu_asset_dir}"
                    --asset=minimal_unlit.vfxb)
            set_tests_properties(hbn.vfx.hdrp_gpu_d3d11 PROPERTIES
                LABELS "vfx;render;hdrp"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 30)
        endif()
        set(hbn_vfx_json_asset_dir "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/vfx")
        if(EXISTS "${hbn_vfx_json_asset_dir}/minimal_gpu.vfx.json" AND
           EXISTS "${hbn_vfx_json_asset_dir}/minimal_unlit.vfxb")
            add_test(NAME hbn.vfx.hdrp_gpu_json_d3d11
                COMMAND hbn_hdrp_vfx_smoke
                    --screenshot=hbn_vfx_hdrp_gpu_json_d3d11.png
                    "--asset-root=${hbn_vfx_json_asset_dir}"
                    --asset=minimal_gpu.vfx.json)
            set_tests_properties(hbn.vfx.hdrp_gpu_json_d3d11 PROPERTIES
                LABELS "vfx;render;hdrp"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 30)
        endif()
    endif()
endif()

if(WIN32 AND TARGET hbn_render AND TARGET hbg_app)
    add_executable(hbn_video_surface_smoke video_surface_smoke.cpp)
    target_link_libraries(hbn_video_surface_smoke PRIVATE hbn_render hbg_app hbn_test_support)
    hbn_set_engine_warnings(hbn_video_surface_smoke)
    hbn_set_runtime_library(hbn_video_surface_smoke)
    set_target_properties(hbn_video_surface_smoke PROPERTIES FOLDER "tests")

    set(hbn_video_surface_golden "${PROJECT_SOURCE_DIR}/tests/golden/hbn_video_surface.png")
    if(HBN_HAS_HDRP)
        set(hbn_video_surface_golden "${PROJECT_SOURCE_DIR}/tests/golden/hbn_video_surface_hdrp.png")
    endif()
    set(hbn_video_surface_screenshot "${CMAKE_CURRENT_BINARY_DIR}/hbn_video_surface_smoke.png")
    set(hbn_video_fullscreen_screenshot "${CMAKE_CURRENT_BINARY_DIR}/hbn_video_fullscreen_smoke.png")
    set(hbn_video_fullscreen_golden "${PROJECT_SOURCE_DIR}/tests/golden/hbn_video_fullscreen.png")
    if(HBN_HAS_HDRP)
        set(hbn_video_fullscreen_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_video_fullscreen_hdrp.png")
    endif()
    add_test(NAME hbn.render.video_surface_smoke
        COMMAND hbn_video_surface_smoke --backend=d3d11
            "--screenshot=${hbn_video_surface_screenshot}"
            "--golden=${hbn_video_surface_golden}"
            "--fullscreen-screenshot=${hbn_video_fullscreen_screenshot}"
            "--fullscreen-golden=${hbn_video_fullscreen_golden}")
    set_tests_properties(hbn.render.video_surface_smoke PROPERTIES
        LABELS "video;render"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 60)

    add_test(NAME hbn.render.video_surface_vulkan
        COMMAND hbn_video_surface_smoke --backend=vulkan
            "--screenshot=${hbn_video_surface_screenshot}"
            "--golden=${hbn_video_surface_golden}"
            "--fullscreen-screenshot=${hbn_video_fullscreen_screenshot}"
            "--fullscreen-golden=${hbn_video_fullscreen_golden}")
    set_tests_properties(hbn.render.video_surface_vulkan PROPERTIES
        LABELS "video;render"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 60)
endif()

if(NOT TARGET hbg_app OR NOT TARGET ecs_core OR NOT TARGET ecs_gpu OR NOT TARGET hbn_render OR
   NOT TARGET hbn_scene)
    return()
endif()

add_executable(hbn_render_smoke render_smoke.cpp)
target_link_libraries(hbn_render_smoke PRIVATE hbn_test_support hbn_render hbn_scene hbg_app ecs_core ecs_gpu)
hbn_set_engine_warnings(hbn_render_smoke)
hbn_set_runtime_library(hbn_render_smoke)
set_target_properties(hbn_render_smoke PROPERTIES FOLDER "tests")

add_executable(hbn_render_pick_smoke render_pick_smoke.cpp)
target_link_libraries(hbn_render_pick_smoke PRIVATE hbn_render hbg_app)
hbn_set_engine_warnings(hbn_render_pick_smoke)
hbn_set_runtime_library(hbn_render_pick_smoke)
set_target_properties(hbn_render_pick_smoke PROPERTIES FOLDER "tests")

add_executable(hbn_render_modernization_smoke render_modernization_smoke.cpp)
target_link_libraries(hbn_render_modernization_smoke PRIVATE hbn_render hbg_app)
hbn_set_engine_warnings(hbn_render_modernization_smoke)
hbn_set_runtime_library(hbn_render_modernization_smoke)
set_target_properties(hbn_render_modernization_smoke PROPERTIES FOLDER "tests")

add_executable(hbn_render_pso_smoke render_pso_smoke.cpp)
target_link_libraries(hbn_render_pso_smoke PRIVATE hbn_render hbg_app)
hbn_set_engine_warnings(hbn_render_pso_smoke)
hbn_set_runtime_library(hbn_render_pso_smoke)
set_target_properties(hbn_render_pso_smoke PROPERTIES FOLDER "tests")

if(TARGET hbn_vfx)
    add_executable(hbn_vfx_smoke vfx_smoke.cpp)
    target_link_libraries(hbn_vfx_smoke PRIVATE
        hbn_vfx hbn_scene hbn_asset hbn_render hbg_app ecs_core ecs_gpu)
    if(TARGET bimg_decode)
        target_link_libraries(hbn_vfx_smoke PRIVATE bimg_decode)
    endif()
    hbn_set_engine_warnings(hbn_vfx_smoke)
    hbn_set_runtime_library(hbn_vfx_smoke)
    set_target_properties(hbn_vfx_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.vfx.ecs_d3d11
        COMMAND hbn_vfx_smoke --screenshot=hbn_vfx_ecs_d3d11.png)
    set_tests_properties(hbn.vfx.ecs_d3d11 PROPERTIES
        LABELS "vfx;render;ecs"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)
    add_test(NAME hbn.vfx.ecs_soft_d3d11
        COMMAND hbn_vfx_smoke --occluder --screenshot=hbn_vfx_ecs_soft_d3d11.png)
    set_tests_properties(hbn.vfx.ecs_soft_d3d11 PROPERTIES
        LABELS "vfx;render;ecs"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)
    if(TARGET hbg_vfx_adapter AND HBN_ECS_VFX_ROOT)
        set(hbn_ecs_vfx_gpu_asset_dir "${HBN_ECS_VFX_ROOT}/tests/assets")
        set(hbn_ecs_vfx_gpu_asset "${hbn_ecs_vfx_gpu_asset_dir}/minimal_unlit.vfxb")
        if(EXISTS "${hbn_ecs_vfx_gpu_asset}")
            add_test(NAME hbn.vfx.ecs_gpu_d3d11
                COMMAND hbn_vfx_smoke
                    --screenshot=hbn_vfx_ecs_gpu_d3d11.png
                    "--asset-root=${hbn_ecs_vfx_gpu_asset_dir}"
                    --asset=minimal_unlit.vfxb)
            set_tests_properties(hbn.vfx.ecs_gpu_d3d11 PROPERTIES
                LABELS "vfx;render;ecs"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 30)
        endif()
        set(hbn_vfx_json_asset_dir "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/vfx")
        if(EXISTS "${hbn_vfx_json_asset_dir}/minimal_gpu.vfx.json" AND
           EXISTS "${hbn_vfx_json_asset_dir}/minimal_unlit.vfxb")
            add_test(NAME hbn.vfx.ecs_gpu_json_d3d11
                COMMAND hbn_vfx_smoke
                    --screenshot=hbn_vfx_ecs_gpu_json_d3d11.png
                    "--asset-root=${hbn_vfx_json_asset_dir}"
                    --asset=minimal_gpu.vfx.json)
            set_tests_properties(hbn.vfx.ecs_gpu_json_d3d11 PROPERTIES
                LABELS "vfx;render;ecs"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 30)
        endif()
    endif()
endif()

if(TARGET hbn_ui AND HBN_ENABLE_UI AND TARGET RmlUi::RmlUi)
    add_executable(hbn_ui_smoke ui_smoke.cpp)
    target_link_libraries(hbn_ui_smoke PRIVATE hbn_test_support hbn_ui hbn_render hbg_app)
    target_compile_definitions(hbn_ui_smoke PRIVATE
        HBN_UI_SMOKE_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    hbn_set_engine_warnings(hbn_ui_smoke)
    hbn_set_runtime_library(hbn_ui_smoke)
    set_target_properties(hbn_ui_smoke PROPERTIES FOLDER "tests")

    if(WIN32)
        set(hbn_ui_golden_compare_args)
        if(TARGET bimg_decode)
            list(APPEND hbn_ui_golden_compare_args
                "--golden-tolerance=2"
                "--golden-max-diff-percent=0.1")
        endif()
        set(hbn_ui_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_ui_smoke_d3d11.png")
        add_test(NAME hbn.ui.render_d3d11
            COMMAND hbn_ui_smoke --screenshot=hbn_ui_smoke_d3d11.png
                "--golden=${hbn_ui_golden}"
                ${hbn_ui_golden_compare_args})
        set_tests_properties(hbn.ui.render_d3d11 PROPERTIES
            LABELS "render;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
        set(hbn_ui_effects_golden
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_ui_effects_d3d11.png")
        add_test(NAME hbn.ui.render_effects_d3d11
            COMMAND hbn_ui_smoke --effects --documents=1
                --screenshot=hbn_ui_effects_d3d11.png
                "--golden=${hbn_ui_effects_golden}"
                ${hbn_ui_golden_compare_args})
        set_tests_properties(hbn.ui.render_effects_d3d11 PROPERTIES
            LABELS "render;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
endif()

if(TARGET anim)
    target_compile_definitions(hbn_render_smoke PRIVATE HBN_HAS_ANIM=1)
    target_link_libraries(hbn_render_smoke PRIVATE anim)
endif()

if(TARGET anim_converter_core)
    target_compile_definitions(hbn_render_smoke PRIVATE HBN_HAS_ANIM_CONVERTER=1)
    target_link_libraries(hbn_render_smoke PRIVATE anim_converter_core)
endif()

if(EXISTS "${HBN_ECS_ROOT}/renderer/src/app/window.h")
    file(READ "${HBN_ECS_ROOT}/renderer/src/app/window.h" hbn_ecs_window_header)
    if(hbn_ecs_window_header MATCHES "glfwWindow")
        target_compile_definitions(hbn_render_smoke PRIVATE HBN_ECS_HAS_WINDOW_GLFW_HANDLE=1)
    endif()
endif()

if(WIN32)
    add_test(NAME hbn.render.scene_pick_d3d11 COMMAND hbn_render_pick_smoke)
    set_tests_properties(hbn.render.scene_pick_d3d11 PROPERTIES
        LABELS "render;pick"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.modernization_smoke_d3d11
        COMMAND hbn_render_modernization_smoke --backend=d3d11)
    set_tests_properties(hbn.render.modernization_smoke_d3d11 PROPERTIES
        LABELS "render;modernization"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.modernization_smoke_vulkan
        COMMAND hbn_render_modernization_smoke --backend=vulkan)
    set_tests_properties(hbn.render.modernization_smoke_vulkan PROPERTIES
        LABELS "render;modernization"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.pso_d3d11 COMMAND hbn_render_pso_smoke --backend=d3d11)
    set_tests_properties(hbn.render.pso_d3d11 PROPERTIES
        LABELS "render;pso"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.pso_vulkan COMMAND hbn_render_pso_smoke --backend=vulkan)
    set_tests_properties(hbn.render.pso_vulkan PROPERTIES
        LABELS "render;pso"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 60)

    set(hbn_render_golden "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_smoke.png")
    set(hbn_reference_golden_d3d11
        "${PROJECT_SOURCE_DIR}/tests/golden/ecs_graphics_reference_d3d11.png")
    set(hbn_reference_golden_vulkan
        "${PROJECT_SOURCE_DIR}/tests/golden/ecs_graphics_reference_vulkan.png")

    add_test(NAME hbn.render.smoke_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=1
            --screenshot=hbn_render_smoke_d3d11.png
            "--golden=${hbn_render_golden}")
    set_tests_properties(hbn.render.smoke_d3d11 PROPERTIES
        LABELS "render;smoke"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.dynamic_mesh_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=dynamic_mesh)
    set_tests_properties(hbn.render.dynamic_mesh_d3d11 PROPERTIES
        LABELS "render;dynamic_mesh"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.dynamic_mesh_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=dynamic_mesh)
    set_tests_properties(hbn.render.dynamic_mesh_vulkan PROPERTIES
        LABELS "render;dynamic_mesh"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    foreach(hbn_secondary_scene IN ITEMS flag cape)
        foreach(hbn_secondary_backend IN ITEMS d3d11 vulkan)
            add_test(NAME hbn.secondary.${hbn_secondary_scene}_ecs_${hbn_secondary_backend}
                COMMAND hbn_render_smoke --backend=${hbn_secondary_backend} --frames=2
                    --scene=${hbn_secondary_scene}
                    --screenshot=hbn_secondary_${hbn_secondary_scene}_ecs_${hbn_secondary_backend}.png
                    "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_secondary_${hbn_secondary_scene}_ecs_${hbn_secondary_backend}.png")
            set_tests_properties(
                hbn.secondary.${hbn_secondary_scene}_ecs_${hbn_secondary_backend} PROPERTIES
                LABELS "render;secondary;golden;dynamic_mesh"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 30)
        endforeach()
    endforeach()

    set(hbn_sprite_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_sprite_nine_slice.png")

    add_test(NAME hbn.render.sprite_nine_slice_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=sprite
            --screenshot=hbn_render_sprite_nine_slice_d3d11.png
            "--golden=${hbn_sprite_golden}")
    set_tests_properties(hbn.render.sprite_nine_slice_d3d11 PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.sprite_nine_slice_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=sprite
            --screenshot=hbn_render_sprite_nine_slice_vulkan.png
            "--golden=${hbn_sprite_golden}")
    set_tests_properties(hbn.render.sprite_nine_slice_vulkan PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_sprite_alpha_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_sprite_alpha.png")
    add_test(NAME hbn.render.sprite_alpha_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=sprite_alpha
            --screenshot=hbn_render_sprite_alpha_d3d11.png
            "--golden=${hbn_sprite_alpha_golden}")
    set_tests_properties(hbn.render.sprite_alpha_d3d11 PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.sprite_alpha_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=sprite_alpha
            --screenshot=hbn_render_sprite_alpha_vulkan.png
            "--golden=${hbn_sprite_alpha_golden}")
    set_tests_properties(hbn.render.sprite_alpha_vulkan PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_sprite_skin_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_sprite_skin.png")
    add_test(NAME hbn.render.sprite_skin_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=sprite_skin
            --screenshot=hbn_render_sprite_skin_d3d11.png
            "--golden=${hbn_sprite_skin_golden}")
    set_tests_properties(hbn.render.sprite_skin_d3d11 PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.sprite_skin_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=sprite_skin
            --screenshot=hbn_render_sprite_skin_vulkan.png
            "--golden=${hbn_sprite_skin_golden}")
    set_tests_properties(hbn.render.sprite_skin_vulkan PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_sprite_mask_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_sprite_mask.png")
    add_test(NAME hbn.render.sprite_mask_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=sprite_mask
            --screenshot=hbn_render_sprite_mask_d3d11.png
            "--golden=${hbn_sprite_mask_golden}")
    set_tests_properties(hbn.render.sprite_mask_d3d11 PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.sprite_mask_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=sprite_mask
            --screenshot=hbn_render_sprite_mask_vulkan.png
            "--golden=${hbn_sprite_mask_golden}")
    set_tests_properties(hbn.render.sprite_mask_vulkan PROPERTIES
        LABELS "render;sprite"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_planar_shadow_golden_d3d11
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_planar_shadow_d3d11.png")
    set(hbn_planar_shadow_golden_vulkan
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_planar_shadow_vulkan.png")
    add_test(NAME hbn.render.planar_shadow_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=planar_shadow
            --screenshot=hbn_render_planar_shadow_d3d11.png
            "--golden=${hbn_planar_shadow_golden_d3d11}"
            "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
    set_tests_properties(hbn.render.planar_shadow_d3d11 PROPERTIES
        LABELS "render;planar;shadow"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.planar_shadow_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=planar_shadow
            --screenshot=hbn_render_planar_shadow_vulkan.png
            "--golden=${hbn_planar_shadow_golden_vulkan}"
            "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
    set_tests_properties(hbn.render.planar_shadow_vulkan PROPERTIES
        LABELS "render;planar;shadow"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_planar_volume_golden_d3d11
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_planar_volume_d3d11.png")
    set(hbn_planar_volume_golden_vulkan
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_planar_volume_vulkan.png")
    add_test(NAME hbn.render.planar_volume_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=2 --scene=planar_volume
            --screenshot=hbn_render_planar_volume_d3d11.png
            "--golden=${hbn_planar_volume_golden_d3d11}"
            "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
    set_tests_properties(hbn.render.planar_volume_d3d11 PROPERTIES
        LABELS "render;planar;volume"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.planar_volume_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=2 --scene=planar_volume
            --screenshot=hbn_render_planar_volume_vulkan.png
            "--golden=${hbn_planar_volume_golden_vulkan}"
            "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
    set_tests_properties(hbn.render.planar_volume_vulkan PROPERTIES
        LABELS "render;planar;volume"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    foreach(hbn_planar_scene planar_light planar_styles planar_layers planar_cookie planar_normal)
        set(hbn_planar_golden_d3d11
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_${hbn_planar_scene}_d3d11.png")
        set(hbn_planar_golden_vulkan
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_${hbn_planar_scene}_vulkan.png")
        foreach(hbn_backend d3d11 vulkan)
            add_test(NAME hbn.render.${hbn_planar_scene}_${hbn_backend}
                COMMAND hbn_render_smoke --backend=${hbn_backend} --frames=2
                    --scene=${hbn_planar_scene}
                    --screenshot=hbn_render_${hbn_planar_scene}_${hbn_backend}.png
                    "--golden=${hbn_planar_golden_${hbn_backend}}"
                    "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
            set_tests_properties(hbn.render.${hbn_planar_scene}_${hbn_backend} PROPERTIES
                LABELS "render;planar"
                RESOURCE_LOCK hbn_gpu
                SKIP_RETURN_CODE 77
                TIMEOUT 30)
        endforeach()
    endforeach()

    foreach(hbn_backend d3d11 vulkan)
        add_test(NAME hbn.render.planar_coexist_${hbn_backend}
            COMMAND hbn_render_smoke --backend=${hbn_backend} --frames=2
                --scene=planar_coexist
                --screenshot=hbn_render_planar_coexist_${hbn_backend}.png
                "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_planar_coexist_${hbn_backend}.png"
                "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
        set_tests_properties(hbn.render.planar_coexist_${hbn_backend} PROPERTIES
            LABELS "render;planar;coexist"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endforeach()

    foreach(hbn_backend d3d11 vulkan)
        add_test(NAME hbn.render.debug_draw_${hbn_backend}
            COMMAND hbn_render_smoke --backend=${hbn_backend} --frames=2
                --scene=debug_draw
                --screenshot=hbn_render_debug_draw_${hbn_backend}.png
                "--golden=${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_debug_draw_${hbn_backend}.png"
                "--golden-tolerance=4" "--golden-max-diff-percent=0.5")
        set_tests_properties(hbn.render.debug_draw_${hbn_backend} PROPERTIES
            LABELS "render;debug;draw"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endforeach()

    add_test(NAME hbn.render.smoke_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=1
            --screenshot=hbn_render_smoke_vulkan.png
            "--golden=${hbn_render_golden}")
    set_tests_properties(hbn.render.smoke_vulkan PROPERTIES
        LABELS "render;smoke"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.reference_d3d11
        COMMAND hbn_render_smoke --scene=reference --backend=d3d11 --frames=5
            --screenshot=hbn_ecs_reference_d3d11.png
            "--golden=${hbn_reference_golden_d3d11}")
    set_tests_properties(hbn.render.reference_d3d11 PROPERTIES
        LABELS "render;reference"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.reference_vulkan
        COMMAND hbn_render_smoke --scene=reference --backend=vulkan --frames=5
            --screenshot=hbn_ecs_reference_vulkan.png
            "--golden=${hbn_reference_golden_vulkan}")
    set_tests_properties(hbn.render.reference_vulkan PROPERTIES
        LABELS "render;reference"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_skin_golden_d3d11
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_skin_d3d11.png")
    set(hbn_skin_golden_vulkan
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_skin_vulkan.png")

    add_test(NAME hbn.render.skin_d3d11
        COMMAND hbn_render_smoke --scene=skin --backend=d3d11 --frames=5
            --screenshot=hbn_render_skin_d3d11.png
            "--golden=${hbn_skin_golden_d3d11}")
    set_tests_properties(hbn.render.skin_d3d11 PROPERTIES
        LABELS "render;skin"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.skin_vulkan
        COMMAND hbn_render_smoke --scene=skin --backend=vulkan --frames=5
            --screenshot=hbn_render_skin_vulkan.png
            "--golden=${hbn_skin_golden_vulkan}")
    set_tests_properties(hbn.render.skin_vulkan PROPERTIES
        LABELS "render;skin"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_morph_golden_d3d11
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_morph_d3d11.png")
    set(hbn_morph_golden_vulkan
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_morph_vulkan.png")

    add_test(NAME hbn.render.morph_d3d11
        COMMAND hbn_render_smoke --scene=morph --backend=d3d11 --frames=5
            --screenshot=hbn_render_morph_d3d11.png
            "--golden=${hbn_morph_golden_d3d11}")
    set_tests_properties(hbn.render.morph_d3d11 PROPERTIES
        LABELS "render;morph"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.morph_vulkan
        COMMAND hbn_render_smoke --scene=morph --backend=vulkan --frames=5
            --screenshot=hbn_render_morph_vulkan.png
            "--golden=${hbn_morph_golden_vulkan}")
    set_tests_properties(hbn.render.morph_vulkan PROPERTIES
        LABELS "render;morph"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_culling_golden
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_culling.png")

    add_test(NAME hbn.render.culling_d3d11
        COMMAND hbn_render_smoke --scene=culling --backend=d3d11 --frames=5
            --screenshot=hbn_render_culling_d3d11.png
            "--golden=${hbn_culling_golden}")
    set_tests_properties(hbn.render.culling_d3d11 PROPERTIES
        LABELS "render;culling"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.culling_vulkan
        COMMAND hbn_render_smoke --scene=culling --backend=vulkan --frames=5
            --screenshot=hbn_render_culling_vulkan.png
            "--golden=${hbn_culling_golden}")
    set_tests_properties(hbn.render.culling_vulkan PROPERTIES
        LABELS "render;culling"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.layers_d3d11
        COMMAND hbn_render_smoke --scene=layers --backend=d3d11 --frames=5
            --screenshot=hbn_render_layers_d3d11.png
            "--golden=${hbn_culling_golden}")
    set_tests_properties(hbn.render.layers_d3d11 PROPERTIES
        LABELS "render;layers"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.layers_vulkan
        COMMAND hbn_render_smoke --scene=layers --backend=vulkan --frames=5
            --screenshot=hbn_render_layers_vulkan.png
            "--golden=${hbn_culling_golden}")
    set_tests_properties(hbn.render.layers_vulkan PROPERTIES
        LABELS "render;layers"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_cookie_golden_d3d11
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_cookie_d3d11.png")
    set(hbn_cookie_golden_vulkan
        "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_cookie_vulkan.png")

    add_test(NAME hbn.render.cookie_d3d11
        COMMAND hbn_render_smoke --scene=cookie --backend=d3d11 --frames=5
            --screenshot=hbn_render_cookie_d3d11.png
            "--golden=${hbn_cookie_golden_d3d11}")
    set_tests_properties(hbn.render.cookie_d3d11 PROPERTIES
        LABELS "render;cookie"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.render.cookie_vulkan
        COMMAND hbn_render_smoke --scene=cookie --backend=vulkan --frames=5
            --screenshot=hbn_render_cookie_vulkan.png
            "--golden=${hbn_cookie_golden_vulkan}")
    set_tests_properties(hbn.render.cookie_vulkan PROPERTIES
        LABELS "render;cookie"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    if(TARGET anim)
        set(hbn_animated_golden_d3d11
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_animated_d3d11.png")
        add_test(NAME hbn.render.animated_d3d11
            COMMAND hbn_render_smoke --scene=animated --backend=d3d11 --frames=5
                --screenshot=hbn_render_animated_d3d11.png
                "--golden=${hbn_animated_golden_d3d11}")
        set_tests_properties(hbn.render.animated_d3d11 PROPERTIES
            LABELS "render;animation"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)

        set(hbn_animated_morph_golden_d3d11
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_animated_morph_d3d11.png")
        add_test(NAME hbn.render.animated_morph_d3d11
            COMMAND hbn_render_smoke --scene=animated_morph --backend=d3d11 --frames=5
                --screenshot=hbn_render_animated_morph_d3d11.png
                "--golden=${hbn_animated_morph_golden_d3d11}")
        set_tests_properties(hbn.render.animated_morph_d3d11 PROPERTIES
            LABELS "render;animation"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)

        set(hbn_animated_sparse_golden_d3d11
            "${PROJECT_SOURCE_DIR}/tests/golden/hbn_render_animated_sparse_d3d11.png")
        add_test(NAME hbn.render.animated_sparse_d3d11
            COMMAND hbn_render_smoke --scene=animated_sparse --backend=d3d11 --frames=5
                --screenshot=hbn_render_animated_sparse_d3d11.png
                "--golden=${hbn_animated_sparse_golden_d3d11}")
        set_tests_properties(hbn.render.animated_sparse_d3d11 PROPERTIES
            LABELS "render;animation;skin"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
endif()

if(TARGET hobi_new_game AND TARGET hbn_hello_plugin)
    add_test(NAME hbn.plugin.game_runtime
        COMMAND hobi_new_game --headless --frames=3 --no-audio
            "--plugin=$<TARGET_FILE:hbn_hello_plugin>")
    set_tests_properties(hbn.plugin.game_runtime PROPERTIES
        LABELS integration
        TIMEOUT 30)
endif()

if(TARGET hbn_plugin AND TARGET hbn_hello_plugin)
    add_executable(hbn_plugin_smoke plugin_smoke.cpp)
    target_link_libraries(hbn_plugin_smoke PRIVATE hbn_plugin)
    target_compile_definitions(hbn_plugin_smoke PRIVATE
        HBN_HELLO_PLUGIN="$<TARGET_FILE:hbn_hello_plugin>")
    add_dependencies(hbn_plugin_smoke hbn_hello_plugin)
    hbn_set_engine_warnings(hbn_plugin_smoke)
    hbn_set_runtime_library(hbn_plugin_smoke)
    set_target_properties(hbn_plugin_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.plugin.smoke COMMAND hbn_plugin_smoke)
    set_tests_properties(hbn.plugin.smoke PROPERTIES
        LABELS integration
        TIMEOUT 30)
endif()

if(TARGET hbn_nav_bake)
    add_test(NAME hbn.nav.bake_grid
        COMMAND "${CMAKE_COMMAND}"
            "-DNAV_BAKE=$<TARGET_FILE:hbn_nav_bake>"
            "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/nav_bake_tiles"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/nav_bake_tiles.cmake")
    set_tests_properties(hbn.nav.bake_grid PROPERTIES
        LABELS "integration;nav"
        TIMEOUT 60)
endif()
if(TARGET hbn_packager)
    add_test(NAME hbn.packager.scene_report
        COMMAND "${CMAKE_COMMAND}"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/packager_scene"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/packager_scene.cmake")
    set_tests_properties(hbn.packager.scene_report PROPERTIES
        LABELS "integration;packager"
        TIMEOUT 60)
    add_test(NAME hbn.packager.language_packs
        COMMAND "${CMAKE_COMMAND}"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/packager_language_packs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/packager_language_packs.cmake")
    set_tests_properties(hbn.packager.language_packs PROPERTIES
        LABELS "integration;packager"
        TIMEOUT 60)
    add_test(NAME hbn.packager.secondary_assets
        COMMAND "${CMAKE_COMMAND}"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/packager_secondary_assets"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/packager_secondary_assets.cmake")
    set_tests_properties(hbn.packager.secondary_assets PROPERTIES
        LABELS "integration;packager;secondary"
        TIMEOUT 60)
endif()
if(TARGET hbn_packager AND TARGET hbn_nav_bake)
    add_test(NAME hbn.packager.ai_assets
        COMMAND "${CMAKE_COMMAND}"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DNAV_BAKE=$<TARGET_FILE:hbn_nav_bake>"
            "-DGAME=$<TARGET_FILE:hbn_nav_bake>"
            "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/packager_ai_assets"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/packager_ai_assets.cmake")
    set_tests_properties(hbn.packager.ai_assets PROPERTIES
        LABELS "integration;packager"
        TIMEOUT 60)
endif()

add_executable(hbn_cli_package_game cli_package_game.cpp)
hbn_set_engine_warnings(hbn_cli_package_game)
hbn_set_runtime_library(hbn_cli_package_game)
set_target_properties(hbn_cli_package_game PROPERTIES FOLDER "tests")

if(TARGET hobi_cli AND EXISTS "${PROJECT_SOURCE_DIR}/examples/csharp-slice/hobi.project.json")
    add_test(NAME hbn.demo.csharp_slice
        COMMAND ${CMAKE_COMMAND}
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DPROJECT=${PROJECT_SOURCE_DIR}/examples/csharp-slice"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_demo_csharp_slice"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/csharp_slice.cmake")
    set_tests_properties(hbn.demo.csharp_slice PROPERTIES
        LABELS "demo;cli" TIMEOUT 180)
endif()

if(TARGET hobi_cli AND TARGET hbn_packager AND TARGET hbn_cli_package_game)
    add_test(NAME hbn.cli.package_locale
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DGAME=$<TARGET_FILE:hbn_cli_package_game>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_package_locale"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_package_locale.cmake")
    set_tests_properties(hbn.cli.package_locale PROPERTIES
        LABELS "integration;cli;packager;l10n"
        TIMEOUT 60)
endif()

if(TARGET hobi_cli AND TARGET hbn_packager AND hbn_cli_asset_import_available)
    add_test(NAME hbn.cli.package
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DGAME=$<TARGET_FILE:hbn_cli_package_game>"
            "-DTEMPLATE_DIR=${PROJECT_SOURCE_DIR}/templates/game"
            "-DINPUT_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/input/player.insys.json"
            "-DINPUT_AVAILABLE=${hbn_cli_input_available}"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_package"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_package.cmake")
    set_tests_properties(hbn.cli.package PROPERTIES
        LABELS "integration;cli;packager"
        TIMEOUT 180)
endif()

if(TARGET hobi_cli AND TARGET hbn_packager AND hbn_cli_asset_import_available AND
   TARGET hbn_cli_package_game)
    add_test(NAME hbn.cli.release
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DPACKAGER=$<TARGET_FILE:hbn_packager>"
            "-DGAME=$<TARGET_FILE:hbn_cli_package_game>"
            "-DTEMPLATE_DIR=${PROJECT_SOURCE_DIR}/templates/game"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_release"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_release.cmake")
    set_tests_properties(hbn.cli.release PROPERTIES
        LABELS "integration;cli;packager"
        TIMEOUT 300)
endif()

if(TARGET hobi_cli)
    add_test(NAME hbn.cli.smoke
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_smoke"
            "-DSCRIPTING_AVAILABLE=${HBN_SCRIPTING_DOTNET_AVAILABLE}"
            "-DASSET_IMPORT_AVAILABLE=${hbn_cli_asset_import_available}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_smoke.cmake")
    set_tests_properties(hbn.cli.smoke PROPERTIES
        LABELS "integration;cli"
        TIMEOUT 300)

    add_test(NAME hbn.cli.audit_doctor
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:hobi_cli>"
            "-DPROJECT_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/editor/project"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_audit_doctor"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_audit_doctor.cmake")
    set_tests_properties(hbn.cli.audit_doctor PROPERTIES
        LABELS "integration;cli"
        TIMEOUT 60)

    if(TARGET bimg_decode)
        add_executable(hbn_cli_screenshot_check cli_screenshot_check.cpp)
        target_link_libraries(hbn_cli_screenshot_check PRIVATE bimg_decode bimg)
        hbn_set_engine_warnings(hbn_cli_screenshot_check)
        hbn_set_runtime_library(hbn_cli_screenshot_check)
        set_target_properties(hbn_cli_screenshot_check PROPERTIES FOLDER tests)
    endif()

    if(TARGET hbn_asset_import)
        add_test(NAME hbn.cli.asset_import
            COMMAND "${CMAKE_COMMAND}"
                "-DCLI=$<TARGET_FILE:hobi_cli>"
                "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_asset_import_cli"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/asset_import.cmake")
        set_tests_properties(hbn.cli.asset_import PROPERTIES
            LABELS "integration;cli;asset"
            TIMEOUT 120)

        add_test(NAME hbn.cli.asset_pack
            COMMAND "${CMAKE_COMMAND}"
                "-DCLI=$<TARGET_FILE:hobi_cli>"
                "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/hbn_asset_pack_cli"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/asset_pack.cmake")
        set_tests_properties(hbn.cli.asset_pack PROPERTIES
            LABELS "integration;cli;asset"
            TIMEOUT 180)
    endif()

    if(HBN_SCRIPTING_DOTNET_AVAILABLE AND HBN_SCRIPTING_NETHOST_DLL AND TARGET bimg_decode)
        set(hbn_cli_demo_dir "${CMAKE_CURRENT_BINARY_DIR}/hbn_cli_demo")
        set(hbn_cli_demo_project "${hbn_cli_demo_dir}/Demo")

        add_test(NAME hbn.cli.demo.setup
            COMMAND "${CMAKE_COMMAND}"
                "-DCLI=$<TARGET_FILE:hobi_cli>"
                "-DWORK_DIR=${hbn_cli_demo_dir}"
                "-DASSET_IMPORT_AVAILABLE=${hbn_cli_asset_import_available}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_demo_setup.cmake")
        set_tests_properties(hbn.cli.demo.setup PROPERTIES
            LABELS "integration;cli"
            FIXTURES_SETUP hbn_cli_demo
            TIMEOUT 300)

        add_test(NAME hbn.cli.demo
            COMMAND hobi_cli run
                --project "${hbn_cli_demo_project}"
                --frames=3
                "--screenshot=${hbn_cli_demo_dir}/demo.png"
                --json)
        set_tests_properties(hbn.cli.demo PROPERTIES
            LABELS "integration;cli;render"
            DEPENDS hbn.cli.demo.setup
            FIXTURES_REQUIRED hbn_cli_demo
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 300)

        add_test(NAME hbn.cli.demo.check
            COMMAND hbn_cli_screenshot_check
                "--screenshot=${hbn_cli_demo_dir}/demo.png"
                "--run-json=${hbn_cli_demo_project}/build/hobi_cli/run.json")
        set_tests_properties(hbn.cli.demo.check PROPERTIES
            LABELS "integration;cli;render"
            DEPENDS hbn.cli.demo
            FIXTURES_REQUIRED hbn_cli_demo
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)

        if(TARGET hobi_new_game AND TARGET hbn_session)
            add_test(NAME hbn.integration.game_scene_runtime
                COMMAND "${CMAKE_COMMAND}"
                    "-DGAME=$<TARGET_FILE:hobi_new_game>"
                    "-DPROJECT=${hbn_cli_demo_project}"
                    "-DPACKAGE_ROOT=${hbn_cli_demo_project}/build/windows/Demo/0.1.0"
                    "-DSCRIPT_DIR=${HBN_SCRIPTING_MANAGED_OUTPUT}"
                    "-DWORK_DIR=${hbn_cli_demo_dir}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/game_scene_runtime.cmake")
            set_tests_properties(hbn.integration.game_scene_runtime PROPERTIES
                LABELS "integration;cli"
                FIXTURES_REQUIRED hbn_cli_demo
                TIMEOUT 60)
        endif()
    endif()
endif()
