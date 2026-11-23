find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_core_tests test_core.cpp)
target_link_libraries(hbn_core_tests PRIVATE hbn_core doctest::doctest)
hbn_set_engine_warnings(hbn_core_tests)
hbn_set_runtime_library(hbn_core_tests)
set_target_properties(hbn_core_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_core_tests TEST_PREFIX "hbn.core.")
