find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_asset_tests test_asset.cpp)
target_link_libraries(hbn_asset_tests PRIVATE hbn_asset doctest::doctest)
hbn_set_engine_warnings(hbn_asset_tests)
hbn_set_runtime_library(hbn_asset_tests)
set_target_properties(hbn_asset_tests PROPERTIES FOLDER "tests")

if(TARGET parcel_serialize)
    target_compile_definitions(hbn_asset_tests PRIVATE HBN_HAS_PARCEL=1)
    target_link_libraries(hbn_asset_tests PRIVATE parcel_serialize)
endif()

if(TARGET parcel_pack)
    target_link_libraries(hbn_asset_tests PRIVATE parcel_pack)
endif()

if(TARGET hbn_scene)
    target_link_libraries(hbn_asset_tests PRIVATE hbn_scene)
endif()

if(TARGET hbn_timeline)
    target_link_libraries(hbn_asset_tests PRIVATE hbn_timeline)
endif()

if(TARGET hbn_audio)
    target_compile_definitions(hbn_asset_tests PRIVATE HBN_ASSET_TEST_AUDIO=1)
    target_link_libraries(hbn_asset_tests PRIVATE hbn_audio)
endif()

if(TARGET hbg_asset)
    target_link_libraries(hbn_asset_tests PRIVATE hbg_asset)
    if(TARGET ecs_core)
        target_compile_definitions(hbn_asset_tests PRIVATE HBN_HAS_HBG=1)
    elseif(TARGET hbg_app)
        target_compile_definitions(hbn_asset_tests PRIVATE HBN_HAS_HDRP=1)
    endif()
endif()

if(TARGET hbn_render)
    target_link_libraries(hbn_asset_tests PRIVATE hbn_render)
endif()

doctest_discover_tests(hbn_asset_tests TEST_PREFIX "hbn.asset.")
