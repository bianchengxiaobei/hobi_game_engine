find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_anim_compress_tests test_anim_compress.cpp)
target_link_libraries(hbn_anim_compress_tests PRIVATE hbn_anim_compress_core doctest::doctest)
hbn_set_engine_warnings(hbn_anim_compress_tests)
hbn_set_runtime_library(hbn_anim_compress_tests)
add_dependencies(hbn_anim_compress_tests hbn_anim_compress)
set_target_properties(hbn_anim_compress_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_anim_compress_tests TEST_PREFIX "hbn.anim_compress.")

add_test(NAME hbn.anim_compress.cli_help COMMAND hbn_anim_compress --help)
