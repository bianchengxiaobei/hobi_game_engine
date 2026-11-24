find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_world_tests test_world.cpp test_modules.cpp)
target_link_libraries(hbn_world_tests PRIVATE hbn_world doctest::doctest)
hbn_set_engine_warnings(hbn_world_tests)
hbn_set_runtime_library(hbn_world_tests)
set_target_properties(hbn_world_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_world_tests TEST_PREFIX "hbn.world.")
