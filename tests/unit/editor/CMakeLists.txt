if(NOT TARGET hbn_editor)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_editor_tests
    test_editor.cpp
    test_editor_command_service.cpp
    test_editor_plugin_panel.cpp
    test_editor_scene_document.cpp
    test_physics2d_editor.cpp)
target_link_libraries(hbn_editor_tests PRIVATE hbn_editor doctest::doctest)
hbn_copy_box2d_runtime(hbn_editor_tests)
if(HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(TARGET hbn_editor_tests POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hbn_editor_tests>"
        VERBATIM)
endif()

add_executable(hbn_editor_project_tests
    test_editor_project.cpp
    "${PROJECT_SOURCE_DIR}/src/editor/editor_project.cpp")
target_link_libraries(hbn_editor_project_tests PRIVATE hbn_platform doctest::doctest)
if(TARGET parcel_assets)
    target_link_libraries(hbn_editor_project_tests PRIVATE parcel_assets)
    target_compile_definitions(hbn_editor_project_tests PRIVATE HBN_EDITOR_HAS_PARCEL_JSON=1)
endif()
hbn_set_engine_warnings(hbn_editor_project_tests)
hbn_set_runtime_library(hbn_editor_project_tests)
set_target_properties(hbn_editor_project_tests PROPERTIES FOLDER "tests")
doctest_discover_tests(hbn_editor_project_tests TEST_PREFIX "hbn.editor.")

add_executable(hbn_editor_profiler_tests
    test_editor_profiler.cpp
    test_editor_profiler_main.cpp
    "${PROJECT_SOURCE_DIR}/src/editor/editor_profiler.cpp")
target_include_directories(hbn_editor_profiler_tests PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_editor_profiler_tests PRIVATE hbn_core doctest::doctest)
hbn_set_engine_warnings(hbn_editor_profiler_tests)
hbn_set_runtime_library(hbn_editor_profiler_tests)
set_target_properties(hbn_editor_profiler_tests PROPERTIES FOLDER "tests")
doctest_discover_tests(hbn_editor_profiler_tests TEST_PREFIX "hbn.editor.")

add_executable(hbn_editor_l10n_tests
    test_editor_localization.cpp
    test_editor_localization_project.cpp
    test_editor_settings.cpp
    "${PROJECT_SOURCE_DIR}/src/editor/editor_command_stack.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/editor_localization.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/editor_localization_project.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/editor_settings.cpp")
target_include_directories(hbn_editor_l10n_tests PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_editor_l10n_tests PRIVATE doctest::doctest)
if(TARGET hbn_l10n)
    target_link_libraries(hbn_editor_l10n_tests PRIVATE hbn_l10n)
    target_compile_definitions(hbn_editor_l10n_tests PRIVATE
        HBN_EDITOR_HAS_L10N=1
        HBN_EDITOR_TEST_HAS_L10N=1
        HBN_EDITOR_L10N_DIR="${PROJECT_SOURCE_DIR}/editor/l10n")
endif()
hbn_set_engine_warnings(hbn_editor_l10n_tests)
hbn_set_runtime_library(hbn_editor_l10n_tests)
set_target_properties(hbn_editor_l10n_tests PROPERTIES FOLDER "tests")
doctest_discover_tests(hbn_editor_l10n_tests TEST_PREFIX "hbn.editor.l10n.")
add_library(hbn_editor_l10n_ui_check OBJECT
    "${PROJECT_SOURCE_DIR}/editor/localization_panel_ui.cpp")
target_include_directories(hbn_editor_l10n_ui_check PRIVATE
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/third_party/imgui")
hbn_set_engine_warnings(hbn_editor_l10n_ui_check)
set_target_properties(hbn_editor_l10n_ui_check PROPERTIES FOLDER "tests")
add_dependencies(hbn_editor_l10n_tests hbn_editor_l10n_ui_check)

if(TARGET hbn_vfx)
    target_link_libraries(hbn_editor_tests PRIVATE hbn_vfx)
    target_compile_definitions(hbn_editor_tests PRIVATE HBN_EDITOR_HAS_VFX=1)
endif()
if(TARGET hbn_session)
    target_compile_definitions(hbn_editor_tests PRIVATE HBN_EDITOR_HAS_SESSION=1)
endif()
if(TARGET parcel_runtime AND TARGET parcel_scene)
    target_compile_definitions(hbn_editor_tests PRIVATE HBN_EDITOR_HAS_PIE=1 HBN_EDITOR_HAS_PARCEL=1)
endif()
if(TARGET parcel_assets)
    target_compile_definitions(hbn_editor_tests PRIVATE HBN_EDITOR_HAS_PARCEL_JSON=1)
endif()
hbn_set_engine_warnings(hbn_editor_tests)
hbn_set_runtime_library(hbn_editor_tests)
if(TARGET hbn_packager)
    target_compile_definitions(hbn_editor_tests PRIVATE
        HBN_EDITOR_PACKAGER_PATH="$<TARGET_FILE:hbn_packager>")
endif()

set_target_properties(hbn_editor_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_editor_tests TEST_PREFIX "hbn.editor.")
