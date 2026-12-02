if(NOT TARGET parcel_scene)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_scene_tests test_scene.cpp test_physics2d_scene.cpp)
target_link_libraries(hbn_scene_tests PRIVATE hbn_scene parcel_scene doctest::doctest)
if(MSVC)
    target_compile_options(hbn_scene_tests PRIVATE /bigobj)
endif()
hbn_set_engine_warnings(hbn_scene_tests)
hbn_set_runtime_library(hbn_scene_tests)
set_target_properties(hbn_scene_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_scene_tests TEST_PREFIX "hbn.scene.")
