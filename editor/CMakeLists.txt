add_executable(hobi_editor main.cpp asset_import_window.cpp sprite_editor_window.cpp
    vfx_editor_window.cpp csharp_ui_host.cpp localization_panel_ui.cpp profiler_window.cpp
    timeline_editor_window.cpp animator_editor_window.cpp clip_editor_window.cpp
    avatar_mask_editor_window.cpp material_editor_window.cpp editor_variant_window.cpp
    "${PROJECT_SOURCE_DIR}/src/editor/editor_input_panel.cpp")
target_link_libraries(hobi_editor PRIVATE hbn_full hbn_editor hbg_app)
if(MSVC)
    target_compile_options(hobi_editor PRIVATE /bigobj)
endif()
if(HBN_ENABLE_AI AND TARGET hbn_ai)
    target_link_libraries(hobi_editor PRIVATE hbn_ai)
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_AI=1)
endif()
if(HBN_ENABLE_NAV AND TARGET hbn_nav)
    target_link_libraries(hobi_editor PRIVATE hbn_nav)
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_NAV=1)
endif()
if(HBN_ENABLE_STREAMING AND TARGET hbn_streaming)
    target_link_libraries(hobi_editor PRIVATE hbn_streaming)
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_STREAMING=1)
endif()
if(HBN_ENABLE_VEGETATION AND TARGET hbn_vegetation AND TARGET hbn_streaming)
    target_link_libraries(hobi_editor PRIVATE hbn_vegetation)
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_VEGETATION=1)
endif()
if(TARGET hbn_terrain)
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_TERRAIN=1)
endif()
if(HBN_ENABLE_WATER AND TARGET hbn_water)
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_WATER=1)
endif()
if(HBN_EDITOR_UI_MANAGED_AVAILABLE)
    target_include_directories(hobi_editor SYSTEM PRIVATE "${HBN_NETHOST_INCLUDE_DIR}")
    target_link_libraries(hobi_editor PRIVATE "${HBN_NETHOST_LIBRARY}")
    target_compile_definitions(hobi_editor PRIVATE HBN_EDITOR_HAS_CSHARP_UI=1)
    set(HBN_EDITOR_CSHARP_UI_STAMP "${CMAKE_CURRENT_BINARY_DIR}/csharp_ui_assets.stamp")
    add_custom_command(
        OUTPUT "${HBN_EDITOR_CSHARP_UI_STAMP}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:hobi_editor>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.dll"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.runtimeconfig.json"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.deps.json"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.dll"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.runtimeconfig.json"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.deps.json"
            "$<TARGET_FILE_DIR:hobi_editor>"
        COMMAND "${CMAKE_COMMAND}" -E touch "${HBN_EDITOR_CSHARP_UI_STAMP}"
        DEPENDS hbn_editor_ui_managed
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.dll"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.runtimeconfig.json"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.dll"
            "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.runtimeconfig.json"
        COMMENT "Copying Hobi.Editor.UI runtime files"
        VERBATIM)
    add_custom_target(hobi_editor_csharp_ui_assets DEPENDS "${HBN_EDITOR_CSHARP_UI_STAMP}")
    add_dependencies(hobi_editor hbn_editor_ui_managed hobi_editor_csharp_ui_assets)
endif()
hbn_copy_box2d_runtime(hobi_editor)
hbn_set_engine_warnings(hobi_editor)
hbn_set_runtime_library(hobi_editor)
set_target_properties(hobi_editor PROPERTIES FOLDER "editor")

set(hobi_editor_game "")
if(TARGET hobi_new_game)
    set(hobi_editor_game "$<TARGET_FILE:hobi_new_game>")
endif()
set(hobi_editor_packager "")
if(TARGET hbn_packager)
    set(hobi_editor_packager "$<TARGET_FILE:hbn_packager>")
endif()
set(hobi_editor_scripting_bootstrap "")
set(hobi_editor_scripting_runtime_config "")
if(HBN_SCRIPTING_DOTNET_AVAILABLE)
    set(hobi_editor_scripting_bootstrap
        "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll")
    set(hobi_editor_scripting_runtime_config
        "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json")
