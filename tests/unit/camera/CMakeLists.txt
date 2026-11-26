if(NOT TARGET hbn_camera)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_camera_tests test_camera.cpp)
target_link_libraries(hbn_camera_tests PRIVATE hbn_camera doctest::doctest)
hbn_set_engine_warnings(hbn_camera_tests)
hbn_set_runtime_library(hbn_camera_tests)
set_target_properties(hbn_camera_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_camera_tests TEST_PREFIX "hbn.camera.")
