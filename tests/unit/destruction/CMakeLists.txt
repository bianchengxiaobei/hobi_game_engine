if(NOT TARGET hbn_destruction)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_destruction_tests test_destruction.cpp test_destruction_system.cpp test_fracture_asset.cpp)
target_link_libraries(hbn_destruction_tests PRIVATE hbn_destruction doctest::doctest)
hbn_set_engine_warnings(hbn_destruction_tests)
hbn_set_runtime_library(hbn_destruction_tests)
set_target_properties(hbn_destruction_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_destruction_tests TEST_PREFIX "hbn.destruction.")