endif()
if(TARGET ecs_core)
    set(hobi_editor_renderer "ecs")
elseif(TARGET hbg_app)
    set(hobi_editor_renderer "hdrp")
else()
    set(hobi_editor_renderer "stub")
endif()

add_custom_command(TARGET hobi_editor POST_BUILD
    COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT=$<TARGET_FILE_DIR:hobi_editor>/hobi_toolchain.json"
        "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
        "-DGAME=${hobi_editor_game}"
        "-DPACKAGER=${hobi_editor_packager}"
        "-DEDITOR=$<TARGET_FILE:hobi_editor>"
        "-DSCRIPTING_BOOTSTRAP=${hobi_editor_scripting_bootstrap}"
        "-DSCRIPTING_RUNTIME_CONFIG=${hobi_editor_scripting_runtime_config}"
        "-DRENDERER=${hobi_editor_renderer}"
        "-DENGINE_VERSION=${PROJECT_VERSION}"
        -P "${PROJECT_SOURCE_DIR}/tools/hobi_cli/write_toolchain.cmake"
    COMMENT "Writing hobi_toolchain.json for the editor"
    VERBATIM)

if(HBN_ENABLE_VIDEO AND HBN_FFMPEG_DLL_DIR)
    file(GLOB HBN_VIDEO_RUNTIME_DLLS
        "${HBN_FFMPEG_DLL_DIR}/avcodec*.dll"
        "${HBN_FFMPEG_DLL_DIR}/avformat*.dll"
        "${HBN_FFMPEG_DLL_DIR}/avutil*.dll"
        "${HBN_FFMPEG_DLL_DIR}/swresample*.dll"
        "${HBN_FFMPEG_DLL_DIR}/swscale*.dll")
    foreach(HBN_VIDEO_RUNTIME_DLL IN LISTS HBN_VIDEO_RUNTIME_DLLS)
        add_custom_command(TARGET hobi_editor POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${HBN_VIDEO_RUNTIME_DLL}" "$<TARGET_FILE_DIR:hobi_editor>"
            VERBATIM)
    endforeach()
endif()

