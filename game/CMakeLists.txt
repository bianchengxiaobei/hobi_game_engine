set(hbn_game_sources main.cpp asset_scene.cpp game_console.cpp input_plan.cpp)
if(TARGET hbn_session)
    list(APPEND hbn_game_sources scene_runtime.cpp)
endif()
add_executable(hobi_new_game ${hbn_game_sources})
target_link_libraries(hobi_new_game PRIVATE hbn_full hbn_profile)
if(TARGET hbg_app)
    target_link_libraries(hobi_new_game PRIVATE hbg_app)
endif()
if(TARGET anim)
    target_link_libraries(hobi_new_game PRIVATE anim)
    target_compile_definitions(hobi_new_game PRIVATE HBN_GAME_HAS_ANIM_IMPORT=1)
endif()
hbn_set_engine_warnings(hobi_new_game)
hbn_set_runtime_library(hobi_new_game)
if(MSVC)
    target_link_options(hobi_new_game PRIVATE /DEBUG:FULL)
endif()
hbn_copy_box2d_runtime(hobi_new_game)
if(TARGET hbn_session)
    target_compile_definitions(hobi_new_game PRIVATE HBN_GAME_HAS_SCENE_RUNTIME=1)
endif()
set_target_properties(hobi_new_game PROPERTIES FOLDER "game")

if(HBN_SCRIPTING_DOTNET_AVAILABLE AND HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(TARGET hobi_new_game POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hobi_new_game>"
        VERBATIM)
endif()

if(HBN_HAS_ALL_SIBLING_MODULES)
    target_compile_definitions(hobi_new_game PRIVATE HBN_LINK_SIBLING_MODULES=1)
endif()

if(HBN_ENABLE_VIDEO AND HBN_FFMPEG_DLL_DIR)
    file(GLOB HBN_VIDEO_RUNTIME_DLLS
        "${HBN_FFMPEG_DLL_DIR}/avcodec*.dll"
        "${HBN_FFMPEG_DLL_DIR}/avformat*.dll"
        "${HBN_FFMPEG_DLL_DIR}/avutil*.dll"
        "${HBN_FFMPEG_DLL_DIR}/swresample*.dll"
        "${HBN_FFMPEG_DLL_DIR}/swscale*.dll")
    foreach(HBN_VIDEO_RUNTIME_DLL IN LISTS HBN_VIDEO_RUNTIME_DLLS)
        add_custom_command(TARGET hobi_new_game POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${HBN_VIDEO_RUNTIME_DLL}" "$<TARGET_FILE_DIR:hobi_new_game>"
            VERBATIM)
    endforeach()
endif()

if(HBN_ENABLE_STREAMING AND TARGET hbn_streaming)
    target_link_libraries(hobi_new_game PRIVATE hbn_streaming)
    target_compile_definitions(hobi_new_game PRIVATE HBN_GAME_HAS_STREAMING=1)
endif()

if(HBN_ENABLE_STREAMING AND TARGET hbn_streaming AND HBN_ENABLE_WATER AND TARGET hbn_water)
    target_compile_definitions(hobi_new_game PRIVATE HBN_GAME_HAS_WATER=1)
endif()

if(HBN_BUILD_TESTS)
    add_test(NAME hbn.integration.game_loop COMMAND hobi_new_game --headless --frames=3)
    set_tests_properties(hbn.integration.game_loop PROPERTIES
        LABELS integration
        TIMEOUT 15)

    add_test(NAME hbn.integration.game_console_exec
        COMMAND ${CMAKE_COMMAND}
            "-DGAME=$<TARGET_FILE:hobi_new_game>"
            -P "${PROJECT_SOURCE_DIR}/tests/integration/game_console_exec.cmake")
    set_tests_properties(hbn.integration.game_console_exec PROPERTIES
        LABELS integration
        TIMEOUT 20)

    if(HBN_SCRIPTING_DOTNET_AVAILABLE AND HBN_SCRIPTING_NETHOST_DLL)
        add_test(NAME hbn.script.game_runtime COMMAND hobi_new_game
            --headless --frames=3 --no-audio
            "--script-assembly=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.TestScripts.dll"
            "--script-runtime-config=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json"
            "--script-bootstrap=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll"
            --script-class=CounterScript
            --script-expect-instances=1)
        set_tests_properties(hbn.script.game_runtime PROPERTIES
            LABELS integration
            TIMEOUT 20)
        add_test(NAME hbn.script.compile_runtime COMMAND hobi_new_game
            --headless --frames=3 --no-audio
            --script-compile --script-watch
            "--script-project=${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting.TestScripts/Hobi.Scripting.TestScripts.csproj"
            "--script-output-dir=${CMAKE_BINARY_DIR}/script-compile-test"
            "--script-runtime-config=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json"
            "--script-bootstrap=${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll"
            --script-class=CounterScript
            --script-expect-instances=1)
        set_tests_properties(hbn.script.compile_runtime PROPERTIES
            LABELS integration
            TIMEOUT 60)
    endif()
endif()

if(WIN32 AND TARGET hbn_plugin_host)
    add_dependencies(hobi_new_game hbn_plugin_host)
    add_custom_command(TARGET hobi_new_game POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:hbn_plugin_host>"
            "$<TARGET_FILE_DIR:hobi_new_game>/hbn_plugin_host.exe"
        COMMENT "Copying hbn_plugin_host next to hobi_new_game"
        VERBATIM)
endif()
