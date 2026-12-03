find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_render_stats_tests test_render_stats.cpp)
target_link_libraries(hbn_render_stats_tests PRIVATE hbn_render doctest::doctest)
hbn_set_engine_warnings(hbn_render_stats_tests)
hbn_set_runtime_library(hbn_render_stats_tests)
set_target_properties(hbn_render_stats_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_stats_tests TEST_PREFIX "hbn.render.")

if(NOT TARGET ecs_core OR NOT TARGET ecs_gpu)
    return()
endif()

add_executable(hbn_render_tests test_render.cpp)
target_link_libraries(hbn_render_tests PRIVATE hbn_render doctest::doctest)
hbn_set_engine_warnings(hbn_render_tests)
hbn_set_runtime_library(hbn_render_tests)
set_target_properties(hbn_render_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_tests TEST_PREFIX "hbn.render.")
