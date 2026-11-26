if(NOT TARGET hbn_scene OR NOT TARGET hbn_animation)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_animator_tests test_animator.cpp)
target_link_libraries(hbn_animator_tests PRIVATE hbn_scene hbn_animation doctest::doctest)
hbn_set_engine_warnings(hbn_animator_tests)
hbn_set_runtime_library(hbn_animator_tests)
set_target_properties(hbn_animator_tests PROPERTIES FOLDER "tests")

if(TARGET anim)
    target_compile_definitions(hbn_animator_tests PRIVATE HBN_HAS_ANIM=1)
    target_link_libraries(hbn_animator_tests PRIVATE anim)
endif()

doctest_discover_tests(hbn_animator_tests TEST_PREFIX "hbn.animator.")
