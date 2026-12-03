find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_core_tests test_core.cpp test_frame_profiler.cpp)
target_link_libraries(hbn_core_tests PRIVATE hbn_core doctest::doctest)
target_compile_definitions(hbn_core_tests PRIVATE
    HBN_MODULES_JSON="${HBN_MODULES_GENERATED_DIR}/modules.json")
hbn_set_engine_warnings(hbn_core_tests)
hbn_set_runtime_library(hbn_core_tests)
set_target_properties(hbn_core_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_core_tests TEST_PREFIX "hbn.core.")
