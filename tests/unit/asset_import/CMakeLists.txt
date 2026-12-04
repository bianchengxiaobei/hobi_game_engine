if(NOT TARGET hbn_asset_import)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_asset_import_tests
    test_asset_catalog.cpp
    test_asset_import.cpp
    test_asset_import_dependency_graph.cpp
    test_asset_import_job.cpp
    test_asset_import_meta.cpp
    test_asset_import_pack.cpp
    test_asset_import_rules.cpp
    test_asset_import_run.cpp)
target_link_libraries(hbn_asset_import_tests PRIVATE hbn_asset_import doctest::doctest)
hbn_set_engine_warnings(hbn_asset_import_tests)
hbn_set_runtime_library(hbn_asset_import_tests)
set_target_properties(hbn_asset_import_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_asset_import_tests TEST_PREFIX "hbn.asset_import.")
