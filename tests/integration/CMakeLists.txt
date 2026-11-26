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
    add_test(NAME hbn.asset.sample_pack_create
        COMMAND hbn_sample_pack "${hbn_sample_fixture_root}")
    set_tests_properties(hbn.asset.sample_pack_create PROPERTIES
        LABELS "asset;fixture"
        FIXTURES_SETUP hbn_sample_assets
        TIMEOUT 30)

    add_test(NAME hbn.integration.game_assets
        COMMAND hobi_new_game --headless --frames=3
            "--assets-root=${hbn_sample_fixture_root}/package/windows/hbn_sample/1.0.0"
            --package=hbn_sample --expect-scene)
    set_tests_properties(hbn.integration.game_assets PROPERTIES
        LABELS integration
        FIXTURES_REQUIRED hbn_sample_assets
        TIMEOUT 30)
endif()

if(NOT TARGET hbg_app OR NOT TARGET ecs_core OR NOT TARGET ecs_gpu OR NOT TARGET hbn_render OR
   NOT TARGET hbn_scene)
    return()
endif()

add_executable(hbn_render_smoke render_smoke.cpp)
target_link_libraries(hbn_render_smoke PRIVATE hbn_render hbn_scene hbg_app ecs_core ecs_gpu)
hbn_set_engine_warnings(hbn_render_smoke)
hbn_set_runtime_library(hbn_render_smoke)
set_target_properties(hbn_render_smoke PROPERTIES FOLDER "tests")

if(TARGET anim)
    target_compile_definitions(hbn_render_smoke PRIVATE HBN_HAS_ANIM=1)
    target_link_libraries(hbn_render_smoke PRIVATE anim)
endif()

if(EXISTS "${HBN_ECS_ROOT}/renderer/src/app/window.h")
    file(READ "${HBN_ECS_ROOT}/renderer/src/app/window.h" hbn_ecs_window_header)
    if(hbn_ecs_window_header MATCHES "glfwWindow")
        target_compile_definitions(hbn_render_smoke PRIVATE HBN_ECS_HAS_WINDOW_GLFW_HANDLE=1)
    endif()
endif()

if(WIN32)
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
