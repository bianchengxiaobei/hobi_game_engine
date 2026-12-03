find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_physics2d_tests test_physics2d.cpp)
target_link_libraries(hbn_physics2d_tests PRIVATE hbn_physics2d doctest::doctest)
hbn_copy_box2d_runtime(hbn_physics2d_tests)
hbn_set_engine_warnings(hbn_physics2d_tests)
hbn_set_runtime_library(hbn_physics2d_tests)
set_target_properties(hbn_physics2d_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_physics2d_tests TEST_PREFIX "hbn.physics2d.")
