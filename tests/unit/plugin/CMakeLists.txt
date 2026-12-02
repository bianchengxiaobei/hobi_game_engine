find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_plugin_tests test_plugin.cpp test_plugin_manager.cpp)
target_link_libraries(hbn_plugin_tests PRIVATE hbn_plugin doctest::doctest)
target_include_directories(hbn_plugin_tests PRIVATE "${PROJECT_SOURCE_DIR}/plugins/hello")
target_compile_definitions(hbn_plugin_tests PRIVATE
    HBN_HELLO_PLUGIN="$<TARGET_FILE:hbn_hello_plugin>"
    HBN_BAD_API_PLUGIN="$<TARGET_FILE:hbn_bad_api_plugin>"
    HBN_DEP_PLUGIN="$<TARGET_FILE:hbn_dep_plugin>"
    HBN_CRASH_PLUGIN="$<TARGET_FILE:hbn_crash_plugin>"
    HBN_SEH_PLUGIN="$<TARGET_FILE:hbn_seh_plugin>"
    HBN_QUOTA_PLUGIN="$<TARGET_FILE:hbn_quota_plugin>"
    HBN_THREAD_PLUGIN="$<TARGET_FILE:hbn_thread_plugin>"
    HBN_SLOW_PLUGIN="$<TARGET_FILE:hbn_slow_plugin>"
    HBN_ATTACH_CRASH_PLUGIN="$<TARGET_FILE:hbn_attach_crash_plugin>"
    HBN_DETACH_CRASH_PLUGIN="$<TARGET_FILE:hbn_detach_crash_plugin>")
add_dependencies(hbn_plugin_tests
    hbn_hello_plugin hbn_bad_api_plugin hbn_dep_plugin hbn_crash_plugin
    hbn_seh_plugin hbn_quota_plugin hbn_thread_plugin hbn_slow_plugin
    hbn_attach_crash_plugin hbn_detach_crash_plugin)
hbn_set_engine_warnings(hbn_plugin_tests)
hbn_set_runtime_library(hbn_plugin_tests)
set_target_properties(hbn_plugin_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_plugin_tests TEST_PREFIX "hbn.plugin.")
