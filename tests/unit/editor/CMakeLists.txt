if(NOT TARGET hbn_editor)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_editor_tests
    test_editor.cpp
    test_editor_command_service.cpp
    test_editor_plugin_panel.cpp
    test_editor_project.cpp
    test_editor_scene_document.cpp
    test_physics2d_editor.cpp)
target_link_libraries(hbn_editor_tests PRIVATE hbn_editor doctest::doctest)

add_executable(hbn_editor_l10n_tests
    test_editor_localization.cpp
    test_editor_settings.cpp)
target_link_libraries(hbn_editor_l10n_tests PRIVATE hbn_editor doctest::doctest)
if(TARGET hbn_l10n)
    target_compile_definitions(hbn_editor_l10n_tests PRIVATE HBN_EDITOR_TEST_HAS_L10N=1)
endif()
hbn_set_engine_warnings(hbn_editor_l10n_tests)
hbn_set_runtime_library(hbn_editor_l10n_tests)
set_target_properties(hbn_editor_l10n_tests PROPERTIES FOLDER "tests")
doctest_discover_tests(hbn_editor_l10n_tests TEST_PREFIX "hbn.editor.l10n.")
if(TARGET hbn_vfx)
    target_link_libraries(hbn_editor_tests PRIVATE hbn_vfx)
    target_compile_definitions(hbn_editor_tests PRIVATE HBN_EDITOR_HAS_VFX=1)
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
