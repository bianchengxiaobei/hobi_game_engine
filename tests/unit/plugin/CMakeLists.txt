find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_plugin_tests test_plugin.cpp)
target_link_libraries(hbn_plugin_tests PRIVATE hbn_plugin doctest::doctest)
target_include_directories(hbn_plugin_tests PRIVATE "${PROJECT_SOURCE_DIR}/plugins/hello")
target_compile_definitions(hbn_plugin_tests PRIVATE
    HBN_HELLO_PLUGIN="$<TARGET_FILE:hbn_hello_plugin>"
    HBN_BAD_API_PLUGIN="$<TARGET_FILE:hbn_bad_api_plugin>")
add_dependencies(hbn_plugin_tests hbn_hello_plugin hbn_bad_api_plugin)
hbn_set_engine_warnings(hbn_plugin_tests)
hbn_set_runtime_library(hbn_plugin_tests)
set_target_properties(hbn_plugin_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_plugin_tests TEST_PREFIX "hbn.plugin.")
