add_executable(hobi_editor main.cpp sprite_editor_window.cpp vfx_editor_window.cpp csharp_ui_host.cpp
    localization_panel_ui.cpp profiler_window.cpp)
target_link_libraries(hobi_editor PRIVATE hbn_full hbn_editor hbg_app)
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

    add_test(NAME hbn.editor.sprite_editor_smoke COMMAND hobi_editor
        --frames=4 --width=960 --height=640 --sprite-editor-demo
        "--sprite-editor-screenshot=${CMAKE_CURRENT_BINARY_DIR}/sprite_editor_smoke.png")
    set_tests_properties(hbn.editor.sprite_editor_smoke PROPERTIES
        LABELS "editor;ui"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 30)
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
