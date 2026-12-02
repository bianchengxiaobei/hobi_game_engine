find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_anim_retarget_tests test_anim_retarget.cpp)
target_link_libraries(hbn_anim_retarget_tests
    PRIVATE hbn_anim_retarget_core anim_converter_core doctest::doctest)
hbn_set_engine_warnings(hbn_anim_retarget_tests)
hbn_set_runtime_library(hbn_anim_retarget_tests)
add_dependencies(hbn_anim_retarget_tests hbn_anim_retarget)
set_target_properties(hbn_anim_retarget_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_anim_retarget_tests TEST_PREFIX "hbn.anim_retarget.")

add_test(NAME hbn.anim_retarget.cli_help COMMAND hbn_anim_retarget --help)