if(HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(TARGET hobi_editor POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hobi_editor>"
        VERBATIM)
endif()

if(HBN_BUILD_TESTS)
    add_test(NAME hbn.editor.shell_smoke COMMAND hobi_editor
        --frames=1 --width=640 --height=360)
    set_tests_properties(hbn.editor.shell_smoke PROPERTIES
        LABELS "editor;ui"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    add_test(NAME hbn.editor.project
        COMMAND "${CMAKE_COMMAND}"
            "-DEDITOR=$<TARGET_FILE:hobi_editor>"
            "-DPROJECT_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/editor/project"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/editor_project"
            -P "${PROJECT_SOURCE_DIR}/tests/integration/editor_project.cmake")
    set_tests_properties(hbn.editor.project PROPERTIES
        LABELS "editor;ui"
        RESOURCE_LOCK hbn_gpu
        TIMEOUT 60)

    if(TARGET hbn_nav_bake)
        add_test(NAME hbn.editor.pie_nav_cycles
            COMMAND "${CMAKE_COMMAND}"
                "-DEDITOR=$<TARGET_FILE:hobi_editor>"
                "-DNAV_BAKE=$<TARGET_FILE:hbn_nav_bake>"
                "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/pie_nav_cycles"
                -P "${PROJECT_SOURCE_DIR}/tests/integration/editor_pie_nav.cmake")
        set_tests_properties(hbn.editor.pie_nav_cycles PROPERTIES
            LABELS "editor;ui;nav"
            RESOURCE_LOCK hbn_gpu
            TIMEOUT 90)
    endif()

    add_test(NAME hbn.editor.sprite_editor_smoke COMMAND hobi_editor
        --frames=4 --width=960 --height=640 --sprite-editor-demo
        "--sprite-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/sprite_editor_smoke.png")
    set_tests_properties(hbn.editor.sprite_editor_smoke PROPERTIES
        LABELS "editor;ui"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)

    set(hbn_timeline_editor_fixture
        "${PROJECT_SOURCE_DIR}/tests/fixtures/timeline/minimal.timeline.json")
    if(EXISTS "${hbn_timeline_editor_fixture}")
        add_test(NAME hbn.editor.timeline_editor_smoke COMMAND hobi_editor
            --frames=6 --width=960 --height=640 --no-plugins
            "--timeline-editor-asset=${hbn_timeline_editor_fixture}"
            "--timeline-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/timeline_editor_smoke.png")
        set_tests_properties(hbn.editor.timeline_editor_smoke PROPERTIES
            LABELS "editor;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
    set(hbn_timeline_preview_fixture
        "${PROJECT_SOURCE_DIR}/tests/fixtures/timeline/preview.timeline.json")
    if(EXISTS "${hbn_timeline_preview_fixture}")
        add_test(NAME hbn.editor.timeline_preview_smoke COMMAND hobi_editor
            --frames=6 --width=960 --height=640 --no-plugins
            "--timeline-editor-asset=${hbn_timeline_preview_fixture}"
            --timeline-editor-preview
            "--timeline-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/timeline_preview_smoke.png")
        set_tests_properties(hbn.editor.timeline_preview_smoke PROPERTIES
            LABELS "editor;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
    set(hbn_animator_editor_fixture
        "${PROJECT_SOURCE_DIR}/tests/fixtures/animation/minimal.animator.json")
    if(EXISTS "${hbn_animator_editor_fixture}")
        add_test(NAME hbn.editor.animator_editor_smoke COMMAND hobi_editor
            --frames=6 --width=960 --height=640 --no-plugins
            "--animator-editor-asset=${hbn_animator_editor_fixture}"
            "--animator-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/animator_editor_smoke.png")
        set_tests_properties(hbn.editor.animator_editor_smoke PROPERTIES
            LABELS "editor;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
    add_test(NAME hbn.editor.clip_editor_smoke COMMAND hobi_editor
        --frames=6 --width=960 --height=640 --no-plugins --clip-editor-demo
        "--clip-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/clip_editor_smoke.png")
    set_tests_properties(hbn.editor.clip_editor_smoke PROPERTIES
        LABELS "editor;ui"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)
    set(hbn_avatar_mask_editor_fixture
        "${PROJECT_SOURCE_DIR}/tests/fixtures/animation/minimal.hbnmask")
    if(EXISTS "${hbn_avatar_mask_editor_fixture}")
        add_test(NAME hbn.editor.avatar_mask_editor_smoke COMMAND hobi_editor
            --frames=6 --width=960 --height=640 --no-plugins
            "--avatar-mask-editor-asset=${hbn_avatar_mask_editor_fixture}"
            "--avatar-mask-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/avatar_mask_editor_smoke.png")
        set_tests_properties(hbn.editor.avatar_mask_editor_smoke PROPERTIES
            LABELS "editor;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
    set(hbn_vfx_editor_fixture "${PROJECT_SOURCE_DIR}/tests/fixtures/vfx/minimal_gpu.vfx.json")
    if(TARGET hbn_vfx AND EXISTS "${hbn_vfx_editor_fixture}")
        add_test(NAME hbn.editor.vfx_editor_smoke COMMAND hobi_editor
            --frames=5 --width=960 --height=640 --no-plugins
            "--vfx-editor-asset=${hbn_vfx_editor_fixture}" --vfx-editor-viewport-preview)
        set_tests_properties(hbn.editor.vfx_editor_smoke PROPERTIES
            LABELS "editor;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
endif()


if(WIN32 AND TARGET hbn_plugin_host)
    add_dependencies(hobi_editor hbn_plugin_host)
    add_custom_command(TARGET hobi_editor POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:hbn_plugin_host>"
            "$<TARGET_FILE_DIR:hobi_editor>/hbn_plugin_host.exe"
        COMMENT "Copying hbn_plugin_host next to hobi_editor"
        VERBATIM)
endif()
