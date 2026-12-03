if(NOT TARGET hbn_input OR NOT TARGET insys OR NOT TARGET insys_backend_glfw)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_input_tests test_input_actions.cpp)
target_link_libraries(hbn_input_tests PRIVATE hbn_input doctest::doctest)
target_compile_definitions(hbn_input_tests PRIVATE
    HBN_INPUT_TEST_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/player.insys.json")
hbn_set_engine_warnings(hbn_input_tests)
hbn_set_runtime_library(hbn_input_tests)
set_target_properties(hbn_input_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_input_tests TEST_PREFIX "hbn.input."
    PROPERTIES LABELS input)
