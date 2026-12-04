find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_water_tests test_water.cpp)
target_link_libraries(hbn_water_tests PRIVATE hbn_water doctest::doctest)
if(TARGET hbn_render AND (TARGET ecs_core OR TARGET hbg_app))
    target_compile_definitions(hbn_water_tests PRIVATE HBN_WATER_TEST_HAS_RENDER=1)
endif()
hbn_set_engine_warnings(hbn_water_tests)
hbn_set_runtime_library(hbn_water_tests)
set_target_properties(hbn_water_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_water_tests TEST_PREFIX "hbn.water.")
