find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_nav_tests test_nav.cpp)
target_link_libraries(hbn_nav_tests PRIVATE hbn_nav hbn_scene hbn_world hbn_core
                                           doctest::doctest)
hbn_set_engine_warnings(hbn_nav_tests)
hbn_set_runtime_library(hbn_nav_tests)
set_target_properties(hbn_nav_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_nav_tests TEST_PREFIX "hbn.nav.")
