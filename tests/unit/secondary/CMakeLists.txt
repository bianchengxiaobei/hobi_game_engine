if(NOT TARGET hbn_secondary)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_secondary_tests test_secondary.cpp test_cloth_asset.cpp
                                   test_soft_body.cpp test_soft_body_system.cpp
                                   test_spring_bone.cpp test_spring_bone_system.cpp)
target_link_libraries(hbn_secondary_tests PRIVATE hbn_secondary doctest::doctest)
hbn_set_engine_warnings(hbn_secondary_tests)
hbn_set_runtime_library(hbn_secondary_tests)
set_target_properties(hbn_secondary_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_secondary_tests TEST_PREFIX "hbn.secondary.")
