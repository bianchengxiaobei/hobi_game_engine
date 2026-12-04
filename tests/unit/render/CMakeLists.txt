find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_render_stats_tests test_render_stats.cpp)
target_link_libraries(hbn_render_stats_tests PRIVATE hbn_render doctest::doctest)
hbn_set_engine_warnings(hbn_render_stats_tests)
hbn_set_runtime_library(hbn_render_stats_tests)
set_target_properties(hbn_render_stats_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_stats_tests TEST_PREFIX "hbn.render.")

add_executable(hbn_render_modernization_contract_tests test_render_modernization_contract.cpp)
target_link_libraries(hbn_render_modernization_contract_tests PRIVATE hbn_render doctest::doctest)
hbn_set_engine_warnings(hbn_render_modernization_contract_tests)
hbn_set_runtime_library(hbn_render_modernization_contract_tests)
set_target_properties(hbn_render_modernization_contract_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_modernization_contract_tests
    TEST_PREFIX "hbn.render.modernization.")

add_executable(hbn_render_dynamic_mesh_tests test_dynamic_mesh.cpp)
target_link_libraries(hbn_render_dynamic_mesh_tests PRIVATE hbn_render doctest::doctest)
hbn_set_engine_warnings(hbn_render_dynamic_mesh_tests)
hbn_set_runtime_library(hbn_render_dynamic_mesh_tests)
set_target_properties(hbn_render_dynamic_mesh_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_dynamic_mesh_tests TEST_PREFIX "hbn.render.")

add_executable(hbn_render_debug_draw_tests
    test_debug_draw.cpp
    "${PROJECT_SOURCE_DIR}/src/render/debug_draw.cpp")
target_link_libraries(hbn_render_debug_draw_tests PRIVATE hbn_world doctest::doctest)
hbn_set_engine_warnings(hbn_render_debug_draw_tests)
hbn_set_runtime_library(hbn_render_debug_draw_tests)
set_target_properties(hbn_render_debug_draw_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_debug_draw_tests TEST_PREFIX "hbn.render.")

add_executable(hbn_render_debug_shaders_tests test_debug_shaders.cpp)
target_include_directories(hbn_render_debug_shaders_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/render")
target_link_libraries(hbn_render_debug_shaders_tests PRIVATE doctest::doctest)
hbn_set_engine_warnings(hbn_render_debug_shaders_tests)
hbn_set_runtime_library(hbn_render_debug_shaders_tests)
set_target_properties(hbn_render_debug_shaders_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_debug_shaders_tests TEST_PREFIX "hbn.render.")

add_executable(hbn_render_capture_tests
    test_frame_capture.cpp
    "${PROJECT_SOURCE_DIR}/src/render/frame_capture.cpp")
target_include_directories(hbn_render_capture_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/render")
target_link_libraries(hbn_render_capture_tests PRIVATE hbn_platform doctest::doctest)
hbn_set_engine_warnings(hbn_render_capture_tests)
hbn_set_runtime_library(hbn_render_capture_tests)
set_target_properties(hbn_render_capture_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_capture_tests TEST_PREFIX "hbn.render.")

add_executable(hbn_render_gpu_marker_tests
    test_gpu_marker.cpp
    "${PROJECT_SOURCE_DIR}/src/render/gpu_marker.cpp")
target_include_directories(hbn_render_gpu_marker_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/render")
target_link_libraries(hbn_render_gpu_marker_tests PRIVATE doctest::doctest)
hbn_set_engine_warnings(hbn_render_gpu_marker_tests)
hbn_set_runtime_library(hbn_render_gpu_marker_tests)
set_target_properties(hbn_render_gpu_marker_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_gpu_marker_tests TEST_PREFIX "hbn.render.")


if(TARGET hbg_app AND NOT TARGET ecs_core)
    add_executable(hbn_hdrp_draw_list_tests test_hdrp_draw_list.cpp)
    target_link_libraries(hbn_hdrp_draw_list_tests PRIVATE hbg_app doctest::doctest)
    hbn_set_engine_warnings(hbn_hdrp_draw_list_tests)
    hbn_set_runtime_library(hbn_hdrp_draw_list_tests)
    set_target_properties(hbn_hdrp_draw_list_tests PROPERTIES FOLDER "tests")

    doctest_discover_tests(hbn_hdrp_draw_list_tests TEST_PREFIX "hbn.render.")
endif()

if(NOT TARGET ecs_core OR NOT TARGET ecs_gpu)
    return()
endif()

add_executable(hbn_render_tests test_render.cpp)
target_link_libraries(hbn_render_tests PRIVATE hbn_render doctest::doctest)
hbn_set_engine_warnings(hbn_render_tests)
hbn_set_runtime_library(hbn_render_tests)
set_target_properties(hbn_render_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_render_tests TEST_PREFIX "hbn.render.")
