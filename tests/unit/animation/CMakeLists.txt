if(NOT TARGET hbn_animation)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_animation_tests test_animation.cpp)
target_link_libraries(hbn_animation_tests PRIVATE hbn_animation doctest::doctest)
hbn_set_engine_warnings(hbn_animation_tests)
hbn_set_runtime_library(hbn_animation_tests)
set_target_properties(hbn_animation_tests PROPERTIES FOLDER "tests")

if(TARGET anim)
    target_compile_definitions(hbn_animation_tests PRIVATE HBN_HAS_ANIM=1)
    target_link_libraries(hbn_animation_tests PRIVATE anim)
endif()

doctest_discover_tests(hbn_animation_tests TEST_PREFIX "hbn.animation.")
