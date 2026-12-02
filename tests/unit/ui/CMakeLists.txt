if(NOT TARGET hbn_ui OR NOT HBN_ENABLE_UI OR NOT TARGET RmlUi::RmlUi)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_ui_tests test_ui.cpp)
target_link_libraries(hbn_ui_tests PRIVATE hbn_ui doctest::doctest)
target_compile_definitions(hbn_ui_tests PRIVATE
    HBN_UI_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
if(TARGET hbn_l10n)
    target_link_libraries(hbn_ui_tests PRIVATE hbn_l10n)
    target_compile_definitions(hbn_ui_tests PRIVATE HBN_UI_TEST_HAS_L10N=1)
endif()
hbn_set_engine_warnings(hbn_ui_tests)
hbn_set_runtime_library(hbn_ui_tests)
set_target_properties(hbn_ui_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_ui_tests TEST_PREFIX "hbn.ui.")
