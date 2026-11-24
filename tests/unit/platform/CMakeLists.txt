find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_platform_tests test_platform.cpp)
target_link_libraries(hbn_platform_tests PRIVATE hbn_platform doctest::doctest)
hbn_set_engine_warnings(hbn_platform_tests)
hbn_set_runtime_library(hbn_platform_tests)
set_target_properties(hbn_platform_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_platform_tests TEST_PREFIX "hbn.platform.")

add_executable(hbn_platform_smoke window_smoke.cpp)
target_link_libraries(hbn_platform_smoke PRIVATE hbn_platform)
hbn_set_engine_warnings(hbn_platform_smoke)
hbn_set_runtime_library(hbn_platform_smoke)
set_target_properties(hbn_platform_smoke PROPERTIES FOLDER "tests")

add_test(NAME hbn.platform.headless COMMAND hbn_platform_smoke --headless)
set_tests_properties(hbn.platform.headless PROPERTIES LABELS platform)

if(WIN32)
    add_test(NAME hbn.platform.window COMMAND hbn_platform_smoke --frames=2)
    set_tests_properties(hbn.platform.window PROPERTIES LABELS "platform;window")

    add_test(NAME hbn.platform.window_state COMMAND hbn_platform_smoke --state-test)
    set_tests_properties(hbn.platform.window_state PROPERTIES LABELS "platform;window")
endif()
