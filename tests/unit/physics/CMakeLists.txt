find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_physics_tests test_physics.cpp)
target_link_libraries(hbn_physics_tests PRIVATE hbn_physics doctest::doctest)
hbn_set_engine_warnings(hbn_physics_tests)
hbn_set_runtime_library(hbn_physics_tests)
set_target_properties(hbn_physics_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_physics_tests TEST_PREFIX "hbn.physics.")
