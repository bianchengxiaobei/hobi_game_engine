if(NOT TARGET hbn_timeline OR NOT TARGET timeline)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_timeline_tests test_timeline.cpp)
target_link_libraries(hbn_timeline_tests PRIVATE hbn_timeline doctest::doctest)
if(TARGET anim)
    target_link_libraries(hbn_timeline_tests PRIVATE anim)
endif()
hbn_set_engine_warnings(hbn_timeline_tests)
hbn_set_runtime_library(hbn_timeline_tests)
set_target_properties(hbn_timeline_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_timeline_tests TEST_PREFIX "hbn.timeline.")
