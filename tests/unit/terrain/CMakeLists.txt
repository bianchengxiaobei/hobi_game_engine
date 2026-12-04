find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_terrain_tests test_terrain.cpp test_terrain_editor.cpp)
target_link_libraries(hbn_terrain_tests PRIVATE hbn_terrain doctest::doctest)
if(TARGET parcel_assets)
    target_compile_definitions(hbn_terrain_tests PRIVATE HBN_TERRAIN_TEST_HAS_PARCEL=1)
endif()
if(TARGET parcel_pack AND TARGET parcel_assets AND TARGET parcel_serialize)
    target_compile_definitions(hbn_terrain_tests PRIVATE HBN_TERRAIN_TEST_HAS_PARCEL_PACK=1)
    target_link_libraries(hbn_terrain_tests PRIVATE parcel_pack parcel_assets parcel_serialize
                                                  parcel_core)
endif()
hbn_set_engine_warnings(hbn_terrain_tests)
hbn_set_runtime_library(hbn_terrain_tests)
set_target_properties(hbn_terrain_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_terrain_tests TEST_PREFIX "hbn.terrain.")
